#pragma once

#include "mouse/bmp_index.hpp"
#include "mouse/crawler.hpp"
#include "mouse/http_server.hpp"
#include "mouse/json.hpp"
#include "mouse/p2p.hpp"
#include "mouse/types.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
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
        frontier_.set_focus_keywords({"search", "p2p", "c++20", "sparse", "pruning", "matryoshka", "quantization", "crawl"});
        std::filesystem::create_directories(data_dir_);
    }

    BmpIndex& index() { return index_; }
    const BmpIndex& index() const { return index_; }
    MinervaP2PRouter& p2p() { return p2p_; }
    TresTreeFrontier& frontier() { return frontier_; }

    std::string snapshot_path() const { return data_dir_ + "/index.mouse"; }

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
        return server_.start_background(bind_ip, port, [this](const HttpRequest& req) {
            return route_http(req);
        });
    }

    void stop_http() { server_.stop(); }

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
        return 8.5;
    }

private:
    std::string peer_id_;
    std::string data_dir_;
    std::string web_root_;
    uint16_t port_ = 8080;

    BmpIndex index_;
    MinervaP2PRouter p2p_;
    TresTreeFrontier frontier_;
    HttpServer server_;

    PoliteCrawlScheduleResult last_schedule_;
    double last_budget_R_ = 12.0;
    double last_host_cap_Rh_ = 2.5;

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
        o["bloom_precision"] = h.bloom_precision;
        o["dga_spam_score"] = h.dga_spam_score;
        o["is_spam"] = h.is_spam;
        o["user_boost"] = static_cast<int64_t>(h.user_boost);
        o["bookmarked"] = h.bookmarked;
        o["recrawl_rate"] = h.recrawl_rate;
        return o;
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

        // 2. Main Search API (Local BMP + QAMA 2-bit MRL + DGA Gate + MINERVA/Proof P2P)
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
            d_obj["query_intent"] = diag.query_intent;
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
            json::Value out = json::Object{};
            out["ok"] = ok;
            resp.body = json::dumps(out);
            return resp;
        }

        // 5. Engine Stats, RAM Footprint, DGA 16-Gate Histogram & PoliteLambda Schedule
        if (req.method == "GET" && req.path == "/api/stats") {
            json::Value out = json::Object{};
            out["engine"] = "Mouse Search Engine (C++20)";
            out["peer_id"] = peer_id_;
            out["specialization"] = p2p_.specialization();
            out["intranet_only"] = p2p_.is_intranet_only();
            out["rss_mb"] = read_process_rss_mb();
            out["yacy_reference_rss_mb"] = 600.0;
            out["doc_count"] = static_cast<int64_t>(index_.doc_count());
            out["vocab_size"] = static_cast<int64_t>(index_.vocab_size());
            out["bmp_blocks"] = static_cast<int64_t>(index_.block_count());
            out["bmp_block_size"] = static_cast<int64_t>(BmpIndex::BLOCK_SIZE);
            out["index_ram_kb"] = static_cast<double>(index_.index_footprint_bytes()) / 1024.0;
            out["snapshot_path"] = snapshot_path();
            out["frontier_queued"] = static_cast<int64_t>(frontier_.queued_count());

            // DGA 16-gate stats (summing strictly to 100.0%)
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

            // PoliteBinaryLambdaCrawl summary
            json::Value pol = json::Object{};
            pol["iterations"] = static_cast<int64_t>(last_schedule_.iterations);
            pol["saturated_hosts"] = static_cast<int64_t>(last_schedule_.saturated_hosts);
            pol["optimal_freshness"] = last_schedule_.optimal_freshness;
            pol["uniform_freshness"] = last_schedule_.uniform_freshness;
            pol["budget_R"] = last_budget_R_;
            pol["host_cap_Rh"] = last_host_cap_Rh_;
            out["polite_crawl"] = std::move(pol);

            // Local documents table (for Index Browser & Scheduler table)
            json::Array docs_arr;
            for (const auto& d : index_.snapshot_documents()) {
                json::Value dj = json::Object{};
                dj["id"] = static_cast<int64_t>(d.id);
                dj["url"] = d.url;
                dj["host"] = d.host;
                dj["title"] = d.title;
                dj["lang"] = d.lang;
                dj["filetype"] = d.filetype;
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

        // 6. P2P Network Management & Mode Switch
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
            uint16_t port = static_cast<uint16_t>(j.get("port").as_int(0));
            if (port > 0) {
                p2p_.add_peer(host, port, j.get("peer_id").as_string(""));
                p2p_.sync_manifests();
            }
            resp.body = "{\"ok\":true}";
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/mode") {
            auto j = json::parse(req.body);
            p2p_.set_intranet_only(j.get("intranet_only").as_bool(false));
            json::Value out = json::Object{};
            out["ok"] = true;
            out["intranet_only"] = p2p_.is_intranet_only();
            resp.body = json::dumps(out);
            return resp;
        }

        // 7. TRES Tree-Frontier Inspection & Batch Pop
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

        // 8. PoliteBinaryLambdaCrawl Recrawl Optimizer API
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

        // 9. Crawler / Custom Page Indexer / RSS-Atom Feed Importer + DGA Live Check
        if (req.method == "POST" && req.path == "/api/index") {
            auto j = json::parse(req.body);
            std::string mode = j.get("mode").as_string("custom");
            json::Value out = json::Object{};

            if (mode == "rss") {
                std::string xml = j.get("rss_xml").as_string("");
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
                index_.upsert_batch(docs);
                recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
                index_.save_snapshot(snapshot_path());
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(docs.size());
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "crawl_url") {
                std::string url = j.get("url").as_string("");
                std::string html, err;
                if (!WebExtractor::fetch_url(url, html, err)) {
                    resp.status = 400;
                    resp.body = json::dumps(json::Object{{"ok", false}, {"error", err}});
                    return resp;
                }
                auto parsed = WebExtractor::parse_html(html, url);
                Document d;
                d.url = url;
                d.title = parsed.title;
                d.body = parsed.clean_text;
                d.importance = 1.5f;
                d.change_rate = 0.3f;
                DocId id = index_.upsert_document(d);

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

            DocId id = index_.upsert_document(d);
            Document saved;
            index_.get_document(id, saved);
            recompute_polite_schedule(last_budget_R_, last_host_cap_Rh_);
            index_.save_snapshot(snapshot_path());

            out["ok"] = true;
            out["doc_id"] = static_cast<int64_t>(id);
            out["is_spam"] = saved.is_spam;
            out["dga_spam_score"] = saved.dga_spam_score;
            resp.body = json::dumps(out);
            return resp;
        }

        // 10. Inter-Peer Wire Endpoints: MINERVA Manifest & Proof Pre-Filtered Query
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
            spec.use_p2p = false; // Single-hop MINERVA query (prevent routing loops)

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

        resp.status = 404;
        resp.body = "{\"error\":\"Unknown endpoint\"}";
        return resp;
    }
};

} // namespace mouse
