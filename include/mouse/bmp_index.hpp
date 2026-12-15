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
// Paper #5 (SPLATE-style weighted query expansion), and Aditya's DGA spam/intent gates.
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

    DocId upsert_document(Document doc, bool rebuild_now = true) {
        std::unique_lock lock(mu_);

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

        // Run Aditya's DGA 4-bit Boolean circuit for instant spam scoring (0 FLOPs)
        doc.dga_spam_score = dga_.score_spam(doc.url, doc.title, doc.body);
        doc.is_spam = (doc.dga_spam_score >= 0.55f);

        auto tokens = TextProcessor::tokenize(doc.title + " " + doc.body, true, true);
        doc.token_count = static_cast<uint32_t>(tokens.size());

        DocId assigned_id = 0;
        auto it = url_to_id_.find(doc.url);
        if (it != url_to_id_.end()) {
            assigned_id = it->second;
            doc.id = assigned_id;
            // Preserve user curation flags on re-crawl
            doc.user_boost = docs_[assigned_id].user_boost;
            doc.bookmarked = docs_[assigned_id].bookmarked;
            docs_[assigned_id] = std::move(doc);
        } else {
            assigned_id = static_cast<DocId>(docs_.size());
            doc.id = assigned_id;
            url_to_id_[doc.url] = assigned_id;
            docs_.push_back(std::move(doc));
        }

        if (rebuild_now) {
            rebuild_unlocked();
        }
        return assigned_id;
    }

    void upsert_batch(std::vector<Document> batch) {
        std::unique_lock lock(mu_);
        for (auto& d : batch) {
            if (d.host.empty()) d.host = TextProcessor::extract_host(d.url);
            d.filetype = TextProcessor::infer_filetype(d.url);
            d.lang = TextProcessor::detect_language(d.title + " " + d.body);
            if (d.crawled_at == 0) {
                d.crawled_at = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count());
            }
            d.dga_spam_score = dga_.score_spam(d.url, d.title, d.body);
            d.is_spam = (d.dga_spam_score >= 0.55f);
            d.token_count = static_cast<uint32_t>(
                TextProcessor::tokenize(d.title + " " + d.body, true, true).size());

            auto it = url_to_id_.find(d.url);
            if (it != url_to_id_.end()) {
                d.id = it->second;
                docs_[d.id] = std::move(d);
            } else {
                d.id = static_cast<DocId>(docs_.size());
                url_to_id_[d.url] = d.id;
                docs_.push_back(std::move(d));
            }
        }
        rebuild_unlocked();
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

    // Core Search: BMP 2-Phase Block-Max Pruning + Proof Bloom check + QAMA 2-bit MRL fusion + DGA gate
    std::vector<SearchHit> search(const QuerySpec& spec,
                                  SearchDiagnostics* diag_out = nullptr,
                                  const BloomSummary* exclude_urls_bloom = nullptr) const {
        std::shared_lock lock(mu_);
        auto t0 = std::chrono::steady_clock::now();

        SearchDiagnostics diag;
        diag.total_blocks = num_blocks_;
        if (docs_.empty() || (spec.terms.empty() && spec.phrases.empty())) {
            if (diag_out) *diag_out = diag;
            return {};
        }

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

        // Resolve active terms in inverted index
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
        std::vector<std::vector<std::pair<const TermPostings*, const TermBlockEntry*>>> block_postings(num_blocks_);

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

        // Partial/full sort blocks in decreasing upper-bound order
        std::sort(candidate_blocks.begin(), candidate_blocks.end(), [&](uint32_t a, uint32_t b) {
            if (block_ub[a] != block_ub[b]) return block_ub[a] > block_ub[b];
            return a < b;
        });

        // Index per-term block pointers for candidate blocks
        std::vector<std::vector<std::pair<float, std::pair<const TermPostings*, const TermBlockEntry*>>>> per_block_slices(num_blocks_);
        for (const auto& at : active) {
            for (const auto& b_entry : at.tp->blocks) {
                per_block_slices[b_entry.block_id].push_back({at.weight, {at.tp, &b_entry}});
            }
        }

        // BMP Phase 2: Evaluate blocks in decreasing upper bound with alpha early-stopping
        float alpha = std::clamp(spec.alpha, 0.25f, 1.0f);
        // When semantic re-ranking is OFF, shortlist size = exact top_k for maximum pruning;
        // when semantic re-ranking is ON, shortlist a slightly wider pool (2*top_k) for neural/QAMA fusion.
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
                        // Verify exact token exclusion if Bloom filter says maybe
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
            // Exact BMP stopping condition: remaining blocks cannot exceed current_threshold / alpha!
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

        // If semantic mode is enabled and lexical shortlist has fewer than top_k hits,
        // scan QAMA 2-bit codes via pure XOR+POPCOUNT to recover zero-keyword-overlap semantic matches!
        if (spec.use_semantic && heap.size() < spec.top_k) {
            std::unordered_set<DocId> in_heap;
            for (const auto& rc : heap) in_heap.insert(rc.doc_id);
            for (DocId did = 0; did < docs_.size(); ++did) {
                if (in_heap.count(did)) continue;
                float qsim = QamaMrlEmbedder::similarity(q_code, doc_qama_[did], spec.mrl_dims);
                if (qsim >= 0.42f && passes_filters(docs_[did], diag.spam_filtered_count)) {
                    heap.push_back({did, 0.0f});
                }
            }
        }

        float max_lex = 1.0f;
        for (const auto& rc : heap) max_lex = std::max(max_lex, rc.lex_score);

        // Dynamic BM25 vs Semantic weight steered by DGA query intent
        float w_lex = spec.use_semantic ? 0.72f : 1.0f;
        float w_sem = spec.use_semantic ? 0.28f : 0.0f;
        if (spec.use_semantic && diag.query_intent == "RESEARCH_IR") {
            w_lex = 0.64f;
            w_sem = 0.36f;
        }

        std::vector<SearchHit> hits;
        hits.reserve(heap.size());
        for (const auto& rc : heap) {
            const auto& doc = docs_[rc.doc_id];
            float norm_lex = rc.lex_score / max_lex;
            float sem = spec.use_semantic
                ? QamaMrlEmbedder::similarity(q_code, doc_qama_[rc.doc_id], spec.mrl_dims)
                : 0.0f;
            float prior = 0.04f * std::clamp(doc.importance, 0.1f, 3.0f) +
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
            h.bloom_precision = doc_blooms_[rc.doc_id].precision();
            h.dga_spam_score = doc.dga_spam_score;
            h.is_spam = doc.is_spam;
            h.user_boost = doc.user_boost;
            h.bookmarked = doc.bookmarked;
            h.recrawl_rate = doc.recrawl_rate;
            h.final_score = (w_lex * norm_lex + w_sem * sem + prior) * 10.0f;
            hits.push_back(std::move(h));
        }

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

    // Proof (WI'06) + MINERVA metadata accessors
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

    size_t vocab_size() const {
        std::shared_lock lock(mu_);
        return inverted_.size();
    }

    uint32_t block_count() const {
        std::shared_lock lock(mu_);
        return num_blocks_;
    }

    const DgaSearchGates& dga() const { return dga_; }

    // Estimate index memory footprint in bytes (BMP postings + QAMA 2-bit + Proof Bloom)
    size_t index_footprint_bytes() const {
        std::shared_lock lock(mu_);
        size_t bytes = doc_qama_.size() * 32 + doc_blooms_.size() * sizeof(BloomSummary);
        for (const auto& [k, tp] : inverted_) {
            bytes += k.size() + tp.blocks.size() * sizeof(TermBlockEntry) +
                     tp.postings.size() * sizeof(BlockPosting);
        }
        return bytes;
    }

    // Binary snapshot writer + POSIX mmap zero-copy reader (`index.mouse`)
    bool save_snapshot(const std::string& path) const {
        std::shared_lock lock(mu_);
        std::filesystem::create_directories(std::filesystem::path(path).parent_path());
        std::ofstream os(path, std::ios::binary | std::ios::trunc);
        if (!os) return false;

        const char magic[8] = {'M', 'O', 'U', 'S', 'E', '2', '0', '\0'};
        os.write(magic, 8);
        uint32_t version = 1;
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
        }
        return static_cast<bool>(os);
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
    std::vector<BloomSummary> doc_blooms_;
    std::vector<QamaCode> doc_qama_;
    BloomSummary peer_bloom_;
    uint32_t num_blocks_ = 0;

    QamaMrlEmbedder qama_;
    DgaSearchGates dga_;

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
        if (!read_pod(version) || !read_pod(n) || version != 1) return false;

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
            d.bookmarked = (bm != 0);
            d.dga_spam_score = dga_.score_spam(d.url, d.title, d.body);
            d.is_spam = (d.dga_spam_score >= 0.55f);
            d.token_count = static_cast<uint32_t>(
                TextProcessor::tokenize(d.title + " " + d.body, true, true).size());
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
        doc_blooms_.assign(docs_.size(), BloomSummary{});
        doc_qama_.assign(docs_.size(), QamaCode{});
        peer_bloom_ = BloomSummary{};

        if (docs_.empty()) {
            num_blocks_ = 0;
            return;
        }

        num_blocks_ = static_cast<uint32_t>((docs_.size() + BLOCK_SIZE - 1) / BLOCK_SIZE);

        // Tokenize all documents + compute average length for BM25 + continuous embeddings for QAMA EMA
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

        // Build quantized BM25 postings grouped into BMP blocks of size BLOCK_SIZE
        constexpr double k1 = 1.2;
        constexpr double b_param = 0.75;
        double N = static_cast<double>(docs_.size());

        // Temporary per-term flat list of (DocId, quantized_impact) in ascending DocId order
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
                pseudo_tf[t] += static_cast<double>(c) * 2.6; // Title field boost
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

        // Pack into BMP block-max layout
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
