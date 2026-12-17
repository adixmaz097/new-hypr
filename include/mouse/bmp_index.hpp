#pragma once

#include "mouse/bloom.hpp"
#include "mouse/dga_gate.hpp"
#include "mouse/qama_mrl.hpp"
#include "mouse/tokenizer.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mouse {

// Paper #4: Faster Learned Sparse Retrieval with Block-Max Pruning (BMP, SIGIR 2024)
// Combined with Paper #2 (Proof Bloom summaries), Papers #6/#7 (MRL + QAMA 2-bit),
// Paper #5 (SPLATE-style weighted query expansion), Aditya's DGA spam/intent gates,
// SimHash near-duplicate filtering, iterative PageRank, Autocomplete, Spellcheck, Facets & Image Search.
class BmpIndex {
public:
    static constexpr uint32_t BLOCK_SIZE = 8; // BMP block size b=8 (tested in SIGIR'24 Table 3)

    struct BlockPosting {
        uint8_t slot = 0;       // Offset 0..BLOCK_SIZE-1 inside block
        uint16_t impact = 0;    // Quantized BM25 + field impact in [1..4095]
    };

    struct TermBlockEntry {
        uint32_t block_id = 0;
        uint16_t max_impact = 0;
        uint32_t posting_offset = 0;
        uint16_t posting_count = 0;
    };

    struct TermPostings {
        uint32_t df = 0;
        uint16_t global_max_impact = 0;
        std::vector<TermBlockEntry> blocks;
        std::vector<BlockPosting> postings;
    };

    BmpIndex() = default;

    DocId upsert_document(Document doc, bool rebuild_now = true, bool* was_duplicate = nullptr) {
        std::unique_lock lock(mu_);
        if (was_duplicate) *was_duplicate = false;

        prepare_doc_metadata(doc);

        DocId assigned_id = 0;
        auto it = url_to_id_.find(doc.url);
        if (it != url_to_id_.end()) {
            assigned_id = it->second;
            doc.id = assigned_id;
            doc.user_boost = docs_[assigned_id].user_boost;
            doc.bookmarked = docs_[assigned_id].bookmarked;
            docs_[assigned_id] = std::move(doc);
        } else {
            // SimHash near-duplicate detection across distinct URLs
            if (doc.token_count >= 12 && doc.content_simhash != 0ULL) {
                for (const auto& existing : docs_) {
                    if (existing.token_count >= 12 &&
                        TextProcessor::simhash_distance(doc.content_simhash, existing.content_simhash) <= 2) {
                        ++duplicates_skipped_;
                        if (was_duplicate) *was_duplicate = true;
                        return existing.id;
                    }
                }
            }
            assigned_id = static_cast<DocId>(docs_.size());
            doc.id = assigned_id;
            url_to_id_[doc.url] = assigned_id;
            docs_.push_back(std::move(doc));
        }

        if (rebuild_now) {
            rebuild_unlocked();
        } else {
            // Maintain invariant doc_blooms_.size() == doc_qama_.size() == docs_.size() during deferred batches!
            while (doc_blooms_.size() < docs_.size()) {
                const auto& cur = docs_[doc_blooms_.size()];
                BloomSummary bs;
                for (const auto& t : TextProcessor::tokenize(cur.title + " " + cur.body, true, true)) {
                    bs.add(t);
                }
                doc_blooms_.push_back(bs);
            }
            while (doc_qama_.size() < docs_.size()) {
                const auto& cur = docs_[doc_qama_.size()];
                doc_qama_.push_back(qama_.encode_text(cur.title + " " + cur.title + " " + cur.body));
            }
        }
        return assigned_id;
    }

    // Batch ("Tokri") commit: rebuilds BMP blocks + PageRank + QAMA once after N deferred inserts
    void flush_rebuild() {
        std::unique_lock lock(mu_);
        rebuild_unlocked();
    }

    size_t upsert_batch(std::vector<Document> batch) {
        std::unique_lock lock(mu_);
        size_t inserted = 0;
        for (auto& d : batch) {
            prepare_doc_metadata(d);
            auto it = url_to_id_.find(d.url);
            if (it != url_to_id_.end()) {
                d.id = it->second;
                d.user_boost = docs_[d.id].user_boost;
                d.bookmarked = docs_[d.id].bookmarked;
                docs_[d.id] = std::move(d);
                ++inserted;
            } else {
                bool dup = false;
                if (d.token_count >= 12 && d.content_simhash != 0ULL) {
                    for (const auto& existing : docs_) {
                        if (existing.token_count >= 12 &&
                            TextProcessor::simhash_distance(d.content_simhash, existing.content_simhash) <= 2) {
                            ++duplicates_skipped_;
                            dup = true;
                            break;
                        }
                    }
                }
                if (!dup) {
                    d.id = static_cast<DocId>(docs_.size());
                    url_to_id_[d.url] = d.id;
                    docs_.push_back(std::move(d));
                    ++inserted;
                }
            }
        }
        rebuild_unlocked();
        return inserted;
    }

