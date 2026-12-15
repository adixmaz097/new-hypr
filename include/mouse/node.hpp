#pragma once

#include "mouse/bmp_index.hpp"
#include "mouse/crawler.hpp"
#include "mouse/file_indexer.hpp"
#include "mouse/http_server.hpp"
#include "mouse/intranet_crawlers.hpp"
#include "mouse/json.hpp"
#include "mouse/p2p.hpp"
#include "mouse/types.hpp"

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace mouse {

class MouseNode {
public:
    MouseNode(std::string peer_id,
              std::string specialization,
              std::string data_dir,
              std::string web_root = "web")
        : peer_id_(std::move(peer_id)),
          data_dir_(std::move(data_dir)),
          web_root_(std::move(web_root)),
          p2p_(peer_id_, std::move(specialization)) {
        frontier_.set_focus_keywords({
            "search", "p2p", "c++20", "sparse", "pruning", "matryoshka", "quantization", "crawl", "logic"
        });
        std::filesystem::create_directories(data_dir_);
    }

    ~MouseNode() {
        stop_spider();
        stop_proxy();
        stop_http();
    }

    BmpIndex& index() { return index_; }
    const BmpIndex& index() const { return index_; }
    MinervaP2PRouter& p2p() { return p2p_; }
    TresTreeFrontier& frontier() { return frontier_; }

    void set_admin_token(std::string token) {
        std::lock_guard<std::mutex> lk(admin_mu_);
        admin_token_ = std::move(token);
    }

    std::string snapshot_path() const { return data_dir_ + "/index.mouse"; }
    std::string corpus_jsonl_path() const { return data_dir_ + "/corpus.jsonl"; }

    bool load_or_seed(const std::vector<Document>& seed_docs) {
        if (std::filesystem::exists(snapshot_path()) && index_.load_snapshot_mmap(snapshot_path())) {
            recompute_polite_schedule(12.0, 2.5);
            return true;
        }
        if (!seed_docs.empty()) {
            index_.upsert_batch(seed_docs);
            recompute_polite_schedule(12.0, 2.5);
            index_.save_snapshot(snapshot_path());
        }
        return false;
    }

    PoliteCrawlScheduleResult recompute_polite_schedule(double budget_R, double host_cap_Rh) {
        auto docs = index_.snapshot_documents();
        last_schedule_ = PoliteLambdaScheduler::solve(docs, budget_R, host_cap_Rh);
        last_budget_R_ = budget_R;
        last_host_cap_Rh_ = host_cap_Rh;
        index_.update_recrawl_rates(last_schedule_.optimal_rates);
        return last_schedule_;
    }

    bool start_http(const std::string& bind_ip, uint16_t port) {
        port_ = port;
        p2p_.set_self_port(port);
        return server_.start_background(bind_ip, port, [this](const HttpRequest& req) {
            return route_http(req);
        });
    }

    void stop_http() { server_.stop(); }

    // YaCy-style HTTP Proxy Auto-Indexer listener (forwards HTTP pages & auto-indexes visited HTML)
    bool start_proxy(const std::string& bind_ip, uint16_t proxy_port) {
        if (proxy_running_.load()) return true;
        bool ok = proxy_server_.start_background(bind_ip, proxy_port, [this](const HttpRequest& req) {
            return handle_proxy_request(req);
        });
        if (ok) {
            proxy_port_ = proxy_port;
            proxy_running_.store(true);
        }
        return ok;
    }

    void stop_proxy() {
        if (!proxy_running_.exchange(false)) return;
        proxy_server_.stop();
    }

    // Autonomous Background Multi-Page Spider (TRES Frontier + robots.txt + SimHash dedup + PageRank)
    void start_spider(size_t max_pages = 6, size_t max_per_leaf = 2) {
        stop_spider();
        spider_running_.store(true);
        spider_thread_ = std::thread([this, max_pages, max_per_leaf]() {
            size_t crawled = 0;
            while (spider_running_.load() && crawled < max_pages) {
                auto batch = frontier_.pop_best_batch(1, max_per_leaf);
                if (batch.empty()) {
                    append_spider_log("Frontier empty — background spider idle.");
                    break;
                }
                const auto& cand = batch.front();
                double delay_sec = 0.2;
                if (!robots_.check_url(cand.url, &delay_sec)) {
                    ++spider_robots_blocked_;
                    append_spider_log("[robots.txt DISALLOW] Skipped " + cand.url);
                    continue;
                }

                std::string html, err;
                if (!WebExtractor::fetch_url(cand.url, html, err)) {
                    append_spider_log("[FETCH SKIP] " + cand.url + " (" + err + ")");
                    continue;
                }

                WebExtractor::ParsedPage parsed;
                Document d;
                std::string uext = FileIndexer::extension_of(cand.url);
                if (uext == "pdf" || uext == "docx" || uext == "xlsx" || uext == "pptx" || uext == "odt" || uext == "epub") {
                    if (!FileIndexer::parse_file_bytes(html, uext, cand.url, cand.url,
                                                       TextProcessor::extract_host(cand.url), d)) {
                        append_spider_log("[PARSE SKIP] " + cand.url);
                        continue;
                    }
                } else {
                    parsed = WebExtractor::parse_html(html, cand.url);
                    d.url = cand.url;
                    d.title = parsed.title;
                    d.body = parsed.clean_text;
                    d.images = parsed.images;
                    for (const auto& [lu, _] : parsed.outlinks) d.outlinks.push_back(lu);
                    d.importance = 1.4f;
                    d.change_rate = 0.3f;
                }

                bool dup = false;
                DocId id = index_.upsert_document(d, true, &dup);
                if (dup) {
                    append_spider_log("[SIMHASH DEDUP] Skipped duplicate mirror " + cand.url);
                } else {
                    Document saved;
                    index_.get_document(id, saved);
                    if (!saved.is_spam) append_corpus_jsonl(saved);
                    float rel = saved.is_spam ? 0.05f : 0.78f;
                    size_t new_links = 0;
                    for (const auto& [lu, anchor] : parsed.outlinks) {
                        if (new_links < 40 && frontier_.push_candidate(lu, anchor, rel, cand.depth + 1)) {
                            ++new_links;
                        }
                    }
                    ++spider_pages_indexed_;
                    append_spider_log("[INDEXED #" + std::to_string(id) + "] " + saved.title +
                                      " (+" + std::to_string(new_links) + " links, +" +
                                      std::to_string(parsed.images.size()) + " imgs)");
                }

                ++crawled;
                if (crawled % 20 == 0) {
                    recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                    index_.save_snapshot(snapshot_path());
                }

                int sleep_ms = static_cast<int>(std::clamp(delay_sec * 1000.0, 80.0, 1200.0));
                for (int elapsed = 0; elapsed < sleep_ms && spider_running_.load(); elapsed += 40) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(40));
                }
            }
            if (crawled > 0) {
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
            }
            spider_running_.store(false);
        });
    }

    void stop_spider() {
        spider_running_.store(false);
        if (spider_thread_.joinable()) {
            spider_thread_.join();
        }
    }

    static double read_process_rss_mb() {
#ifndef _WIN32
        std::ifstream f("/proc/self/status");
        std::string line;
        while (std::getline(f, line)) {
            if (line.rfind("VmRSS:", 0) == 0) {
                std::istringstream iss(line.substr(6));
                double kb = 0.0;
                iss >> kb;
                return kb / 1024.0;
            }
        }
#endif
        return 6.8;
    }

