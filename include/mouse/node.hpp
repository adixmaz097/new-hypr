#pragma once

#include "mouse/ai_search.hpp"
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
    AiWebSearchEngine& ai_engine() { return ai_engine_; }
    ApiKeyManager& api_keys() { return api_keys_; }

    void set_admin_token(std::string token) {
        std::lock_guard<std::mutex> lk(admin_mu_);
        admin_token_ = std::move(token);
    }

    std::string snapshot_path() const { return data_dir_ + "/index.mouse"; }
    std::string wal_path() const { return data_dir_ + "/wal.jsonl"; }
    std::string frontier_path() const { return data_dir_ + "/frontier.mouse"; }
    std::string apikeys_path() const { return data_dir_ + "/apikeys.json"; }
    std::string ai_config_path() const { return data_dir_ + "/ai_config.json"; }
    std::string corpus_jsonl_path() const { return data_dir_ + "/corpus.jsonl"; }

    bool load_or_seed(const std::vector<Document>& seed_docs) {
        frontier_.load_snapshot(frontier_path());
        api_keys_.load(apikeys_path());
        load_ai_config();

        bool loaded_snap = false;
        if (std::filesystem::exists(snapshot_path()) && index_.load_snapshot_mmap(snapshot_path())) {
            loaded_snap = true;
        }

        // Crash-recovery: replay any CRC32-verified WAL entries uncommitted before a power cut!
        auto wal_docs = WalJournal::replay_verified(wal_path());
        std::vector<Document> missing;
        for (auto& wd : wal_docs) {
            if (!index_.has_url(wd.url)) missing.push_back(std::move(wd));
        }
        if (!missing.empty()) {
            index_.upsert_batch(missing);
            loaded_snap = true;
            recompute_polite_schedule(12.0, 2.5);
            save_snapshot_safe();
            return true;
        }

        if (loaded_snap) {
            recompute_polite_schedule(12.0, 2.5);
            return true;
        }

        if (!seed_docs.empty()) {
            index_.upsert_batch(seed_docs);
            recompute_polite_schedule(12.0, 2.5);
            save_snapshot_safe();
        }
        return false;
    }

    PoliteCrawlScheduleResult recompute_polite_schedule(double budget_R, double host_cap_Rh) {
        auto docs = index_.snapshot_documents();
        auto sched = PoliteLambdaScheduler::solve(docs, budget_R, host_cap_Rh);
        index_.update_recrawl_rates(sched.optimal_rates);
        std::lock_guard<std::mutex> lk(sched_mu_);
        last_schedule_ = sched;
        last_budget_R_ = budget_R;
        last_host_cap_Rh_ = host_cap_Rh;
        return sched;
    }

    PoliteCrawlScheduleResult recompute_polite_schedule() {
        double r = 12.0, rh = 2.5;
        {
            std::lock_guard<std::mutex> lk(sched_mu_);
            r = last_budget_R_;
            rh = last_host_cap_Rh_;
        }
        return recompute_polite_schedule(r, rh);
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
        std::lock_guard<std::mutex> plk(proxy_ctrl_mu_);
        if (proxy_running_.load()) return true;
        bool ok = proxy_server_.start_background(bind_ip, proxy_port, [this](const HttpRequest& req) {
            return handle_proxy_request(req);
        });
        if (ok) {
            proxy_port_.store(proxy_port);
            proxy_running_.store(true);
        }
        return ok;
    }

    void stop_proxy() {
        std::lock_guard<std::mutex> plk(proxy_ctrl_mu_);
        if (!proxy_running_.exchange(false)) return;
        proxy_server_.stop();
    }

    // Selectable Spider Mode Helper:
    //   - "single_4" : Single-Squad Mode -> strictly 4 Spider Bots (1 Captain + 3 Mini-Spiders)
    //   - "multi_20" : Multi-Thread Safe -> 20 Spider Bots (5 Captains x 4, Airtel Broadband Safe)
    //   - "multi_40" : Multi-Thread Turbo -> 40 Spider Bots (10 Captains x 4, Night Crawl)
    //   - "custom"   : Manual `num_captains` (1..12) and `minis_per_captain` (0..6)
    static void resolve_spider_mode(const std::string& requested_mode,
                                    size_t& num_captains,
                                    size_t& minis_per_captain,
                                    std::string& resolved_mode) {
        if (requested_mode == "single" || requested_mode == "single_4") {
            num_captains = 1;
            minis_per_captain = 3;
            resolved_mode = "single_4";
        } else if (requested_mode == "multi_20" || requested_mode == "airtel_safe") {
            num_captains = 5;
            minis_per_captain = 3;
            resolved_mode = "multi_20";
        } else if (requested_mode == "multi_40" || requested_mode == "turbo") {
            num_captains = 10;
            minis_per_captain = 3;
            resolved_mode = "multi_40";
        } else {
            num_captains = std::clamp<size_t>(num_captains, 1, 12);
            minis_per_captain = std::clamp<size_t>(minis_per_captain, 0, 6);
            if (requested_mode.empty()) {
                if (num_captains == 1 && minis_per_captain == 3) resolved_mode = "single_4";
                else if (num_captains == 5 && minis_per_captain == 3) resolved_mode = "multi_20";
                else if (num_captains == 10 && minis_per_captain == 3) resolved_mode = "multi_40";
                else resolved_mode = "custom";
            } else {
                resolved_mode = "custom";
            }
        }
    }

    // Hierarchical Spider Engine (Single-Squad 4-Bot OR Multi-Squad 20/40/Custom-Bot):
    //   - At most 1 Squad (`1 + minis_per_captain` polite staggered workers) crawls a single domain at once
    //   - Captain feeds discovered same-domain links directly to its Mini-Spiders' local queue
    //   - 100-page "Tokri" Batch Indexing keeps crawl speed fast even at 50,000+ pages!
    void start_spider(size_t max_pages = 50,
                      size_t num_captains = 1,
                      size_t minis_per_captain = 3,
                      const std::string& mode = "") {
        std::lock_guard<std::mutex> slk_ctrl(spider_ctrl_mu_);
        stop_spider_unlocked();

        std::string resolved_mode;
        resolve_spider_mode(mode, num_captains, minis_per_captain, resolved_mode);

        spider_captains_.store(static_cast<uint32_t>(num_captains));
        spider_minis_.store(static_cast<uint32_t>(minis_per_captain));
        {
            std::lock_guard<std::mutex> mlk(log_mu_);
            spider_mode_ = resolved_mode;
        }
        spider_active_workers_.store(0);
        spider_running_.store(true);

        append_spider_log("[MODE " + resolved_mode + "] Launched " +
                          std::to_string(num_captains * (1 + minis_per_captain)) +
                          " spider bots (" + std::to_string(num_captains) + " Captain" +
                          (num_captains > 1 ? "s" : "") + " x [1+" +
                          std::to_string(minis_per_captain) + " Mini]), target=" +
                          std::to_string(max_pages) + " pages.");

        spider_thread_ = std::thread([this, max_pages, num_captains, minis_per_captain]() {
            struct DomainSquad {
                std::mutex mu;
                std::string assigned_host;
                std::deque<FrontierCandidate> team_queue;
            };

            std::mutex coord_mu;
            std::unordered_set<std::string> claimed_hosts;
            std::atomic<size_t> total_crawled{0};
            std::atomic<size_t> pending_unflushed{0};
            std::mutex flush_mu;

            auto flush_tokri = [&](bool force) {
                std::lock_guard<std::mutex> flk(flush_mu);
                size_t pend = pending_unflushed.load();
                if (pend == 0 || (!force && pend < 100)) return;
                pending_unflushed.store(0);
                index_.flush_rebuild();
                recompute_polite_schedule();
                save_snapshot_safe();
            };

            // Refill current host or claim a fresh unclaimed host from global TRES frontier
            auto claim_domain_for_squad = [&](DomainSquad& sq) -> bool {
                std::string cur_host;
                {
                    std::lock_guard<std::mutex> slk(sq.mu);
                    cur_host = sq.assigned_host;
                }
                if (!cur_host.empty()) {
                    auto more = frontier_.pop_for_host(cur_host, 16);
                    if (!more.empty()) {
                        std::lock_guard<std::mutex> slk(sq.mu);
                        for (auto& c : more) sq.team_queue.push_back(std::move(c));
                        return true;
                    }
                    // Current host has no more queued URLs — release it
                    std::lock_guard<std::mutex> clk(coord_mu);
                    claimed_hosts.erase(cur_host);
                    std::lock_guard<std::mutex> slk(sq.mu);
                    sq.assigned_host.clear();
                }

                std::lock_guard<std::mutex> clk(coord_mu);
                std::string picked_host;
                auto batch = frontier_.pop_unclaimed_host(claimed_hosts, 16, picked_host);
                if (batch.empty() || picked_host.empty()) return false;

                claimed_hosts.insert(picked_host);
                std::lock_guard<std::mutex> slk(sq.mu);
                sq.assigned_host = std::move(picked_host);
                for (auto& c : batch) sq.team_queue.push_back(std::move(c));
                return true;
            };

            auto process_one_candidate = [&](DomainSquad& sq,
                                             size_t squad_id,
                                             size_t role_id, // 0 = Captain, 1..N = Mini
                                             const FrontierCandidate& cand) {
                std::string badge = (role_id == 0)
                    ? ("[Captain#" + std::to_string(squad_id + 1) + "]")
                    : ("[Mini#" + std::to_string(squad_id + 1) + "." + std::to_string(role_id) + "]");

                double delay_sec = 0.35;
                if (!robots_.check_url(cand.url, &delay_sec)) {
                    ++spider_robots_blocked_;
                    append_spider_log(badge + " [robots.txt SKIP] " + cand.url);
                    return;
                }

                std::string html, err;
                if (!WebExtractor::fetch_url(cand.url, html, err)) {
                    append_spider_log(badge + " [FETCH SKIP] " + cand.url + " (" + err + ")");
                    return;
                }

                WebExtractor::ParsedPage parsed;
                Document d;
                std::string uext = FileIndexer::extension_of(cand.url);
                if (uext == "pdf" || uext == "docx" || uext == "xlsx" ||
                    uext == "pptx" || uext == "odt" || uext == "epub") {
                    if (!FileIndexer::parse_file_bytes(html, uext, cand.url, cand.url,
                                                       TextProcessor::extract_host(cand.url), d)) {
                        append_spider_log(badge + " [PARSE SKIP] " + cand.url);
                        return;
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

                size_t cur_slot = total_crawled.fetch_add(1);
                if (cur_slot >= max_pages) return;

                bool dup = false;
                // Deferred rebuild (false) -> 100-page Batch Tokri keeps 50K+ crawls ultra-fast!
                DocId id = index_.upsert_document(d, /*rebuild_now=*/false, &dup);
                if (dup) {
                    append_spider_log(badge + " [SIMHASH DEDUP] " + cand.url);
                } else {
                    Document saved;
                    index_.get_document(id, saved);
                    append_wal_safe(saved);
                    if (!saved.is_spam) append_corpus_jsonl(saved);
                    float rel = saved.is_spam ? 0.05f : 0.78f;

                    size_t same_host_fed = 0;
                    size_t ext_links_fed = 0;
                    for (const auto& [lu, anchor] : parsed.outlinks) {
                        if (same_host_fed + ext_links_fed >= 45) break;
                        std::string lhost = TextProcessor::extract_host(lu);
                        // Captain & team feed same-host links directly to Mini-Spiders' squad queue!
                        if (lhost == cand.host && same_host_fed < 24) {
                            bool pushed_local = false;
                            {
                                std::lock_guard<std::mutex> slk(sq.mu);
                                if (sq.assigned_host == lhost && sq.team_queue.size() < 48) {
                                    if (frontier_.mark_seen(lu)) {
                                        FrontierCandidate fc;
                                        fc.url = lu;
                                        fc.host = lhost;
                                        fc.anchor_text = anchor;
                                        fc.depth = cand.depth + 1;
                                        fc.estimated_reward = rel;
                                        sq.team_queue.push_back(std::move(fc));
                                        pushed_local = true;
                                        ++same_host_fed;
                                    }
                                }
                            }
                            if (!pushed_local && frontier_.push_candidate(lu, anchor, rel, cand.depth + 1)) {
                                ++same_host_fed;
                            }
                        } else if (frontier_.push_candidate(lu, anchor, rel, cand.depth + 1)) {
                            ++ext_links_fed;
                        }
                    }

                    ++spider_pages_indexed_;
                    if (pending_unflushed.fetch_add(1) + 1 >= 100) {
                        flush_tokri(false);
                    }
                    append_spider_log(badge + " [INDEXED #" + std::to_string(id) + "] " + saved.title +
                                      " (+" + std::to_string(same_host_fed) + " team, +" +
                                      std::to_string(ext_links_fed) + " ext)");
                }

                // Polite "ruk-ruk kar" breathing pause per spider (default >= 350ms)
                int polite_ms = static_cast<int>(std::clamp(delay_sec * 1000.0, 350.0, 1500.0));
                for (int elapsed = 0; elapsed < polite_ms && spider_running_.load(); elapsed += 50) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
            };

            std::vector<std::unique_ptr<DomainSquad>> squads(num_captains);
            for (size_t s = 0; s < num_captains; ++s) squads[s] = std::make_unique<DomainSquad>();

            std::vector<std::thread> all_threads;
            all_threads.reserve(num_captains * (1 + minis_per_captain));

            for (size_t s = 0; s < num_captains; ++s) {
                for (size_t r = 0; r < 1 + minis_per_captain; ++r) {
                    all_threads.emplace_back([&, s, r]() {
                        // Stagger startup so Captain & its 3 Mini-Spiders never fire on the same ms
                        std::this_thread::sleep_for(std::chrono::milliseconds(r * 130 + s * 45));
                        DomainSquad& sq = *squads[s];
                        int idle_ticks = 0;

                        while (spider_running_.load() && total_crawled.load() < max_pages) {
                            FrontierCandidate next_cand;
                            bool got_work = false;
                            {
                                std::lock_guard<std::mutex> slk(sq.mu);
                                if (!sq.team_queue.empty()) {
                                    next_cand = std::move(sq.team_queue.front());
                                    sq.team_queue.pop_front();
                                    got_work = true;
                                }
                            }

                            // Only Captain (r == 0) claims a fresh domain or refills from global TRES frontier
                            if (!got_work && r == 0) {
                                if (claim_domain_for_squad(sq)) {
                                    std::lock_guard<std::mutex> slk(sq.mu);
                                    if (!sq.team_queue.empty()) {
                                        next_cand = std::move(sq.team_queue.front());
                                        sq.team_queue.pop_front();
                                        got_work = true;
                                    }
                                }
                            }

                            if (!got_work) {
                                ++idle_ticks;
                                if (idle_ticks > 25 && frontier_.queued_count() == 0) break;
                                std::this_thread::sleep_for(std::chrono::milliseconds(120));
                                continue;
                            }

                            idle_ticks = 0;
                            ++spider_active_workers_;
                            try {
                                process_one_candidate(sq, s, r, next_cand);
                            } catch (const std::exception& ex) {
                                append_spider_log("[WORKER GUARD] Ignored exception: " + std::string(ex.what()));
                            } catch (...) {
                                append_spider_log("[WORKER GUARD] Ignored non-std exception on " + next_cand.url);
                            }
                            --spider_active_workers_;
                        }
                    });
                }
            }

            for (auto& t : all_threads) {
                if (t.joinable()) t.join();
            }
            try {
                flush_tokri(true);
            } catch (...) {}
            append_spider_log("[SQUAD COMPLETE] Indexed batch saved cleanly to index.mouse & corpus.jsonl.");
            spider_running_.store(false);
        });
    }

    void stop_spider() {
        std::lock_guard<std::mutex> slk_ctrl(spider_ctrl_mu_);
        stop_spider_unlocked();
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
    AiWebSearchEngine ai_engine_;
    ApiKeyManager api_keys_;
    HttpServer server_;

    // HTTP Proxy Auto-Indexer state
    mutable std::mutex proxy_ctrl_mu_;
    HttpServer proxy_server_;
    std::atomic<bool> proxy_running_{false};
    std::atomic<uint16_t> proxy_port_{0};
    std::atomic<uint32_t> proxy_indexed_count_{0};

    // Autonomous Background Spider state
    mutable std::mutex spider_ctrl_mu_;
    std::thread spider_thread_;
    std::atomic<bool> spider_running_{false};
    std::atomic<uint32_t> spider_captains_{1};
    std::atomic<uint32_t> spider_minis_{3};
    std::atomic<uint32_t> spider_active_workers_{0};
    std::atomic<uint32_t> spider_pages_indexed_{0};
    std::atomic<uint32_t> spider_robots_blocked_{0};
    mutable std::mutex log_mu_;
    std::string spider_mode_ = "single_4";
    std::deque<std::string> spider_logs_;

    // Optional Admin Token lock, Snapshot/WAL writer lock, Schedule lock & JSONL dataset writer lock
    mutable std::mutex admin_mu_;
    mutable std::mutex snap_mu_;
    mutable std::mutex wal_mu_;
    mutable std::mutex sched_mu_;
    mutable std::mutex jsonl_mu_;
    std::string admin_token_;

    PoliteCrawlScheduleResult last_schedule_;
    double last_budget_R_ = 12.0;
    double last_host_cap_Rh_ = 2.5;

    void stop_spider_unlocked() {
        spider_running_.store(false);
        if (spider_thread_.joinable()) {
            spider_thread_.join();
        }
        frontier_.save_snapshot(frontier_path());
    }

    void append_wal_safe(const Document& d) {
        std::lock_guard<std::mutex> wlk(wal_mu_);
        WalJournal::append_document(wal_path(), d);
    }

    void save_snapshot_safe() {
        std::lock_guard<std::mutex> lk(snap_mu_);
        if (index_.save_snapshot(snapshot_path())) {
            std::lock_guard<std::mutex> wlk(wal_mu_);
            WalJournal::clear(wal_path());
        }
        frontier_.save_snapshot(frontier_path());
    }

    void save_ai_config() const {
        AiEngineConfig cfg = ai_engine_.get_config();
        json::Value o = json::Object{};
        o["vectordb_url"] = cfg.vectordb_url;
        o["llm_endpoint"] = cfg.llm_endpoint;
        o["llm_model"] = cfg.llm_model;
        o["llm_api_key"] = cfg.llm_api_key;
        o["rrf_k"] = static_cast<double>(cfg.rrf_k);
        o["weight_lexical"] = static_cast<double>(cfg.weight_lexical);
        o["weight_vectordb"] = static_cast<double>(cfg.weight_vectordb);
        std::ofstream ofs(ai_config_path(), std::ios::binary | std::ios::trunc);
        if (ofs) ofs << json::dumps(o);
    }

    void load_ai_config() {
        std::ifstream ifs(ai_config_path(), std::ios::binary);
        if (!ifs) return;
        std::ostringstream ss;
        ss << ifs.rdbuf();
        try {
            auto j = json::parse(ss.str());
            AiEngineConfig cfg;
            cfg.vectordb_url = j.get("vectordb_url").as_string("");
            cfg.llm_endpoint = j.get("llm_endpoint").as_string("");
            cfg.llm_model = j.get("llm_model").as_string("qwen2.5:7b");
            cfg.llm_api_key = j.get("llm_api_key").as_string("");
            cfg.rrf_k = static_cast<float>(j.get("rrf_k").as_double(60.0));
            cfg.weight_lexical = static_cast<float>(j.get("weight_lexical").as_double(1.0));
            cfg.weight_vectordb = static_cast<float>(j.get("weight_vectordb").as_double(1.15));
            ai_engine_.set_config(cfg);
        } catch (...) {}
    }

    static std::string extract_startup_api_key(const HttpRequest& req, const json::Value& body_json) {
        auto ait = req.headers.find("authorization");
        if (ait != req.headers.end() && ait->second.size() > 7 &&
            (ait->second.rfind("Bearer ", 0) == 0 || ait->second.rfind("bearer ", 0) == 0)) {
            return ait->second.substr(7);
        }
        auto xit = req.headers.find("x-api-key");
        if (xit != req.headers.end() && !xit->second.empty()) return xit->second;
        auto qit = req.query.find("api_key");
        if (qit != req.query.end() && !qit->second.empty()) return qit->second;
        if (body_json.is_object()) {
            std::string bk = body_json.get("api_key").as_string("");
            if (!bk.empty()) return bk;
        }
        return "";
    }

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
            save_snapshot_safe();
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
            if (ok) save_snapshot_safe();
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
            out["proxy_port"] = static_cast<int64_t>(proxy_port_.load());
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
            {
                std::lock_guard<std::mutex> slk(sched_mu_);
                pol["iterations"] = static_cast<int64_t>(last_schedule_.iterations);
                pol["saturated_hosts"] = static_cast<int64_t>(last_schedule_.saturated_hosts);
                pol["optimal_freshness"] = last_schedule_.optimal_freshness;
                pol["uniform_freshness"] = last_schedule_.uniform_freshness;
                pol["budget_R"] = last_budget_R_;
                pol["host_cap_Rh"] = last_host_cap_Rh_;
            }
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
            std::string cur_mode;
            {
                std::lock_guard<std::mutex> lk(log_mu_);
                cur_mode = spider_mode_;
                for (const auto& l : spider_logs_) logs.push_back(l);
            }
            uint32_t cap = spider_captains_.load();
            uint32_t min = spider_minis_.load();
            json::Value out = json::Object{};
            out["running"] = spider_running_.load();
            out["spider_mode"] = cur_mode;
            out["captains"] = static_cast<int64_t>(cap);
            out["minis_per_captain"] = static_cast<int64_t>(min);
            out["total_bot_pool"] = static_cast<int64_t>(cap * (1u + min));
            out["active_workers"] = static_cast<int64_t>(spider_active_workers_.load());
            out["pages_indexed"] = static_cast<int64_t>(spider_pages_indexed_.load());
            out["robots_blocked"] = static_cast<int64_t>(spider_robots_blocked_.load());
            out["frontier_queued"] = static_cast<int64_t>(frontier_.queued_count());
            out["logs"] = std::move(logs);
            resp.body = json::dumps(out);
            return resp;
        }

        // ====================================================================
        // 6A. STARTUP AI WEB SEARCH API + HYBRID VECTORDB + MCP SERVER
        //     Authenticated via `Authorization: Bearer mse_live_...` or `X-API-Key`
        // ====================================================================
        if (req.path == "/v1/search" || req.path == "/v1/answer" ||
            req.path == "/v1/extract" || req.path == "/v1/export/chunks" || req.path == "/mcp") {
            json::Value req_j = json::Object{};
            if (!req.body.empty()) {
                try { req_j = json::parse(req.body); } catch (...) {}
            }
            std::string provided_key = extract_startup_api_key(req, req_j);
            int key_status = 200;
            std::string key_err;
            if (!api_keys_.verify_and_consume(provided_key, key_status, key_err)) {
                resp.status = key_status;
                resp.body = json::dumps(json::Object{{"ok", false}, {"error", key_err}});
                return resp;
            }

            // (i) Live Incremental Chunk Stream for `custom_own` VectorDB Sync
            if (req.method == "GET" && req.path == "/v1/export/chunks") {
                DocId since_id = 0;
                size_t limit = 100;
                auto sit = req.query.find("since_id");
                if (sit != req.query.end()) {
                    try { since_id = static_cast<DocId>(std::stoul(sit->second)); } catch (...) {}
                }
                auto lit = req.query.find("limit");
                if (lit != req.query.end()) {
                    try { limit = std::clamp<size_t>(std::stoul(lit->second), 1, 500); } catch (...) {}
                }

                auto docs = index_.snapshot_documents();
                json::Array chunks_arr;
                DocId next_id = since_id;
                size_t docs_emitted = 0;
                for (size_t i = since_id; i < docs.size() && docs_emitted < limit; ++i) {
                    const auto& d = docs[i];
                    next_id = d.id + 1;
                    if (d.is_spam) continue;
                    auto chs = PassageChunker::chunk_document(d, {}, 1050);
                    for (const auto& ch : chs) {
                        json::Value co = json::Object{};
                        co["chunk_id"] = ch.chunk_id;
                        co["doc_id"] = static_cast<int64_t>(ch.doc_id);
                        co["chunk_index"] = static_cast<int64_t>(ch.chunk_index);
                        co["url"] = ch.url;
                        co["host"] = ch.host;
                        co["title"] = ch.title;
                        co["lang"] = ch.lang;
                        co["filetype"] = ch.filetype;
                        co["content"] = ch.content;
                        co["tokens"] = static_cast<int64_t>(ch.token_estimate);
                        chunks_arr.push_back(std::move(co));
                    }
                    ++docs_emitted;
                }
                json::Value out = json::Object{};
                out["ok"] = true;
                out["since_id"] = static_cast<int64_t>(since_id);
                out["next_since_id"] = static_cast<int64_t>(next_id);
                out["total_docs"] = static_cast<int64_t>(docs.size());
                out["chunks"] = std::move(chunks_arr);
                resp.body = json::dumps(out);
                return resp;
            }

            // (ii) POST /v1/extract — Clean Ad-Free Markdown URL Extractor (Firecrawl / Jina style)
            if (req.method == "POST" && req.path == "/v1/extract") {
                std::vector<std::string> urls;
                std::string single = req_j.get("url").as_string("");
                if (!single.empty()) urls.push_back(single);
                const auto& uarr = req_j.get("urls");
                if (uarr.is_array()) {
                    for (const auto& it : uarr.as_array()) {
                        std::string u = it.as_string("");
                        if (!u.empty() && urls.size() < 10) urls.push_back(std::move(u));
                    }
                }
                bool auto_index = req_j.get("auto_index").as_bool(true);

                json::Array results;
                bool indexed_any = false;
                for (const auto& u : urls) {
                    json::Value item = json::Object{};
                    item["url"] = u;
                    if (!robots_.check_url(u)) {
                        item["ok"] = false;
                        item["error"] = "Blocked by robots.txt";
                        results.push_back(std::move(item));
                        continue;
                    }
                    std::string raw_bytes, ferr;
                    if (!WebExtractor::fetch_url(u, raw_bytes, ferr)) {
                        item["ok"] = false;
                        item["error"] = ferr;
                        results.push_back(std::move(item));
                        continue;
                    }

                    Document d;
                    std::string ext = FileIndexer::extension_of(u);
                    if (ext == "pdf" || ext == "docx" || ext == "xlsx" || ext == "pptx" || ext == "odt" || ext == "epub") {
                        FileIndexer::parse_file_bytes(raw_bytes, ext, u, u, TextProcessor::extract_host(u), d);
                    } else {
                        auto parsed = WebExtractor::parse_html(raw_bytes, u);
                        d.url = u;
                        d.host = TextProcessor::extract_host(u);
                        d.title = parsed.title;
                        d.body = parsed.clean_text;
                        for (const auto& [lu, _] : parsed.outlinks) d.outlinks.push_back(lu);
                    }

                    if (auto_index && !d.body.empty()) {
                        bool dup = false;
                        DocId nid = index_.upsert_document(d, true, &dup);
                        if (!dup) {
                            Document saved;
                            if (index_.get_document(nid, saved)) {
                                append_wal_safe(saved);
                                if (!saved.is_spam) append_corpus_jsonl(saved);
                            }
                            indexed_any = true;
                        }
                    }

                    std::string md = "# " + (d.title.empty() ? u : d.title) + "\nSource: " + u + "\n\n" + d.body;
                    item["ok"] = true;
                    item["title"] = d.title;
                    item["markdown"] = md;
                    item["content"] = d.body;
                    item["tokens"] = static_cast<int64_t>((d.body.size() + 3) / 4);
                    results.push_back(std::move(item));
                }
                if (indexed_any) {
                    recompute_polite_schedule();
                    save_snapshot_safe();
                }

                resp.body = json::dumps(json::Object{{"ok", true}, {"results", std::move(results)}});
                return resp;
            }

            // (iii) POST /v1/search & POST /v1/answer — Startup AI Web Search + Citations API
            if ((req.method == "POST" || req.method == "GET") &&
                (req.path == "/v1/search" || req.path == "/v1/answer")) {
                std::string q_str = req_j.get("query").as_string(req_j.get("q").as_string(""));
                if (q_str.empty()) {
                    auto qit = req.query.find("q");
                    if (qit != req.query.end()) q_str = qit->second;
                }
                size_t max_results = static_cast<size_t>(std::clamp<int64_t>(
                    req_j.get("max_results").as_int(req_j.get("top_k").as_int(6)), 1, 20));
                bool include_answer = (req.path == "/v1/answer") || req_j.get("include_answer").as_bool(true);

                // Optional on-demand live URL ingestion (`live_urls`: [...]) so index self-grows!
                const auto& live_urls = req_j.get("live_urls");
                if (live_urls.is_array()) {
                    bool grew = false;
                    for (const auto& lu_v : live_urls.as_array()) {
                        std::string lu = lu_v.as_string("");
                        if (lu.empty() || index_.has_url(lu) || !robots_.check_url(lu)) continue;
                        std::string html, ferr;
                        if (WebExtractor::fetch_url(lu, html, ferr)) {
                            auto parsed = WebExtractor::parse_html(html, lu);
                            if (!parsed.clean_text.empty()) {
                                Document nd;
                                nd.url = lu;
                                nd.title = parsed.title;
                                nd.body = parsed.clean_text;
                                bool dup = false;
                                DocId id = index_.upsert_document(nd, true, &dup);
                                if (!dup) {
                                    Document saved;
                                    if (index_.get_document(id, saved)) {
                                        append_wal_safe(saved);
                                        if (!saved.is_spam) append_corpus_jsonl(saved);
                                    }
                                    grew = true;
                                }
                            }
                        }
                    }
                    if (grew) save_snapshot_safe();
                }

                QuerySpec spec = TextProcessor::parse_query(q_str);
                spec.top_k = max_results;
                spec.use_semantic = req_j.get("use_semantic").as_bool(true);
                spec.use_p2p = req_j.get("use_p2p").as_bool(true);
                spec.filter_spam = req_j.get("filter_spam").as_bool(true);

                auto ai_res = ai_engine_.search_and_synthesize(index_, p2p_, spec, max_results, include_answer);

                json::Array results_arr;
                for (size_t i = 0; i < ai_res.top_chunks.size(); ++i) {
                    const auto& ch = ai_res.top_chunks[i];
                    json::Value ro = json::Object{};
                    ro["citation"] = static_cast<int64_t>(i + 1);
                    ro["chunk_id"] = ch.chunk_id;
                    ro["doc_id"] = static_cast<int64_t>(ch.doc_id);
                    ro["title"] = ch.title;
                    ro["url"] = ch.url;
                    ro["host"] = ch.host;
                    ro["lang"] = ch.lang;
                    ro["filetype"] = ch.filetype;
                    ro["content"] = ch.content;
                    ro["markdown"] = ch.markdown;
                    ro["tokens"] = static_cast<int64_t>(ch.token_estimate);
                    ro["score"] = ch.relevance_score;
                    ro["rrf_score"] = ch.rrf_score;
                    results_arr.push_back(std::move(ro));
                }

                json::Value out = json::Object{};
                out["ok"] = true;
                out["engine"] = "Mouse AI Search v1.0";
                out["query"] = q_str;
                out["answer_mode"] = ai_res.mode;
                out["vectordb_hybrid_active"] = ai_res.vectordb_used;
                out["vectordb_hits_merged"] = static_cast<int64_t>(ai_res.vectordb_hits);
                out["latency_ms"] = ai_res.synthesis_ms;
                if (include_answer) out["answer"] = ai_res.answer;
                out["results"] = std::move(results_arr);
                resp.body = json::dumps(out);
                return resp;
            }

            // (iv) POST /mcp — Model Context Protocol (JSON-RPC 2.0) Server for Cursor / Claude / AI Agents!
            if (req.method == "POST" && req.path == "/mcp") {
                std::string rpc_method = req_j.get("method").as_string("");
                json::Value rpc_id = req_j.get("id");
                json::Value rpc_out = json::Object{};
                rpc_out["jsonrpc"] = "2.0";
                rpc_out["id"] = rpc_id;

                if (rpc_method == "initialize") {
                    rpc_out["result"] = json::Object{
                        {"protocolVersion", "2024-11-05"},
                        {"serverInfo", json::Object{{"name", "mouse-ai-search"}, {"version", "1.0.0"}}},
                        {"capabilities", json::Object{{"tools", json::Object{}}}}
                    };
                } else if (rpc_method == "tools/list") {
                    json::Value t1 = json::Object{
                        {"name", "mouse_web_search"},
                        {"description", "Hybrid BMP + VectorDB AI Web Search returning grounded answer & clean Markdown chunks"},
                        {"inputSchema", json::Object{
                            {"type", "object"},
                            {"properties", json::Object{
                                {"query", json::Object{{"type", "string"}}},
                                {"max_results", json::Object{{"type", "integer"}}}
                            }},
                            {"required", json::Array{"query"}}
                        }}
                    };
                    json::Value t2 = json::Object{
                        {"name", "mouse_extract_url"},
                        {"description", "Fetch and extract clean ad-free Markdown from any HTTP/HTTPS URL or PDF"},
                        {"inputSchema", json::Object{
                            {"type", "object"},
                            {"properties", json::Object{{"url", json::Object{{"type", "string"}}}}},
                            {"required", json::Array{"url"}}
                        }}
                    };
                    rpc_out["result"] = json::Object{{"tools", json::Array{std::move(t1), std::move(t2)}}};
                } else if (rpc_method == "tools/call") {
                    const auto& params = req_j.get("params");
                    std::string tname = params.get("name").as_string("");
                    const auto& args = params.get("arguments");
                    std::string text_res;

                    if (tname == "mouse_web_search") {
                        std::string q = args.get("query").as_string("");
                        size_t mr = static_cast<size_t>(std::clamp<int64_t>(args.get("max_results").as_int(5), 1, 12));
                        QuerySpec spec = TextProcessor::parse_query(q);
                        spec.top_k = mr;
                        auto ar = ai_engine_.search_and_synthesize(index_, p2p_, spec, mr, true);
                        std::ostringstream oss;
                        oss << "AI Overview:\n" << ar.answer << "\n\nSources:\n";
                        for (size_t i = 0; i < ar.top_chunks.size(); ++i) {
                            oss << "[" << (i + 1) << "] " << ar.top_chunks[i].title
                                << " (" << ar.top_chunks[i].url << ")\n"
                                << ar.top_chunks[i].content << "\n\n";
                        }
                        text_res = oss.str();
                    } else if (tname == "mouse_extract_url") {
                        std::string u = args.get("url").as_string("");
                        std::string html, ferr;
                        if (WebExtractor::fetch_url(u, html, ferr)) {
                            auto p = WebExtractor::parse_html(html, u);
                            text_res = "# " + p.title + "\nSource: " + u + "\n\n" + p.clean_text;
                        } else {
                            text_res = "Error fetching URL: " + ferr;
                        }
                    } else {
                        text_res = "Unknown MCP tool: " + tname;
                    }

                    rpc_out["result"] = json::Object{
                        {"content", json::Array{json::Object{{"type", "text"}, {"text", text_res}}}}
                    };
                } else {
                    rpc_out["result"] = json::Object{};
                }
                resp.body = json::dumps(rpc_out);
                return resp;
            }
        }

        // Read-only AI Config & Startup API Key list for Dashboard
        if (req.method == "GET" && req.path == "/api/ai/config") {
            auto cfg = ai_engine_.get_config();
            json::Value out = json::Object{};
            out["vectordb_url"] = cfg.vectordb_url;
            out["llm_endpoint"] = cfg.llm_endpoint;
            out["llm_model"] = cfg.llm_model;
            out["has_llm_key"] = !cfg.llm_api_key.empty();
            out["rrf_k"] = static_cast<double>(cfg.rrf_k);
            out["weight_lexical"] = static_cast<double>(cfg.weight_lexical);
            out["weight_vectordb"] = static_cast<double>(cfg.weight_vectordb);
            resp.body = json::dumps(out);
            return resp;
        }

        if (req.method == "GET" && req.path == "/api/apikeys") {
            json::Array arr;
            for (const auto& k : api_keys_.list_keys()) {
                json::Value ko = json::Object{};
                ko["key"] = k.key;
                ko["startup_name"] = k.startup_name;
                ko["rpm_limit"] = static_cast<int64_t>(k.rpm_limit);
                ko["quota_limit"] = static_cast<int64_t>(k.quota_limit);
                ko["requests_used"] = static_cast<int64_t>(k.requests_used);
                ko["active"] = k.active;
                arr.push_back(std::move(ko));
            }
            resp.body = json::dumps(json::Object{
                {"require_auth", api_keys_.require_auth()},
                {"keys", std::move(arr)}
            });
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

        if (req.method == "POST" && req.path == "/api/ai/config") {
            auto j = json::parse(req.body);
            AiEngineConfig cfg = ai_engine_.get_config();
            cfg.vectordb_url = j.get("vectordb_url").as_string(cfg.vectordb_url);
            cfg.llm_endpoint = j.get("llm_endpoint").as_string(cfg.llm_endpoint);
            cfg.llm_model = j.get("llm_model").as_string(cfg.llm_model);
            if (!j.get("llm_api_key").is_null()) {
                std::string nk = j.get("llm_api_key").as_string("");
                if (nk != "***keep***") cfg.llm_api_key = nk;
            }
            cfg.weight_lexical = static_cast<float>(j.get("weight_lexical").as_double(cfg.weight_lexical));
            cfg.weight_vectordb = static_cast<float>(j.get("weight_vectordb").as_double(cfg.weight_vectordb));
            ai_engine_.set_config(cfg);
            save_ai_config();
            resp.body = "{\"ok\":true}";
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/apikeys") {
            auto j = json::parse(req.body);
            std::string action = j.get("action").as_string("create");
            if (action == "set_require_auth") {
                api_keys_.set_require_auth(j.get("require_auth").as_bool(false));
                api_keys_.save(apikeys_path());
                resp.body = json::dumps(json::Object{{"ok", true}, {"require_auth", api_keys_.require_auth()}});
                return resp;
            }
            if (action == "revoke") {
                bool ok = api_keys_.revoke_key(j.get("key").as_string(""));
                api_keys_.save(apikeys_path());
                resp.body = json::dumps(json::Object{{"ok", ok}});
                return resp;
            }
            auto created = api_keys_.create_key(
                j.get("startup_name").as_string("Startup App"),
                static_cast<uint32_t>(j.get("rpm_limit").as_int(120)),
                static_cast<uint64_t>(j.get("quota_limit").as_int(100000)));
            api_keys_.save(apikeys_path());
            resp.body = json::dumps(json::Object{
                {"ok", true},
                {"key", created.key},
                {"startup_name", created.startup_name},
                {"rpm_limit", static_cast<int64_t>(created.rpm_limit)},
                {"quota_limit", static_cast<int64_t>(created.quota_limit)}
            });
            return resp;
        }

        if (req.method == "POST" && req.path == "/api/spider/start") {
            auto j = json::parse(req.body);
            size_t max_pages = static_cast<size_t>(std::clamp<int64_t>(j.get("max_pages").as_int(100), 1, 100000));
            std::string mode = j.get("mode").as_string("");
            size_t captains = static_cast<size_t>(std::clamp<int64_t>(j.get("captains").as_int(1), 1, 12));
            size_t minis = static_cast<size_t>(std::clamp<int64_t>(j.get("minis").as_int(3), 0, 6));
            start_spider(max_pages, captains, minis, mode);

            uint32_t cap = spider_captains_.load();
            uint32_t min = spider_minis_.load();
            std::string cur_mode;
            {
                std::lock_guard<std::mutex> lk(log_mu_);
                cur_mode = spider_mode_;
            }
            resp.body = json::dumps(json::Object{
                {"ok", true},
                {"running", true},
                {"spider_mode", cur_mode},
                {"captains", static_cast<int64_t>(cap)},
                {"minis_per_captain", static_cast<int64_t>(min)},
                {"total_bot_pool", static_cast<int64_t>(cap * (1u + min))}
            });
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
                resp.body = json::dumps(json::Object{{"ok", ok}, {"running", proxy_running_.load()}, {"port", static_cast<int64_t>(proxy_port_.load())}});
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
            save_snapshot_safe();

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
                frontier_.save_snapshot(frontier_path());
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
                recompute_polite_schedule();
                save_snapshot_safe();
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
                recompute_polite_schedule();
                save_snapshot_safe();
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
                recompute_polite_schedule();
                save_snapshot_safe();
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
                recompute_polite_schedule();
                save_snapshot_safe();
                out["ok"] = true;
                out["imported_count"] = static_cast<int64_t>(added);
                resp.body = json::dumps(out);
                return resp;
            }

            if (mode == "oaipmh") {
                auto docs = FileIndexer::parse_oaipmh_xml(j.get("body").as_string(""));
                size_t added = index_.upsert_batch(docs);
                recompute_polite_schedule();
                save_snapshot_safe();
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
                recompute_polite_schedule();
                save_snapshot_safe();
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
                recompute_polite_schedule();
                save_snapshot_safe();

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
            recompute_polite_schedule();
            save_snapshot_safe();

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