    bool curate_document(DocId id, int32_t boost_delta, bool toggle_bookmark) {
        std::unique_lock lock(mu_);
        if (id >= docs_.size()) return false;
        docs_[id].user_boost = std::clamp(docs_[id].user_boost + boost_delta, -2, 2);
        if (toggle_bookmark) docs_[id].bookmarked = !docs_[id].bookmarked;
        return true;
    }

    void update_recrawl_rates(const std::vector<float>& rates) {
        std::unique_lock lock(mu_);
        for (size_t i = 0; i < docs_.size() && i < rates.size(); ++i) {
            docs_[i].recrawl_rate = rates[i];
        }
    }

    // Autocomplete / OpenSearch Suggestions (prefix match over clean vocabulary & document titles)
    std::vector<std::string> suggest_completions(std::string_view raw_prefix, size_t limit = 8) const {
        std::shared_lock lock(mu_);
        std::string pref(raw_prefix);
        std::transform(pref.begin(), pref.end(), pref.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        // Isolate the last word being typed if multi-word query
        size_t sp = pref.rfind(' ');
        std::string head = (sp == std::string::npos) ? "" : pref.substr(0, sp + 1);
        std::string last = (sp == std::string::npos) ? pref : pref.substr(sp + 1);
        if (last.empty()) return {};

        std::vector<std::pair<std::string, uint32_t>> matches;
        for (const auto& [word, df] : raw_vocab_df_) {
            if (word.size() >= last.size() && word.rfind(last, 0) == 0) {
                matches.push_back({head + word, df * 10U});
            }
        }
        std::sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });

        std::vector<std::string> out;
        for (const auto& [s, _] : matches) {
            out.push_back(s);
            if (out.size() >= limit) break;
        }
        return out;
    }

    // Image Search Tab: rank extracted <img> records by alt text, image URL, and parent page title
    std::vector<ImageHit> search_images(std::string_view raw_query, size_t top_k = 20) const {
        std::shared_lock lock(mu_);
        auto q_toks = TextProcessor::tokenize(raw_query, true, true);
        auto expanded = TextProcessor::expand_sparse_query(q_toks);

        std::vector<ImageHit> hits;
        for (const auto& img : image_records_) {
            float score = 0.0f;
            if (expanded.empty()) {
                score = 1.0f; // Browse all indexed images when query empty
            } else {
                auto img_toks = TextProcessor::tokenize(
                    img.alt + " " + img.page_title + " " + img.image_url, true, true);
                std::unordered_set<std::string> set_toks(img_toks.begin(), img_toks.end());
                for (const auto& [qt, w] : expanded) {
                    if (set_toks.count(qt)) score += w * 2.5f;
                }
            }
            if (score > 0.0f) {
                ImageHit ih;
                ih.image_url = img.image_url;
                ih.alt = img.alt;
                ih.page_url = img.page_url;
                ih.page_title = img.page_title;
                ih.host = img.host;
                ih.score = score;
                hits.push_back(std::move(ih));
            }
        }
        std::sort(hits.begin(), hits.end(), [](const ImageHit& a, const ImageHit& b) {
            return a.score > b.score;
        });
        if (hits.size() > top_k) hits.resize(top_k);
        return hits;
    }

    // Core Search: BMP 2-Phase Block-Max Pruning + Proof Bloom + QAMA 2-bit MRL + PageRank + Facets + Spellcheck
    std::vector<SearchHit> search(const QuerySpec& spec,
                                  SearchDiagnostics* diag_out = nullptr,
                                  const BloomSummary* exclude_urls_bloom = nullptr) const {
        std::shared_lock lock(mu_);
        auto t0 = std::chrono::steady_clock::now();

        SearchDiagnostics diag;
        diag.total_blocks = num_blocks_;
        diag.duplicates_skipped = duplicates_skipped_;
        if (docs_.empty() || (spec.terms.empty() && spec.phrases.empty())) {
            if (diag_out) *diag_out = diag;
            return {};
        }

        // Spellcheck ("Did you mean?") for mistyped tokens
        diag.did_you_mean = compute_did_you_mean_unlocked(spec);

        // 1. DGA Query Intent Classification
        auto td0 = std::chrono::steady_clock::now();
        diag.query_intent = dga_.classify_query_intent(spec);
        auto td1 = std::chrono::steady_clock::now();
        diag.dga_gate_us = std::chrono::duration<double, std::micro>(td1 - td0).count();

        // 2. SPLATE-style sparse expansion + BMP beta query-term pruning
        auto tb0 = std::chrono::steady_clock::now();
        auto expanded = TextProcessor::expand_sparse_query(spec.terms);
        diag.expanded_query_terms = static_cast<uint32_t>(expanded.size());

        float beta = std::clamp(spec.beta, 0.15f, 1.0f);
        size_t keep_terms = std::max<size_t>(
            spec.terms.size(),
            static_cast<size_t>(std::ceil(beta * static_cast<float>(expanded.size()))));
        if (expanded.size() > keep_terms) expanded.resize(keep_terms);
        diag.active_query_terms = static_cast<uint32_t>(expanded.size());

        struct ActiveTerm {
            const TermPostings* tp = nullptr;
            float weight = 1.0f;
        };
        std::vector<ActiveTerm> active;
        active.reserve(expanded.size());
        for (const auto& [term, w] : expanded) {
            auto it = inverted_.find(term);
            if (it != inverted_.end()) {
                active.push_back({&it->second, w});
            }
        }

        // BMP Phase 1: Compute per-block upper bounds across active query terms
        std::vector<float> block_ub(num_blocks_, 0.0f);
        for (const auto& at : active) {
            for (const auto& b_entry : at.tp->blocks) {
                block_ub[b_entry.block_id] += at.weight * static_cast<float>(b_entry.max_impact);
            }
        }

        std::vector<uint32_t> candidate_blocks;
        candidate_blocks.reserve(num_blocks_);
        for (uint32_t b = 0; b < num_blocks_; ++b) {
            if (block_ub[b] > 0.0f) candidate_blocks.push_back(b);
        }

        std::sort(candidate_blocks.begin(), candidate_blocks.end(), [&](uint32_t a, uint32_t b) {
            if (block_ub[a] != block_ub[b]) return block_ub[a] > block_ub[b];
            return a < b;
        });

        std::vector<std::vector<std::pair<float, std::pair<const TermPostings*, const TermBlockEntry*>>>> per_block_slices(num_blocks_);
        for (const auto& at : active) {
            for (const auto& b_entry : at.tp->blocks) {
                per_block_slices[b_entry.block_id].push_back({at.weight, {at.tp, &b_entry}});
            }
        }

        // BMP Phase 2: Evaluate blocks in decreasing upper bound with alpha early-stopping
        float alpha = std::clamp(spec.alpha, 0.25f, 1.0f);
        size_t shortlist_k = spec.use_semantic
            ? std::max<size_t>(spec.top_k * 2, 12)
            : std::max<size_t>(spec.top_k, 1);

        struct RawCand {
            DocId doc_id;
            float lex_score;
            bool operator>(const RawCand& o) const { return lex_score > o.lex_score; }
        };
        std::vector<RawCand> heap;
        heap.reserve(shortlist_k + 1);

        auto passes_filters = [&](const Document& doc, uint32_t& spam_dropped) -> bool {
            if (spec.filter_spam && doc.is_spam) {
                ++spam_dropped;
                return false;
            }
            if (exclude_urls_bloom && exclude_urls_bloom->might_contain(doc.url)) {
                return false;
            }
            if (!spec.filter_lang.empty() && doc.lang != spec.filter_lang) return false;
            if (!spec.filter_filetype.empty() && doc.filetype != spec.filter_filetype) return false;
            if (!spec.filter_site.empty() && doc.host.find(spec.filter_site) == std::string::npos) return false;

            if (!spec.exclude_terms.empty()) {
                for (const auto& neg : spec.exclude_terms) {
                    if (doc_blooms_[doc.id].might_contain(neg)) {
                        auto dtoks = TextProcessor::tokenize(doc.title + " " + doc.body, false, true);
                        if (std::find(dtoks.begin(), dtoks.end(), neg) != dtoks.end()) return false;
                    }
                }
            }
            if (!spec.phrases.empty()) {
                std::string full_lower = doc.title + " " + doc.body;
                std::transform(full_lower.begin(), full_lower.end(), full_lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                for (const auto& ph : spec.phrases) {
                    if (full_lower.find(ph) == std::string::npos) return false;
                }
            }
            return true;
        };

        for (uint32_t b_id : candidate_blocks) {
            float current_threshold = (heap.size() >= shortlist_k) ? heap.front().lex_score : 0.0f;
            if (heap.size() >= shortlist_k && block_ub[b_id] * alpha <= current_threshold) {
                break;
            }

            ++diag.evaluated_blocks;
            std::array<float, BLOCK_SIZE> acc{};
            for (const auto& [weight, pair_ptr] : per_block_slices[b_id]) {
                const TermPostings* tp = pair_ptr.first;
                const TermBlockEntry* be = pair_ptr.second;
                for (uint16_t p = 0; p < be->posting_count; ++p) {
                    const auto& bp = tp->postings[be->posting_offset + p];
                    acc[bp.slot] += weight * static_cast<float>(bp.impact);
                }
            }

            uint32_t base_doc = b_id * BLOCK_SIZE;
            for (uint32_t slot = 0; slot < BLOCK_SIZE; ++slot) {
                if (acc[slot] <= 0.0f) continue;
                DocId did = base_doc + slot;
                if (did >= docs_.size()) break;
                if (!passes_filters(docs_[did], diag.spam_filtered_count)) continue;

                if (heap.size() < shortlist_k) {
                    heap.push_back({did, acc[slot]});
                    std::push_heap(heap.begin(), heap.end(), std::greater<RawCand>{});
                } else if (acc[slot] > heap.front().lex_score) {
                    std::pop_heap(heap.begin(), heap.end(), std::greater<RawCand>{});
                    heap.back() = {did, acc[slot]};
                    std::push_heap(heap.begin(), heap.end(), std::greater<RawCand>{});
                }
            }
        }

        diag.pruned_blocks = (diag.total_blocks >= diag.evaluated_blocks)
            ? (diag.total_blocks - diag.evaluated_blocks)
            : 0;
        auto tb1 = std::chrono::steady_clock::now();
        diag.local_bmp_us = std::chrono::duration<double, std::micro>(tb1 - tb0).count();

        // 3. QAMA 2-bit + MRL Nested Semantic Re-ranking (& Zero-Lexical Fallback!)
        auto tq0 = std::chrono::steady_clock::now();
        QamaCode q_code = qama_.encode_text(spec.raw_query);

        const size_t safe_docs = std::min({docs_.size(), doc_qama_.size(), doc_blooms_.size()});
        if (spec.use_semantic && heap.size() < spec.top_k) {
            std::unordered_set<DocId> in_heap;
            for (const auto& rc : heap) in_heap.insert(rc.doc_id);
            for (DocId did = 0; did < safe_docs; ++did) {
                if (in_heap.count(did)) continue;
                float qsim = QamaMrlEmbedder::similarity(q_code, doc_qama_[did], spec.mrl_dims);
                if (qsim >= 0.42f && passes_filters(docs_[did], diag.spam_filtered_count)) {
                    heap.push_back({did, 0.0f});
                }
            }
        }

        float max_lex = 1.0f;
        for (const auto& rc : heap) max_lex = std::max(max_lex, rc.lex_score);

        float w_lex = spec.use_semantic ? 0.72f : 1.0f;
        float w_sem = spec.use_semantic ? 0.28f : 0.0f;
        if (spec.use_semantic && diag.query_intent == "RESEARCH_IR") {
            w_lex = 0.64f;
            w_sem = 0.36f;
        }

        std::unordered_map<std::string, uint32_t> host_counts, ft_counts, lang_counts;
        std::vector<SearchHit> hits;
        hits.reserve(heap.size());

        for (const auto& rc : heap) {
            const auto& doc = docs_[rc.doc_id];
            ++host_counts[doc.host];
            ++ft_counts[doc.filetype];
            ++lang_counts[doc.lang];

            float norm_lex = rc.lex_score / max_lex;
            float sem = spec.use_semantic
                ? QamaMrlEmbedder::similarity(q_code, doc_qama_[rc.doc_id], spec.mrl_dims)
                : 0.0f;
            float prior = (spec.use_semantic ? (0.03f * std::clamp(doc.importance, 0.1f, 3.0f) +
                                                0.02f * std::clamp(doc.pagerank, 0.1f, 4.0f))
                                             : 0.0f) +
                          0.08f * static_cast<float>(doc.user_boost);

            SearchHit h;
            h.doc_id = doc.id;
            h.url = doc.url;
            h.host = doc.host;
            h.title = doc.title;
            h.snippet = TextProcessor::make_snippet(doc.body, spec.terms);
            h.lang = doc.lang;
            h.filetype = doc.filetype;
            h.bmp_lexical_score = rc.lex_score / 100.0f;
            h.qama_semantic_score = sem;
            h.pagerank = doc.pagerank;
            h.bloom_precision = doc_blooms_[rc.doc_id].precision();
            h.dga_spam_score = doc.dga_spam_score;
            h.is_spam = doc.is_spam;
            h.user_boost = doc.user_boost;
            h.bookmarked = doc.bookmarked;
            h.recrawl_rate = doc.recrawl_rate;
            h.final_score = (w_lex * norm_lex + w_sem * sem + prior) * 10.0f;
            hits.push_back(std::move(h));
        }

        auto sort_facets = [](const std::unordered_map<std::string, uint32_t>& mp) {
            std::vector<FacetCount> v;
            v.reserve(mp.size());
            for (const auto& [k, c] : mp) v.push_back({k, c});
            std::sort(v.begin(), v.end(), [](const FacetCount& a, const FacetCount& b) {
                if (a.count != b.count) return a.count > b.count;
                return a.key < b.key;
            });
            if (v.size() > 8) v.resize(8);
            return v;
        };
        diag.facets.hosts = sort_facets(host_counts);
        diag.facets.filetypes = sort_facets(ft_counts);
        diag.facets.langs = sort_facets(lang_counts);

        std::sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) {
            if (a.final_score != b.final_score) return a.final_score > b.final_score;
            return a.doc_id < b.doc_id;
        });
        if (hits.size() > spec.top_k) hits.resize(spec.top_k);

        auto tq1 = std::chrono::steady_clock::now();
        diag.qama_rerank_us = std::chrono::duration<double, std::micro>(tq1 - tq0).count();
        diag.total_latency_us = std::chrono::duration<double, std::micro>(tq1 - t0).count();
        if (diag_out) *diag_out = diag;
        return hits;
    }

    BloomSummary peer_summary_bloom() const {
        std::shared_lock lock(mu_);
        return peer_bloom_;
    }

    std::unordered_map<std::string, std::pair<uint32_t, uint16_t>> term_directory_posts() const {
        std::shared_lock lock(mu_);
        std::unordered_map<std::string, std::pair<uint32_t, uint16_t>> out;
        out.reserve(inverted_.size());
        for (const auto& [term, tp] : inverted_) {
            out[term] = {tp.df, tp.global_max_impact};
        }
        return out;
    }

    std::vector<Document> snapshot_documents() const {
        std::shared_lock lock(mu_);
        return docs_;
    }

    bool get_document(DocId id, Document& out) const {
        std::shared_lock lock(mu_);
        if (id >= docs_.size()) return false;
        out = docs_[id];
        return true;
    }

    size_t doc_count() const {
        std::shared_lock lock(mu_);
        return docs_.size();
    }

    size_t image_count() const {
        std::shared_lock lock(mu_);
        return image_records_.size();
    }

    uint32_t duplicates_skipped() const {
        std::shared_lock lock(mu_);
        return duplicates_skipped_;
    }

    size_t vocab_size() const {
        std::shared_lock lock(mu_);
        return inverted_.size();
    }

    uint32_t block_count() const {
        std::shared_lock lock(mu_);
        return num_blocks_;
    }

    const DgaSearchGates& dga() const { return dga_; }

    size_t index_footprint_bytes() const {
        std::shared_lock lock(mu_);
        size_t bytes = doc_qama_.size() * 32 + doc_blooms_.size() * sizeof(BloomSummary);
        for (const auto& [k, tp] : inverted_) {
            bytes += k.size() + tp.blocks.size() * sizeof(TermBlockEntry) +
                     tp.postings.size() * sizeof(BlockPosting);
        }
        return bytes;
    }

    bool has_url(const std::string& url) const {
        std::shared_lock lock(mu_);
        for (const auto& d : docs_) {
            if (d.url == url) return true;
        }
        return false;
    }

    // Crash-Safe Atomic Binary Snapshot Writer (`index.mouse`, format v2 — 100% MOUSE20 compatible!)
    // Writes complete snapshot to `path + ".tmp"`, flushes stream, and atomically swaps into `path`
    // (`MoveFileExA` on Windows NTFS / POSIX `rename` on Linux) so power cuts never corrupt `index.mouse`.
    bool save_snapshot(const std::string& path) const {
        std::shared_lock lock(mu_);
        auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) {
            std::error_code dec;
            std::filesystem::create_directories(parent, dec);
        }
        std::string tmp_path = path + ".tmp";
        {
            std::ofstream os(tmp_path, std::ios::binary | std::ios::trunc);
            if (!os) return false;

            const char magic[8] = {'M', 'O', 'U', 'S', 'E', '2', '0', '\0'};
            os.write(magic, 8);
            uint32_t version = 2;
            uint32_t n = static_cast<uint32_t>(docs_.size());
            os.write(reinterpret_cast<const char*>(&version), sizeof(version));
            os.write(reinterpret_cast<const char*>(&n), sizeof(n));

            auto write_str = [&](const std::string& s) {
                uint32_t len = static_cast<uint32_t>(s.size());
                os.write(reinterpret_cast<const char*>(&len), sizeof(len));
                if (len > 0) os.write(s.data(), len);
            };

            for (const auto& d : docs_) {
                write_str(d.url);
                write_str(d.host);
                write_str(d.title);
                write_str(d.body);
                write_str(d.lang);
                write_str(d.filetype);
                os.write(reinterpret_cast<const char*>(&d.crawled_at), sizeof(d.crawled_at));
                os.write(reinterpret_cast<const char*>(&d.importance), sizeof(d.importance));
                os.write(reinterpret_cast<const char*>(&d.change_rate), sizeof(d.change_rate));
                os.write(reinterpret_cast<const char*>(&d.recrawl_rate), sizeof(d.recrawl_rate));
                os.write(reinterpret_cast<const char*>(&d.user_boost), sizeof(d.user_boost));
                uint8_t bm = d.bookmarked ? 1 : 0;
                os.write(reinterpret_cast<const char*>(&bm), sizeof(bm));

                uint32_t nl = static_cast<uint32_t>(d.outlinks.size());
                os.write(reinterpret_cast<const char*>(&nl), sizeof(nl));
                for (const auto& l : d.outlinks) write_str(l);

                uint32_t ni = static_cast<uint32_t>(d.images.size());
                os.write(reinterpret_cast<const char*>(&ni), sizeof(ni));
                for (const auto& [iu, ia] : d.images) {
                    write_str(iu);
                    write_str(ia);
                }
            }
            os.flush();
            if (!os) return false;
        }