private:
    std::string peer_id_;
    std::string data_dir_;
    std::string web_root_;
    uint16_t port_ = 8080;

    BmpIndex index_;
    MinervaP2PRouter p2p_;
    TresTreeFrontier frontier_;
    RobotsTxtCache robots_;
    HttpServer server_;

    // HTTP Proxy Auto-Indexer state
    HttpServer proxy_server_;
    std::atomic<bool> proxy_running_{false};
    uint16_t proxy_port_ = 0;
    std::atomic<uint32_t> proxy_indexed_count_{0};

    // Autonomous Background Spider state
    std::thread spider_thread_;
    std::atomic<bool> spider_running_{false};
    std::atomic<uint32_t> spider_pages_indexed_{0};
    std::atomic<uint32_t> spider_robots_blocked_{0};
    mutable std::mutex log_mu_;
    std::deque<std::string> spider_logs_;

    // Optional Admin Token lock & JSONL dataset writer lock
    mutable std::mutex admin_mu_;
    mutable std::mutex jsonl_mu_;
    std::string admin_token_;

    PoliteCrawlScheduleResult last_schedule_;
    double last_budget_R_ = 12.0;
    double last_host_cap_Rh_ = 2.5;

    void append_corpus_jsonl(const Document& d) {
        std::lock_guard<std::mutex> lk(jsonl_mu_);
        std::ofstream ofs(corpus_jsonl_path(), std::ios::app | std::ios::binary);
        if (!ofs) return;
        json::Value rec = json::Object{};
        rec["doc_id"] = static_cast<int64_t>(d.id);
        rec["url"] = d.url;
        rec["host"] = d.host;
        rec["title"] = d.title;
        rec["lang"] = d.lang;
        rec["filetype"] = d.filetype;
        rec["body"] = d.body;
        ofs << json::dumps(rec) << "\n";
    }

    void append_spider_log(std::string line) {
        std::lock_guard<std::mutex> lk(log_mu_);
        spider_logs_.push_front(std::move(line));
        if (spider_logs_.size() > 30) spider_logs_.pop_back();
    }

    bool check_admin_authorized(const HttpRequest& req) const {
        std::lock_guard<std::mutex> lk(admin_mu_);
        if (admin_token_.empty()) return true;
        auto it = req.headers.find("x-mouse-token");
        return (it != req.headers.end() && it->second == admin_token_);
    }

    HttpResponse handle_proxy_request(const HttpRequest& req) {
        HttpResponse resp;
        std::string target_url;
        if (req.path.rfind("http://", 0) == 0 || req.path.rfind("https://", 0) == 0) {
            target_url = req.path + (req.query_string.empty() ? "" : ("?" + req.query_string));
        } else {
            auto it = req.query.find("url");
            if (it != req.query.end()) target_url = it->second;
        }
        if (target_url.empty()) {
            resp.status = 400;
            resp.body = "{\"error\":\"Pass HTTP URL via proxy request or ?url=...\"}";
            return resp;
        }

        std::string html, err;
        if (!WebExtractor::fetch_url(target_url, html, err)) {
            resp.status = 502;
            resp.body = "{\"error\":\"" + err + "\"}";
            return resp;
        }

        // Auto-index browsed page in Mouse!
        auto parsed = WebExtractor::parse_html(html, target_url);
        if (!parsed.clean_text.empty()) {
            Document d;
            d.url = target_url;
            d.title = parsed.title;
            d.body = parsed.clean_text;
            d.images = parsed.images;
            for (const auto& [lu, _] : parsed.outlinks) d.outlinks.push_back(lu);
            d.importance = 1.5f;
            d.change_rate = 0.3f;
            index_.upsert_document(d);
            index_.save_snapshot(snapshot_path());
            ++proxy_indexed_count_;
        }

        resp.content_type = "text/html; charset=utf-8";
        resp.body = std::move(html);
        return resp;
    }

    static json::Value serialize_hit(const SearchHit& h) {
        json::Value o = json::Object{};
        o["doc_id"] = static_cast<int64_t>(h.doc_id);
        o["url"] = h.url;
        o["host"] = h.host;
        o["title"] = h.title;
        o["snippet"] = h.snippet;
        o["lang"] = h.lang;
        o["filetype"] = h.filetype;
        o["origin_peer"] = h.origin_peer;
        o["final_score"] = h.final_score;
        o["bmp_lexical_score"] = h.bmp_lexical_score;
        o["qama_semantic_score"] = h.qama_semantic_score;
        o["pagerank"] = h.pagerank;
        o["bloom_precision"] = h.bloom_precision;
        o["dga_spam_score"] = h.dga_spam_score;
        o["is_spam"] = h.is_spam;
        o["user_boost"] = static_cast<int64_t>(h.user_boost);
        o["bookmarked"] = h.bookmarked;
        o["recrawl_rate"] = h.recrawl_rate;
        return o;
    }

    static json::Array serialize_facet_list(const std::vector<FacetCount>& v) {
        json::Array arr;
        for (const auto& fc : v) {
            json::Value item = json::Object{};
            item["key"] = fc.key;
            item["count"] = static_cast<int64_t>(fc.count);
            arr.push_back(std::move(item));
        }
        return arr;
    }

    HttpResponse route_http(const HttpRequest& req) {
        HttpResponse resp;

        // 1. Static SPA Web UI
        if (req.method == "GET" && (req.path == "/" || req.path == "/index.html")) {
            std::ifstream f(web_root_ + "/index.html");
            if (f) {
                std::ostringstream ss;
                ss << f.rdbuf();
                resp.content_type = "text/html; charset=utf-8";
                resp.body = ss.str();
                return resp;
            }
            resp.content_type = "text/plain; charset=utf-8";
            resp.body = "Mouse C++20 Search Engine running on peer " + peer_id_;
            return resp;
        }

        // 1b. W3C OpenSearch Description XML (Chrome / Edge / Firefox Default Search Engine integration!)
        if (req.method == "GET" && req.path == "/opensearch.xml") {
            auto hit = req.headers.find("host");
            std::string host = (hit != req.headers.end() && !hit->second.empty())
                ? hit->second
                : ("localhost:" + std::to_string(port_));
            auto xfp = req.headers.find("x-forwarded-proto");
            std::string scheme = (xfp != req.headers.end() && xfp->second == "https") ? "https" : "http";
            std::string base = scheme + "://" + host;

            resp.content_type = "application/opensearchdescription+xml; charset=utf-8";
            resp.body =
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">\n"
                "  <ShortName>Mouse Search</ShortName>\n"
                "  <Description>Mouse Lightweight C++20 P2P &amp; Intranet Search Engine</Description>\n"
                "  <InputEncoding>UTF-8</InputEncoding>\n"
                "  <Url type=\"text/html\" method=\"get\" template=\"" + base + "/?q={searchTerms}\"/>\n"
                "  <Url type=\"application/x-suggestions+json\" method=\"get\" template=\"" + base + "/api/opensearch-suggest?q={searchTerms}\"/>\n"
                "</OpenSearchDescription>\n";
            return resp;
        }

        // 1c. Live Autocomplete & OpenSearch Suggestions
        if (req.method == "GET" && (req.path == "/api/suggest" || req.path == "/api/opensearch-suggest")) {
            auto it = req.query.find("q");
            std::string q = (it != req.query.end()) ? it->second : "";
            auto sugs = index_.suggest_completions(q, 8);
            json::Array sarr;
            for (const auto& s : sugs) sarr.push_back(s);

            if (req.path == "/api/opensearch-suggest") {
                // Standard OpenSearch JSON array: [query, [suggestions...]]
                resp.body = json::dumps(json::Array{q, std::move(sarr)});
            } else {
                json::Value out = json::Object{};
                out["query"] = q;
                out["suggestions"] = std::move(sarr);
                resp.body = json::dumps(out);
            }
            return resp;
        }

        // 2. Main Search API (Local BMP + QAMA 2-bit MRL + PageRank + Spellcheck + Facets + MINERVA P2P)
        if (req.method == "GET" && req.path == "/api/search") {
            auto get_q = [&](const std::string& k, const std::string& def = "") -> std::string {
                auto it = req.query.find(k);
                return (it != req.query.end()) ? it->second : def;
            };

            std::string q_str = get_q("q", "");
            QuerySpec spec = TextProcessor::parse_query(q_str);
            try { spec.top_k = static_cast<size_t>(std::stoul(get_q("k", "12"))); } catch (...) {}
            try { spec.alpha = std::stof(get_q("alpha", "1.0")); } catch (...) {}
            try { spec.beta = std::stof(get_q("beta", "1.0")); } catch (...) {}
            try { spec.mrl_dims = static_cast<uint32_t>(std::stoul(get_q("mrl_dims", "128"))); } catch (...) {}
            spec.use_semantic = (get_q("semantic", "1") != "0" && get_q("semantic", "true") != "false");
            spec.use_p2p = (get_q("p2p", "1") != "0" && get_q("p2p", "true") != "false");
            spec.filter_spam = (get_q("spam_filter", "1") != "0" && get_q("spam_filter", "true") != "false");

            SearchDiagnostics diag;
            auto hits = p2p_.federated_search(index_, spec, &diag);

            json::Array hit_arr;
            for (const auto& h : hits) hit_arr.push_back(serialize_hit(h));

            json::Array routed_arr;
            for (const auto& pid : diag.routed_peers) routed_arr.push_back(pid);

            json::Value facets_obj = json::Object{};
            facets_obj["hosts"] = serialize_facet_list(diag.facets.hosts);
            facets_obj["filetypes"] = serialize_facet_list(diag.facets.filetypes);
            facets_obj["langs"] = serialize_facet_list(diag.facets.langs);

            json::Value d_obj = json::Object{};
            d_obj["total_latency_us"] = diag.total_latency_us;
            d_obj["local_bmp_us"] = diag.local_bmp_us;
            d_obj["qama_rerank_us"] = diag.qama_rerank_us;
            d_obj["dga_gate_us"] = diag.dga_gate_us;
            d_obj["p2p_federation_us"] = diag.p2p_federation_us;
            d_obj["total_blocks"] = static_cast<int64_t>(diag.total_blocks);
            d_obj["evaluated_blocks"] = static_cast<int64_t>(diag.evaluated_blocks);
            d_obj["pruned_blocks"] = static_cast<int64_t>(diag.pruned_blocks);
            d_obj["active_query_terms"] = static_cast<int64_t>(diag.active_query_terms);
            d_obj["expanded_query_terms"] = static_cast<int64_t>(diag.expanded_query_terms);
            d_obj["spam_filtered_count"] = static_cast<int64_t>(diag.spam_filtered_count);
            d_obj["duplicates_skipped"] = static_cast<int64_t>(diag.duplicates_skipped);
            d_obj["query_intent"] = diag.query_intent;
            d_obj["did_you_mean"] = diag.did_you_mean;
            d_obj["facets"] = std::move(facets_obj);
            d_obj["peers_known"] = static_cast<int64_t>(diag.peers_known);
            d_obj["peers_contacted"] = static_cast<int64_t>(diag.peers_contacted);
            d_obj["p2p_bytes_sent"] = static_cast<int64_t>(diag.p2p_bytes_sent);
            d_obj["p2p_bytes_naive"] = static_cast<int64_t>(diag.p2p_bytes_naive);
            d_obj["routed_peers"] = std::move(routed_arr);

            json::Value root = json::Object{};
            root["query"] = q_str;
            root["peer_id"] = peer_id_;
            root["intranet_only"] = p2p_.is_intranet_only();
            root["count"] = static_cast<int64_t>(hit_arr.size());
            root["hits"] = std::move(hit_arr);
            root["diagnostics"] = std::move(d_obj);
            resp.body = json::dumps(root);
            return resp;
        }

        // 2b. Image Search Tab API (Local + P2P Federated)
        if (req.method == "GET" && req.path == "/api/images") {
            auto it = req.query.find("q");
            std::string q = (it != req.query.end()) ? it->second : "";
            auto pit = req.query.find("p2p");
            bool use_p2p = (pit == req.query.end() || (pit->second != "0" && pit->second != "false"));

            auto imgs = p2p_.federated_image_search(index_, q, use_p2p, 24);
            json::Array arr;
            for (const auto& ih : imgs) {
                json::Value o = json::Object{};
                o["image_url"] = ih.image_url;
                o["alt"] = ih.alt;
                o["page_url"] = ih.page_url;
                o["page_title"] = ih.page_title;
                o["host"] = ih.host;
                o["origin_peer"] = ih.origin_peer;
                o["score"] = ih.score;
                arr.push_back(std::move(o));
            }
            json::Value out = json::Object{};
            out["count"] = static_cast<int64_t>(arr.size());
            out["images"] = std::move(arr);
            resp.body = json::dumps(out);
            return resp;
        }

        // 3. HTCache Document Snapshot Viewer
        if (req.method == "GET" && req.path == "/api/doc") {
            DocId id = 0;
            auto it = req.query.find("id");
            if (it != req.query.end()) {
                try { id = static_cast<DocId>(std::stoul(it->second)); } catch (...) {}
            }
            Document d;
            if (!index_.get_document(id, d)) {
                resp.status = 404;
                resp.body = "{\"error\":\"Document not found in local HTCache\"}";
                return resp;
            }
            json::Value o = json::Object{};
            o["id"] = static_cast<int64_t>(d.id);
            o["url"] = d.url;
            o["host"] = d.host;
            o["title"] = d.title;
            o["body"] = d.body;
            o["lang"] = d.lang;
            o["filetype"] = d.filetype;
            o["token_count"] = static_cast<int64_t>(d.token_count);
            o["pagerank"] = d.pagerank;
            o["dga_spam_score"] = d.dga_spam_score;
            o["is_spam"] = d.is_spam;
            o["recrawl_rate"] = d.recrawl_rate;
            o["user_boost"] = static_cast<int64_t>(d.user_boost);
            o["bookmarked"] = d.bookmarked;
            resp.body = json::dumps(o);
            return resp;
        }

        // 4. Community Curation: Promote / Demote / Bookmark
        if (req.method == "POST" && req.path == "/api/curate") {
            auto j = json::parse(req.body);
            DocId id = static_cast<DocId>(j.get("doc_id").as_int(0));
            int32_t delta = static_cast<int32_t>(j.get("boost_delta").as_int(0));
            bool toggle_bm = j.get("toggle_bookmark").as_bool(false);
            bool ok = index_.curate_document(id, delta, toggle_bm);
            if (ok) index_.save_snapshot(snapshot_path());
            resp.body = json::dumps(json::Object{{"ok", ok}});
            return resp;
        }

        // 5. Engine Stats, RAM Footprint, PageRank, Proxy, Spider & DGA 16-Gate Histogram
        if (req.method == "GET" && req.path == "/api/stats") {
            json::Value out = json::Object{};
            out["engine"] = "Mouse Search Engine v0.3 (C++20)";
            out["peer_id"] = peer_id_;
            out["specialization"] = p2p_.specialization();
            out["intranet_only"] = p2p_.is_intranet_only();
            out["rss_mb"] = read_process_rss_mb();
            out["yacy_reference_rss_mb"] = 600.0;
            out["doc_count"] = static_cast<int64_t>(index_.doc_count());
            out["image_count"] = static_cast<int64_t>(index_.image_count());
            out["duplicates_skipped"] = static_cast<int64_t>(index_.duplicates_skipped());
            out["vocab_size"] = static_cast<int64_t>(index_.vocab_size());
            out["bmp_blocks"] = static_cast<int64_t>(index_.block_count());
            out["bmp_block_size"] = static_cast<int64_t>(BmpIndex::BLOCK_SIZE);
            out["index_ram_kb"] = static_cast<double>(index_.index_footprint_bytes()) / 1024.0;
            out["snapshot_path"] = snapshot_path();
            out["frontier_queued"] = static_cast<int64_t>(frontier_.queued_count());

            out["proxy_running"] = proxy_running_.load();
            out["proxy_port"] = static_cast<int64_t>(proxy_port_);
            out["proxy_indexed_count"] = static_cast<int64_t>(proxy_indexed_count_.load());

            {
                std::lock_guard<std::mutex> lk(admin_mu_);
                out["admin_locked"] = !admin_token_.empty();
            }

            const auto& cir = index_.dga().spam_circuit();
            json::Array gates_arr;
            const auto& hist = cir.op_histogram();
            double total_g = std::max<size_t>(1, cir.total_gates());
            for (uint8_t op = 0; op < 16; ++op) {
                json::Value g = json::Object{};
                g["op_id"] = static_cast<int64_t>(op);
                g["name"] = DgaCircuit::op_name(op);
                g["count"] = static_cast<int64_t>(hist[op]);
                g["pct"] = (100.0 * static_cast<double>(hist[op])) / total_g;
                gates_arr.push_back(std::move(g));
            }
            json::Value dga_obj = json::Object{};
            dga_obj["total_gates"] = static_cast<int64_t>(cir.total_gates());
            dga_obj["footprint_bytes"] = static_cast<int64_t>(cir.packed_footprint_bytes());
            dga_obj["discrete_accuracy"] = cir.discrete_accuracy() * 100.0f;
            dga_obj["operators"] = std::move(gates_arr);
            out["dga"] = std::move(dga_obj);

            json::Value pol = json::Object{};
            pol["iterations"] = static_cast<int64_t>(last_schedule_.iterations);
            pol["saturated_hosts"] = static_cast<int64_t>(last_schedule_.saturated_hosts);
            pol["optimal_freshness"] = last_schedule_.optimal_freshness;
            pol["uniform_freshness"] = last_schedule_.uniform_freshness;
            pol["budget_R"] = last_budget_R_;
            pol["host_cap_Rh"] = last_host_cap_Rh_;
            out["polite_crawl"] = std::move(pol);

            json::Array docs_arr;
            for (const auto& d : index_.snapshot_documents()) {
                json::Value dj = json::Object{};
                dj["id"] = static_cast<int64_t>(d.id);
                dj["url"] = d.url;
                dj["host"] = d.host;
                dj["title"] = d.title;
                dj["lang"] = d.lang;
                dj["filetype"] = d.filetype;
                dj["pagerank"] = d.pagerank;
                dj["importance"] = d.importance;
                dj["change_rate"] = d.change_rate;
                dj["recrawl_rate"] = d.recrawl_rate;
                dj["dga_spam_score"] = d.dga_spam_score;
                dj["is_spam"] = d.is_spam;
                dj["bookmarked"] = d.bookmarked;
                docs_arr.push_back(std::move(dj));
            }
            out["documents"] = std::move(docs_arr);

            resp.body = json::dumps(out);
            return resp;
        }

        // 6. Autonomous Background Spider Control & Logs
        if (req.method == "GET" && req.path == "/api/spider/status") {
            json::Array logs;
            {
                std::lock_guard<std::mutex> lk(log_mu_);
                for (const auto& l : spider_logs_) logs.push_back(l);
            }
            json::Value out = json::Object{};
            out["running"] = spider_running_.load();
            out["pages_indexed"] = static_cast<int64_t>(spider_pages_indexed_.load());
            out["robots_blocked"] = static_cast<int64_t>(spider_robots_blocked_.load());
            out["frontier_queued"] = static_cast<int64_t>(frontier_.queued_count());
            out["logs"] = std::move(logs);
            resp.body = json::dumps(out);
            return resp;
        }

        // Enforce optional Admin Token lock on mutating admin routes below
        if (req.method == "POST" && req.path != "/p2p/query" && req.path != "/p2p/images") {
            if (!check_admin_authorized(req)) {
                resp.status = 401;
                resp.body = "{\"ok\":false,\"error\":\"Admin token required (X-Mouse-Token)\"}";
                return resp;
            }
        }

        if (req.method == "POST" && req.path == "/api/spider/start") {
            auto j = json::parse(req.body);
            size_t max_pages = static_cast<size_t>(std::clamp<int64_t>(j.get("max_pages").as_int(100), 1, 100000));
            size_t max_leaf = static_cast<size_t>(std::clamp<int64_t>(j.get("max_per_leaf").as_int(3), 1, 50));
            start_spider(max_pages, max_leaf);
            resp.body = "{\"ok\":true,\"running\":true}";
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/spider/stop") {
            stop_spider();
            resp.body = "{\"ok\":true,\"running\":false}";
            return resp;
        }

        // 6b. Proxy Auto-Indexer & Admin Token Configuration
        if (req.method == "POST" && req.path == "/api/proxy") {
            auto j = json::parse(req.body);
            bool enable = j.get("enable").as_bool(true);
            uint16_t pport = static_cast<uint16_t>(j.get("port").as_int(port_ + 8));
            if (enable) {
                bool ok = start_proxy("127.0.0.1", pport);
                resp.body = json::dumps(json::Object{{"ok", ok}, {"running", proxy_running_.load()}, {"port", static_cast<int64_t>(proxy_port_)}});
            } else {
                stop_proxy();
                resp.body = "{\"ok\":true,\"running\":false}";
            }
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/auth") {
            auto j = json::parse(req.body);
            set_admin_token(j.get("admin_token").as_string(""));
            resp.body = json::dumps(json::Object{{"ok", true}, {"locked", !j.get("admin_token").as_string("").empty()}});
            return resp;
        }

        // 7. P2P Network Management & Gossip Discovery
        if (req.method == "GET" && req.path == "/api/peers") {
            p2p_.sync_manifests();
            json::Array parr;
            for (const auto& p : p2p_.peers_snapshot()) {
                json::Value pj = json::Object{};
                pj["peer_id"] = p.peer_id;
                pj["host"] = p.host;
                pj["port"] = static_cast<int64_t>(p.port);
                pj["specialization"] = p.specialization;
                pj["online"] = p.online;
                pj["doc_count"] = static_cast<int64_t>(p.doc_count);
                pj["vocab_size"] = static_cast<int64_t>(p.vocab_size);
                pj["last_rtt_us"] = static_cast<int64_t>(p.last_rtt_us);
                pj["bloom_popcount"] = static_cast<int64_t>(p.bloom.popcount());
                pj["overlap_with_local"] = index_.peer_summary_bloom().overlap_ratio(p.bloom);
                parr.push_back(std::move(pj));
            }
            json::Value out = json::Object{};
            out["self_id"] = peer_id_;
            out["intranet_only"] = p2p_.is_intranet_only();
            out["cumulative_bytes_sent"] = static_cast<int64_t>(p2p_.cumulative_bytes_sent());
            out["cumulative_bytes_naive"] = static_cast<int64_t>(p2p_.cumulative_bytes_naive());
            out["peers"] = std::move(parr);
            resp.body = json::dumps(out);
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/peers") {
            auto j = json::parse(req.body);
            std::string host = j.get("host").as_string("127.0.0.1");
            uint16_t pport = static_cast<uint16_t>(j.get("port").as_int(0));
            if (pport > 0) {
                p2p_.add_peer(host, pport, j.get("peer_id").as_string(""));
                p2p_.sync_manifests();
            }
            resp.body = "{\"ok\":true}";
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/mode") {
            auto j = json::parse(req.body);
            p2p_.set_intranet_only(j.get("intranet_only").as_bool(false));
            resp.body = json::dumps(json::Object{{"ok", true}, {"intranet_only", p2p_.is_intranet_only()}});
            return resp;
        }

        // 8. TRES Tree-Frontier Inspection & Batch Pop
        if (req.method == "GET" && req.path == "/api/frontier") {
            json::Array larr;
            for (const auto& lf : frontier_.inspect_leaves()) {
                json::Value lj = json::Object{};
                lj["leaf_id"] = static_cast<int64_t>(lf.leaf_id);
                lj["url_count"] = static_cast<int64_t>(lf.url_count);
                lj["mean_reward"] = lf.mean_reward;
                lj["sample_url"] = lf.sample_url;
                lj["sample_host"] = lf.sample_host;
                larr.push_back(std::move(lj));
            }
            json::Value out = json::Object{};
            out["queued_count"] = static_cast<int64_t>(frontier_.queued_count());
            out["leaves"] = std::move(larr);
            resp.body = json::dumps(out);
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/frontier/pop") {
            auto j = json::parse(req.body);
            size_t batch_sz = static_cast<size_t>(std::max<int64_t>(1, j.get("batch_size").as_int(4)));
            size_t max_knob = static_cast<size_t>(std::max<int64_t>(1, j.get("max_per_leaf").as_int(2)));
            auto picked = frontier_.pop_best_batch(batch_sz, max_knob);

            std::unordered_set<std::string> uniq_hosts;
            json::Array arr;
            for (const auto& c : picked) {
                uniq_hosts.insert(c.host);
                json::Value cj = json::Object{};
                cj["url"] = c.url;
                cj["host"] = c.host;
                cj["anchor_text"] = c.anchor_text;
                cj["estimated_reward"] = c.estimated_reward;
                arr.push_back(std::move(cj));
            }
            json::Value out = json::Object{};
            out["picked"] = std::move(arr);
            out["distinct_hosts"] = static_cast<int64_t>(uniq_hosts.size());
            out["remaining_queued"] = static_cast<int64_t>(frontier_.queued_count());
            resp.body = json::dumps(out);
            return resp;
        }

        // 9. PoliteBinaryLambdaCrawl Recrawl Optimizer API
        if (req.method == "POST" && req.path == "/api/schedule") {
            auto j = json::parse(req.body);
            double R = j.get("budget_R").as_double(12.0);
            double Rh = j.get("host_cap_Rh").as_double(2.5);
            auto res = recompute_polite_schedule(R, Rh);
            index_.save_snapshot(snapshot_path());

            json::Value out = json::Object{};
            out["iterations"] = static_cast<int64_t>(res.iterations);
            out["saturated_hosts"] = static_cast<int64_t>(res.saturated_hosts);
            out["optimal_freshness"] = res.optimal_freshness;
            out["uniform_freshness"] = res.uniform_freshness;
            out["total_allocated_rate"] = res.total_allocated_rate;
            resp.body = json::dumps(out);
            return resp;
        }

        // 10. Unified Ingestion Hub: Custom Page / Live Crawl / Local Folder & PDF / RSS / MediaWiki / OAI-PMH / Sitemap
        if (req.method == "POST" && req.path == "/api/index") {
            auto j = json::parse(req.body);
            std::string mode = j.get("mode").as_string("custom");
            json::Value out = json::Object{};

            if (mode == "seed_urls") {
                std::string raw_list = j.get("body").as_string("");
                if (raw_list.empty()) raw_list = j.get("url").as_string("");
                std::istringstream iss(raw_list);
                std::string line;
                size_t q_added = 0;
                while (std::getline(iss, line)) {
                    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
                    size_t s = 0;
                    while (s < line.size() && std::isspace(static_cast<unsigned char>(line[s]))) ++s;
                    std::string u = line.substr(s);
                    if ((u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0) &&
                        frontier_.push_candidate(u, "user seed url", 0.92f, 0)) {
                        ++q_added;
                    }
                }
                out["ok"] = true;
                out["queued_urls"] = static_cast<int64_t>(q_added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "local_dir") {
                std::string dir_path = j.get("path").as_string("");
                size_t max_f = static_cast<size_t>(std::clamp<int64_t>(j.get("max_files").as_int(5000), 1, 50000));
                auto docs = FileIndexer::crawl_local_directory(dir_path, max_f);
                if (docs.empty()) {
                    resp.status = 400;
                    resp.body = "{\"ok\":false,\"error\":\"No supported text/code/PDF/DOCX/Office files found in path\"}";
                    return resp;
                }
                for (const auto& doc : docs) append_corpus_jsonl(doc);
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "ftp") {
                std::string ftp_url = j.get("url").as_string("");
                if (ftp_url.empty()) ftp_url = j.get("path").as_string("");
                size_t max_f = static_cast<size_t>(std::clamp<int64_t>(j.get("max_files").as_int(100), 1, 1000));
                std::string err;
                auto docs = IntranetCrawlers::crawl_ftp(ftp_url, max_f, err);
                if (docs.empty()) {
                    resp.status = 400;
                    resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                    return resp;
                }
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "smb") {
                std::string smb_url = j.get("url").as_string("");
                if (smb_url.empty()) smb_url = j.get("path").as_string("");
                size_t max_f = static_cast<size_t>(std::clamp<int64_t>(j.get("max_files").as_int(100), 1, 1000));
                std::string err;
                auto docs = IntranetCrawlers::crawl_smb(smb_url, max_f, err);
                if (docs.empty()) {
                    resp.status = 400;
                    resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                    return resp;
                }
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "mediawiki") {
                auto docs = FileIndexer::parse_mediawiki_xml(
                    j.get("body").as_string(""),
                    j.get("url").as_string("https://wiki.local/wiki/"));
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "oaipmh") {
                auto docs = FileIndexer::parse_oaipmh_xml(j.get("body").as_string(""));
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "sitemap") {
                std::string xml = j.get("body").as_string("");
                std::string sm_url = j.get("url").as_string("");
                if (xml.empty() && !sm_url.empty()) {
                    std::string err;
                    if (!WebExtractor::fetch_url(sm_url, xml, err)) {
                        resp.status = 400;
                        resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                        return resp;
                    }
                }
                auto urls = WebExtractor::parse_sitemap_xml(xml);
                size_t q_added = 0;
                for (const auto& u : urls) {
                    if (frontier_.push_candidate(u, "sitemap entry", 0.75f, 1)) ++q_added;
                }
                out["ok"] = true;
                out["queued_urls"] = static_cast<int64_t>(q_added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "rss") {
                std::string xml = j.get("rss_xml").as_string("");
                if (xml.empty()) xml = j.get("body").as_string("");
                std::string feed_url = j.get("url").as_string("https://local.mouse/feed.rss");
                if (xml.empty() && !feed_url.empty()) {
                    std::string err;
                    if (!WebExtractor::fetch_url(feed_url, xml, err)) {
                        resp.status = 400;
                        resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                        return resp;
                    }
                }
                auto docs = WebExtractor::parse_rss_or_atom(xml, feed_url);
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "crawl_url") {
                std::string url = j.get("url").as_string("");
                if (!robots_.check_url(url)) {
                    resp.status = 400;
                    resp.body = "{\"ok\":false,\"error\":\"Blocked by host robots.txt policy\"}";
                    return resp;
                }
                std::string html, err;
                if (!WebExtractor::fetch_url(url, html, err)) {
                    resp.status = 400;
                    resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                    return resp;
                }
                WebExtractor::ParsedPage parsed;
                Document d;
                std::string uext = FileIndexer::extension_of(url);
                if (uext == "pdf" || uext == "docx" || uext == "xlsx" || uext == "pptx" || uext == "odt" || uext == "epub") {
                    if (!FileIndexer::parse_file_bytes(html, uext, url, url, TextProcessor::extract_host(url), d)) {
                        resp.status = 400;
                        resp.body = "{\"ok\":false,\"error\":\"Could not extract text from remote PDF/Office file\"}";
                        return resp;
                    }
                } else {
                    parsed = WebExtractor::parse_html(html, url);
                    d.url = url;
                    d.title = parsed.title;
                    d.body = parsed.clean_text;
                    d.images = parsed.images;
                    for (const auto& [lu, _] : parsed.outlinks) d.outlinks.push_back(lu);
                    d.importance = 1.5f;
                    d.change_rate = 0.3f;
                }

                bool dup = false;
                DocId id = index_.upsert_document(d, true, &dup);
                Document saved;
                index_.get_document(id, saved);
                float rel = saved.is_spam ? 0.05f : 0.78f;
                size_t links_added = 0;
                for (const auto& [link_url, anchor] : parsed.outlinks) {
                    if (frontier_.push_candidate(link_url, anchor, rel, 1)) ++links_added;
                }
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());

                out["ok"] = true;
                out["doc_id"] = static_cast<int64_t>(id);
                out["duplicate_skipped"] = dup;
                out["title"] = saved.title;
                out["is_spam"] = saved.is_spam;
                out["dga_spam_score"] = saved.dga_spam_score;
                out["outlinks_queued"] = static_cast<int64_t>(links_added);
                resp.body = json::dumps(out);
                return resp;
            }

            // Default: custom document submission
            Document d;
            d.url = j.get("url").as_string("https://local.mouse/custom-" + std::to_string(index_.doc_count() + 1));
            d.title = j.get("title").as_string("Untitled Document");
            d.body = j.get("body").as_string("");
            d.importance = static_cast<float>(j.get("importance").as_double(1.3));
            d.change_rate = static_cast<float>(j.get("change_rate").as_double(0.3));

            bool dup = false;
            DocId id = index_.upsert_document(d, true, &dup);
            Document saved;
            index_.get_document(id, saved);
            recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
            index_.save_snapshot(snapshot_path());

            out["ok"] = true;
            out["doc_id"] = static_cast<int64_t>(id);
            out["duplicate_skipped"] = dup;
            out["is_spam"] = saved.is_spam;
            out["dga_spam_score"] = saved.dga_spam_score;
            resp.body = json::dumps(out);
            return resp;
        }

        // 11. Inter-Peer Wire Endpoints: MINERVA Manifest, Proof Query & Federated Images
        if (req.method == "GET" && req.path == "/p2p/manifest") {
            resp.body = json::dumps(p2p_.build_local_manifest(index_));
            return resp;
        }

        if (req.method == "POST" && req.path == "/p2p/query") {
            auto j = json::parse(req.body);
            QuerySpec spec = TextProcessor::parse_query(j.get("q").as_string(""));
            spec.top_k = static_cast<size_t>(j.get("top_k").as_int(10));
            spec.alpha = static_cast<float>(j.get("alpha").as_double(1.0));
            spec.beta = static_cast<float>(j.get("beta").as_double(1.0));
            spec.use_semantic = j.get("use_semantic").as_bool(true);
            spec.mrl_dims = static_cast<uint32_t>(j.get("mrl_dims").as_int(128));
            spec.filter_spam = j.get("filter_spam").as_bool(true);
            spec.use_p2p = false;

            BloomSummary seen = BloomSummary::from_hex(
                j.get("seen_bloom_hex").as_string(""),
                static_cast<uint32_t>(j.get("seen_bloom_n").as_int(0)));

            SearchDiagnostics diag;
            auto hits = index_.search(spec, &diag, seen.inserted_count > 0 ? &seen : nullptr);
            json::Array harr;
            for (const auto& h : hits) harr.push_back(serialize_hit(h));

            json::Value out = json::Object{};
            out["peer_id"] = peer_id_;
            out["hits"] = std::move(harr);
            resp.body = json::dumps(out);
            return resp;
        }

        if (req.method == "POST" && req.path == "/p2p/images") {
            auto j = json::parse(req.body);
            auto imgs = index_.search_images(
                j.get("q").as_string(""),
                static_cast<size_t>(j.get("top_k").as_int(16)));
            json::Array arr;
            for (const auto& ih : imgs) {
                json::Value o = json::Object{};
                o["image_url"] = ih.image_url;
                o["alt"] = ih.alt;
                o["page_url"] = ih.page_url;
                o["page_title"] = ih.page_title;
                o["host"] = ih.host;
                o["score"] = ih.score;
                arr.push_back(std::move(o));
            }
            resp.body = json::dumps(json::Object{{"peer_id", peer_id_}, {"images", std::move(arr)}});
            return resp;
        }

        resp.status = 404;
        resp.body = "{\"error\":\"Unknown endpoint\"}";
        return resp;
    }
};

} // namespace mouse