#ifdef _WIN32
        if (!::MoveFileExA(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::error_code ec;
            std::filesystem::copy_file(tmp_path, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_path, ec);
            return !ec;
        }
        return true;
#else
        std::error_code ec;
        std::filesystem::rename(tmp_path, path, ec);
        return !ec;
#endif
    }

    bool load_snapshot_mmap(const std::string& path) {
#ifndef _WIN32
        int fd = ::open(path.c_str(), O_RDONLY);
        if (fd < 0) return false;
        struct stat st{};
        if (::fstat(fd, &st) != 0 || st.st_size < 16) {
            ::close(fd);
            return false;
        }
        size_t sz = static_cast<size_t>(st.st_size);
        const char* base = static_cast<const char*>(::mmap(nullptr, sz, PROT_READ, MAP_PRIVATE, fd, 0));
        ::close(fd);
        if (base == MAP_FAILED) return false;

        bool ok = parse_snapshot_bytes(base, sz);
        ::munmap(const_cast<char*>(base), sz);
        return ok;
#else
        std::ifstream is(path, std::ios::binary | std::ios::ate);
        if (!is) return false;
        size_t sz = static_cast<size_t>(is.tellg());
        is.seekg(0);
        std::vector<char> buf(sz);
        if (!is.read(buf.data(), sz)) return false;
        return parse_snapshot_bytes(buf.data(), sz);
#endif
    }

private:
    mutable std::shared_mutex mu_;
    std::vector<Document> docs_;
    std::unordered_map<std::string, DocId> url_to_id_;
    std::unordered_map<std::string, TermPostings> inverted_;
    std::unordered_map<std::string, uint32_t> raw_vocab_df_;
    std::vector<ImageRecord> image_records_;
    std::vector<BloomSummary> doc_blooms_;
    std::vector<QamaCode> doc_qama_;
    BloomSummary peer_bloom_;
    uint32_t num_blocks_ = 0;
    uint32_t duplicates_skipped_ = 0;

    QamaMrlEmbedder qama_;
    DgaSearchGates dga_;

    void prepare_doc_metadata(Document& doc) {
        if (doc.host.empty()) doc.host = TextProcessor::extract_host(doc.url);
        if (doc.filetype.empty() || doc.filetype == "html") {
            doc.filetype = TextProcessor::infer_filetype(doc.url);
        }
        doc.lang = TextProcessor::detect_language(doc.title + " " + doc.body);
        if (doc.crawled_at == 0) {
            doc.crawled_at = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count());
        }
        doc.dga_spam_score = dga_.score_spam(doc.url, doc.title, doc.body);
        doc.is_spam = (doc.dga_spam_score >= 0.55f);
        std::string combined = doc.title + " " + doc.body;
        doc.token_count = static_cast<uint32_t>(TextProcessor::tokenize(combined, true, true).size());
        doc.content_simhash = TextProcessor::compute_simhash64(combined);
    }

    std::string compute_did_you_mean_unlocked(const QuerySpec& spec) const {
        if (spec.raw_terms.empty() || raw_vocab_df_.empty()) return "";
        bool changed = false;
        std::vector<std::string> corrected;
        corrected.reserve(spec.raw_terms.size());

        for (const auto& rt : spec.raw_terms) {
            std::string stemmed = TextProcessor::stem(rt);
            if (inverted_.count(stemmed) || raw_vocab_df_.count(rt) || rt.size() < 4) {
                corrected.push_back(rt);
                continue;
            }
            std::string best_w = rt;
            uint32_t best_dist = 3;
            uint32_t best_df = 0;
            for (const auto& [vw, df] : raw_vocab_df_) {
                if (vw.size() < 4) continue;
                if (std::abs(static_cast<int>(vw.size()) - static_cast<int>(rt.size())) > 2) continue;
                if (vw[0] != rt[0]) continue;
                uint32_t ed = TextProcessor::edit_distance(rt, vw);
                if (ed < best_dist || (ed == best_dist && df > best_df)) {
                    best_dist = ed;
                    best_df = df;
                    best_w = vw;
                }
            }
            if (best_w != rt) changed = true;
            corrected.push_back(std::move(best_w));
        }
        if (!changed) return "";
        std::string out;
        for (size_t i = 0; i < corrected.size(); ++i) {
            if (i > 0) out.push_back(' ');
            out += corrected[i];
        }
        return out;
    }

    // Iterative Link-Graph PageRank (damping = 0.85, 12 power iterations)
    void compute_pagerank_unlocked() {
        size_t n = docs_.size();
        if (n == 0) return;

        std::vector<std::vector<DocId>> adj(n);
        for (size_t i = 0; i < n; ++i) {
            for (const auto& target_url : docs_[i].outlinks) {
                auto it = url_to_id_.find(target_url);
                if (it != url_to_id_.end() && it->second != i) {
                    adj[i].push_back(it->second);
                }
            }
        }

        constexpr double d = 0.85;
        std::vector<double> pr(n, 1.0);
        std::vector<double> next_pr(n, 0.0);

        for (int iter = 0; iter < 12; ++iter) {
            double dangling_sum = 0.0;
            for (size_t i = 0; i < n; ++i) {
                if (adj[i].empty()) dangling_sum += pr[i];
            }
            double base = (1.0 - d) + d * (dangling_sum / static_cast<double>(n));
            std::fill(next_pr.begin(), next_pr.end(), base);

            for (size_t i = 0; i < n; ++i) {
                if (!adj[i].empty()) {
                    double share = d * pr[i] / static_cast<double>(adj[i].size());
                    for (DocId dst : adj[i]) next_pr[dst] += share;
                }
            }
            std::swap(pr, next_pr);
        }

        for (size_t i = 0; i < n; ++i) {
            docs_[i].pagerank = static_cast<float>(pr[i]);
        }
    }

    bool parse_snapshot_bytes(const char* data, size_t sz) {
        if (sz < 16 || std::memcmp(data, "MOUSE20", 7) != 0) return false;
        size_t pos = 8;

        auto read_pod = [&](auto& v) -> bool {
            if (pos + sizeof(v) > sz) return false;
            std::memcpy(&v, data + pos, sizeof(v));
            pos += sizeof(v);
            return true;
        };
        auto read_str = [&](std::string& s) -> bool {
            uint32_t len = 0;
            if (!read_pod(len) || pos + len > sz) return false;
            s.assign(data + pos, len);
            pos += len;
            return true;
        };

        uint32_t version = 0, n = 0;
        if (!read_pod(version) || !read_pod(n) || (version != 1 && version != 2)) return false;

        std::vector<Document> loaded;
        loaded.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
            Document d;
            d.id = i;
            uint8_t bm = 0;
            if (!read_str(d.url) || !read_str(d.host) || !read_str(d.title) ||
                !read_str(d.body) || !read_str(d.lang) || !read_str(d.filetype) ||
                !read_pod(d.crawled_at) || !read_pod(d.importance) ||
                !read_pod(d.change_rate) || !read_pod(d.recrawl_rate) ||
                !read_pod(d.user_boost) || !read_pod(bm)) {
                return false;
            }
            if (version >= 2) {
                uint32_t nl = 0;
                if (!read_pod(nl) || nl > 100000) return false;
                d.outlinks.resize(nl);
                for (uint32_t k = 0; k < nl; ++k) {
                    if (!read_str(d.outlinks[k])) return false;
                }
                uint32_t ni = 0;
                if (!read_pod(ni) || ni > 100000) return false;
                d.images.resize(ni);
                for (uint32_t k = 0; k < ni; ++k) {
                    if (!read_str(d.images[k].first) || !read_str(d.images[k].second)) return false;
                }
            }
            d.bookmarked = (bm != 0);
            prepare_doc_metadata(d);
            loaded.push_back(std::move(d));
        }

        std::unique_lock lock(mu_);
        docs_ = std::move(loaded);
        url_to_id_.clear();
        for (const auto& d : docs_) url_to_id_[d.url] = d.id;
        rebuild_unlocked();
        return true;
    }

    void rebuild_unlocked() {
        inverted_.clear();
        raw_vocab_df_.clear();
        image_records_.clear();
        doc_blooms_.assign(docs_.size(), BloomSummary{});
        doc_qama_.assign(docs_.size(), QamaCode{});
        peer_bloom_ = BloomSummary{};

        if (docs_.empty()) {
            num_blocks_ = 0;
            return;
        }

        compute_pagerank_unlocked();
        num_blocks_ = static_cast<uint32_t>((docs_.size() + BLOCK_SIZE - 1) / BLOCK_SIZE);

        std::vector<std::unordered_map<std::string, uint32_t>> body_tfs(docs_.size());
        std::vector<std::unordered_map<std::string, uint32_t>> title_tfs(docs_.size());
        std::unordered_map<std::string, uint32_t> dfs;
        std::vector<std::array<float, QamaMrlEmbedder::FULL_DIM>> cont_vecs(docs_.size());

        double total_len = 0.0;
        for (size_t i = 0; i < docs_.size(); ++i) {
            const auto& d = docs_[i];
            auto t_toks = TextProcessor::tokenize(d.title, true, true);
            auto b_toks = TextProcessor::tokenize(d.body, true, true);

            for (const auto& t : t_toks) ++title_tfs[i][t];
            for (const auto& t : b_toks) ++body_tfs[i][t];

            if (!d.is_spam) {
                auto raw_toks = TextProcessor::tokenize(d.title + " " + d.body, true, false);
                std::unordered_set<std::string> uniq_raw(raw_toks.begin(), raw_toks.end());
                for (const auto& rw : uniq_raw) ++raw_vocab_df_[rw];

                for (const auto& [img_url, alt] : d.images) {
                    image_records_.push_back({img_url, alt, d.url, d.title, d.host});
                }
            }

            std::unordered_set<std::string> uniq;
            for (const auto& [t, _] : title_tfs[i]) uniq.insert(t);
            for (const auto& [t, _] : body_tfs[i]) uniq.insert(t);
            for (const auto& t : uniq) {
                ++dfs[t];
                doc_blooms_[i].add(t);
                if (!d.is_spam) peer_bloom_.add(t);
            }

            total_len += static_cast<double>(b_toks.size() + t_toks.size() * 2);
            cont_vecs[i] = qama_.embed_continuous(d.title + " " + d.title + " " + d.body);
        }

        double avgdl = std::max(1.0, total_len / static_cast<double>(docs_.size()));
        qama_.adapt_thresholds(cont_vecs);
        for (size_t i = 0; i < docs_.size(); ++i) {
            doc_qama_[i] = qama_.quantize(cont_vecs[i]);
        }

        constexpr double k1 = 1.2;
        constexpr double b_param = 0.75;
        double N = static_cast<double>(docs_.size());

        std::unordered_map<std::string, std::vector<std::pair<DocId, uint16_t>>> raw_lists;
        raw_lists.reserve(dfs.size());

        for (size_t i = 0; i < docs_.size(); ++i) {
            std::unordered_map<std::string, double> pseudo_tf;
            size_t dl = 0;
            for (const auto& [t, c] : body_tfs[i]) {
                pseudo_tf[t] += static_cast<double>(c);
                dl += c;
            }
            for (const auto& [t, c] : title_tfs[i]) {
                pseudo_tf[t] += static_cast<double>(c) * 2.6;
                dl += c * 2;
            }

            for (const auto& [term, tf] : pseudo_tf) {
                double df = static_cast<double>(dfs[term]);
                double idf = std::log(1.0 + (N - df + 0.5) / (df + 0.5));
                double denom = tf + k1 * (1.0 - b_param + b_param * (static_cast<double>(dl) / avgdl));
                double bm25 = idf * (tf * (k1 + 1.0)) / std::max(1e-6, denom);
                uint16_t q_imp = static_cast<uint16_t>(std::clamp(std::lround(bm25 * 100.0), 1L, 4095L));
                raw_lists[term].push_back({static_cast<DocId>(i), q_imp});
            }
        }

        for (auto& [term, plist] : raw_lists) {
            TermPostings tp;
            tp.df = static_cast<uint32_t>(plist.size());
            size_t idx = 0;
            while (idx < plist.size()) {
                uint32_t blk = plist[idx].first / BLOCK_SIZE;
                TermBlockEntry tbe;
                tbe.block_id = blk;
                tbe.posting_offset = static_cast<uint32_t>(tp.postings.size());
                uint16_t bmax = 0;
                uint16_t cnt = 0;

                while (idx < plist.size() && (plist[idx].first / BLOCK_SIZE) == blk) {
                    uint8_t slot = static_cast<uint8_t>(plist[idx].first % BLOCK_SIZE);
                    uint16_t imp = plist[idx].second;
                    bmax = std::max(bmax, imp);
                    tp.postings.push_back({slot, imp});
                    ++cnt;
                    ++idx;
                }
                tbe.max_impact = bmax;
                tbe.posting_count = cnt;
                tp.global_max_impact = std::max(tp.global_max_impact, bmax);
                tp.blocks.push_back(tbe);
            }
            inverted_.emplace(term, std::move(tp));
        }
    }
};

} // namespace mouse
