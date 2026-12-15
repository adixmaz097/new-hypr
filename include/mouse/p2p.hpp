#pragma once

#include "mouse/bloom.hpp"
#include "mouse/bmp_index.hpp"
#include "mouse/json.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace mouse {

// Papers #1 & #2: MINERVA (VLDB 2005) Overlap-Aware P2P Query Router +
// Proof (IEEE WI'06) Bloom-Summary Pre-Filtered Federation.
struct RemotePeerState {
    std::string peer_id;
    std::string host = "127.0.0.1";
    uint16_t port = 0;
    std::string specialization;
    bool online = false;
    uint32_t doc_count = 0;
    uint32_t vocab_size = 0;
    uint64_t last_rtt_us = 0;
    BloomSummary bloom;
    // MINERVA global directory Posts: term -> (df, max_impact)
    std::unordered_map<std::string, std::pair<uint32_t, uint16_t>> term_posts;
};

class MinervaP2PRouter {
public:
    MinervaP2PRouter(std::string self_id, std::string specialization = "General Web")
        : self_id_(std::move(self_id)), specialization_(std::move(specialization)) {}

    void set_intranet_only(bool intranet_only) {
        std::lock_guard<std::mutex> lk(mu_);
        intranet_only_ = intranet_only;
    }

    bool is_intranet_only() const {
        std::lock_guard<std::mutex> lk(mu_);
        return intranet_only_;
    }

    void add_peer(const std::string& host, uint16_t port, const std::string& hint_id = "") {
        std::lock_guard<std::mutex> lk(mu_);
        for (const auto& p : peers_) {
            if (p.host == host && p.port == port) return;
        }
        RemotePeerState st;
        st.peer_id = hint_id.empty() ? (host + ":" + std::to_string(port)) : hint_id;
        st.host = host;
        st.port = port;
        peers_.push_back(std::move(st));
    }

    // Refresh MINERVA compact directory Posts + Proof 512-bit Bloom summaries from peers
    size_t sync_manifests() {
        std::vector<RemotePeerState> copy;
        {
            std::lock_guard<std::mutex> lk(mu_);
            copy = peers_;
        }

        size_t alive = 0;
        for (auto& p : copy) {
            auto t0 = std::chrono::steady_clock::now();
            std::string resp;
            if (http_request(p.host, p.port, "GET", "/p2p/manifest", "", resp)) {
                try {
                    auto j = json::parse(resp);
                    p.online = true;
                    p.peer_id = j.get("peer_id").as_string(p.peer_id);
                    p.specialization = j.get("specialization").as_string("P2P Node");
                    p.doc_count = static_cast<uint32_t>(j.get("doc_count").as_int(0));
                    p.vocab_size = static_cast<uint32_t>(j.get("vocab_size").as_int(0));
                    p.bloom = BloomSummary::from_hex(
                        j.get("bloom_hex").as_string(""),
                        static_cast<uint32_t>(j.get("bloom_count").as_int(0)));

                    p.term_posts.clear();
                    for (const auto& [term, arr_val] : j.get("posts").as_object()) {
                        const auto& arr = arr_val.as_array();
                        if (arr.size() >= 2) {
                            p.term_posts[term] = {
                                static_cast<uint32_t>(arr[0].as_int(0)),
                                static_cast<uint16_t>(arr[1].as_int(0))
                            };
                        }
                    }
                    auto t1 = std::chrono::steady_clock::now();
                    p.last_rtt_us = static_cast<uint64_t>(
                        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
                    ++alive;
                } catch (...) {
                    p.online = false;
                }
            } else {
                p.online = false;
            }
        }

        std::lock_guard<std::mutex> lk(mu_);
        peers_ = std::move(copy);
        return alive;
    }

    // Build local node's MINERVA manifest JSON
    json::Value build_local_manifest(const BmpIndex& index) const {
        json::Value out = json::Object{};
        out["peer_id"] = self_id_;
        out["specialization"] = specialization_;
        out["doc_count"] = static_cast<int64_t>(index.doc_count());
        out["vocab_size"] = static_cast<int64_t>(index.vocab_size());

        BloomSummary b = index.peer_summary_bloom();
        out["bloom_hex"] = b.to_hex();
        out["bloom_count"] = static_cast<int64_t>(b.inserted_count);

        json::Object posts_obj;
        auto posts = index.term_directory_posts();
        for (const auto& [term, pair_stat] : posts) {
            posts_obj[term] = json::Array{
                static_cast<int64_t>(pair_stat.first),
                static_cast<int64_t>(pair_stat.second)
            };
        }
        out["posts"] = std::move(posts_obj);
        return out;
    }

    // MINERVA Overlap-Aware Complementary Peer Selection:
    // Picks peers that maximize quality * complementary_novelty relative to local + already chosen peers.
    std::vector<RemotePeerState> select_promising_peers(const QuerySpec& spec,
                                                        const BloomSummary& local_bloom,
                                                        size_t max_fanout = 2) const {
        std::vector<RemotePeerState> snapshot;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (intranet_only_ || !spec.use_p2p) return {};
            snapshot = peers_;
        }

        auto expanded = TextProcessor::expand_sparse_query(spec.terms);
        BloomSummary covered = local_bloom;
        std::vector<bool> picked(snapshot.size(), false);
        std::vector<RemotePeerState> chosen;

        for (size_t step = 0; step < max_fanout; ++step) {
            int best_idx = -1;
            double best_utility = 0.0;

            for (size_t i = 0; i < snapshot.size(); ++i) {
                if (picked[i] || !snapshot[i].online) continue;
                const auto& peer = snapshot[i];

                double raw_quality = 0.0;
                for (const auto& [term, w] : expanded) {
                    auto it = peer.term_posts.find(term);
                    if (it != peer.term_posts.end()) {
                        double df = static_cast<double>(it->second.first);
                        double max_imp = static_cast<double>(it->second.second) / 100.0;
                        raw_quality += static_cast<double>(w) * std::log(1.0 + df) * max_imp;
                    } else if (peer.bloom.might_contain(term)) {
                        raw_quality += 0.25 * static_cast<double>(w);
                    }
                }
                if (raw_quality <= 0.0 && spec.use_semantic) {
                    // Minimal semantic exploration score when lexical posts miss
                    raw_quality = 0.15;
                }
                if (raw_quality <= 0.0) continue;

                // Key MINERVA contribution: penalize peers whose Bloom summary heavily overlaps
                // with what we have already covered locally + from earlier selected peers!
                float overlap = covered.overlap_ratio(peer.bloom);
                double novelty = 1.0 - 0.70 * static_cast<double>(overlap);
                double utility = raw_quality * novelty;

                if (utility > best_utility) {
                    best_utility = utility;
                    best_idx = static_cast<int>(i);
                }
            }

            if (best_idx < 0) break;
            picked[best_idx] = true;
            covered.merge_or(snapshot[best_idx].bloom);
            chosen.push_back(snapshot[best_idx]);
        }
        return chosen;
    }

    // Execute full local-first + MINERVA P2P + Proof Bloom-filtered search and merge results
    std::vector<SearchHit> federated_search(const BmpIndex& local_index,
                                            const QuerySpec& spec,
                                            SearchDiagnostics* diag_out = nullptr) {
        auto t_start = std::chrono::steady_clock::now();
        SearchDiagnostics diag;

        // Step 1 (MINERVA): Always search LOCAL index first (free, zero network I/O)
        std::vector<SearchHit> merged = local_index.search(spec, &diag, nullptr);
        for (auto& h : merged) h.origin_peer = self_id_ + " (local)";

        bool allow_p2p = false;
        size_t total_peers = 0;
        {
            std::lock_guard<std::mutex> lk(mu_);
            allow_p2p = (!intranet_only_ && spec.use_p2p && !peers_.empty());
            total_peers = peers_.size();
        }
        diag.peers_known = static_cast<uint32_t>(total_peers);

        if (allow_p2p) {
            auto tp0 = std::chrono::steady_clock::now();

            // Refresh manifests lazily if none are marked online yet
            bool any_online = false;
            {
                std::lock_guard<std::mutex> lk(mu_);
                for (const auto& p : peers_) if (p.online) any_online = true;
            }
            if (!any_online) sync_manifests();

            // Estimate naive full-network posting broadcast cost (Basic scheme in Proof WI'06)
            uint64_t naive_bytes = 0;
            {
                std::lock_guard<std::mutex> lk(mu_);
                for (const auto& p : peers_) {
                    naive_bytes += static_cast<uint64_t>(p.doc_count) * 420ULL *
                                   std::max<size_t>(1, spec.terms.size());
                }
            }
            diag.p2p_bytes_naive = naive_bytes;

            // Step 2 (MINERVA): Overlap-aware peer selection
            BloomSummary local_bloom = local_index.peer_summary_bloom();
            auto chosen_peers = select_promising_peers(spec, local_bloom, 2);
            diag.peers_contacted = static_cast<uint32_t>(chosen_peers.size());

            // Proof URL Bloom filter of already-found URLs to avoid redundant wire transfer
            BloomSummary seen_urls_bloom;
            std::unordered_set<std::string> seen_urls_exact;
            for (const auto& h : merged) {
                seen_urls_bloom.add(h.url);
                seen_urls_exact.insert(h.url);
            }

            for (const auto& peer : chosen_peers) {
                diag.routed_peers.push_back(peer.peer_id);

                json::Value req = json::Object{};
                req["q"] = spec.raw_query;
                req["top_k"] = static_cast<int64_t>(spec.top_k);
                req["alpha"] = spec.alpha;
                req["beta"] = spec.beta;
                req["use_semantic"] = spec.use_semantic;
                req["mrl_dims"] = static_cast<int64_t>(spec.mrl_dims);
                req["filter_spam"] = spec.filter_spam;
                req["seen_bloom_hex"] = seen_urls_bloom.to_hex();
                req["seen_bloom_n"] = static_cast<int64_t>(seen_urls_bloom.inserted_count);

                std::string payload = json::dumps(req);
                std::string resp;
                if (http_request(peer.host, peer.port, "POST", "/p2p/query", payload, resp)) {
                    diag.p2p_bytes_sent += payload.size() + resp.size();
                    total_p2p_bytes_sent_ += payload.size() + resp.size();
                    total_p2p_bytes_naive_ += naive_bytes / std::max<size_t>(1, chosen_peers.size());

                    try {
                        auto rj = json::parse(resp);
                        for (const auto& hv : rj.get("hits").as_array()) {
                            std::string url = hv.get("url").as_string();
                            if (url.empty() || seen_urls_exact.count(url)) continue;
                            seen_urls_exact.insert(url);
                            seen_urls_bloom.add(url);

                            SearchHit hit;
                            hit.doc_id = static_cast<DocId>(hv.get("doc_id").as_int(0));
                            hit.url = std::move(url);
                            hit.host = hv.get("host").as_string();
                            hit.title = hv.get("title").as_string();
                            hit.snippet = hv.get("snippet").as_string();
                            hit.lang = hv.get("lang").as_string("en");
                            hit.filetype = hv.get("filetype").as_string("html");
                            hit.origin_peer = peer.peer_id;
                            hit.final_score = static_cast<float>(hv.get("final_score").as_double(0.0));
                            hit.bmp_lexical_score = static_cast<float>(hv.get("bmp_lexical_score").as_double(0.0));
                            hit.qama_semantic_score = static_cast<float>(hv.get("qama_semantic_score").as_double(0.0));
                            hit.bloom_precision = static_cast<float>(hv.get("bloom_precision").as_double(1.0));
                            hit.dga_spam_score = static_cast<float>(hv.get("dga_spam_score").as_double(0.0));
                            merged.push_back(std::move(hit));
                        }
                    } catch (...) {
                    }
                }
            }

            std::sort(merged.begin(), merged.end(), [](const SearchHit& a, const SearchHit& b) {
                return a.final_score > b.final_score;
            });
            if (merged.size() > spec.top_k) merged.resize(spec.top_k);

            auto tp1 = std::chrono::steady_clock::now();
            diag.p2p_federation_us = std::chrono::duration<double, std::micro>(tp1 - tp0).count();
        }

        auto t_end = std::chrono::steady_clock::now();
        diag.total_latency_us = std::chrono::duration<double, std::micro>(t_end - t_start).count();
        if (diag_out) *diag_out = diag;
        return merged;
    }

    std::vector<RemotePeerState> peers_snapshot() const {
        std::lock_guard<std::mutex> lk(mu_);
        return peers_;
    }

    const std::string& self_id() const { return self_id_; }
    const std::string& specialization() const { return specialization_; }
    uint64_t cumulative_bytes_sent() const { return total_p2p_bytes_sent_; }
    uint64_t cumulative_bytes_naive() const { return total_p2p_bytes_naive_; }

private:
    mutable std::mutex mu_;
    std::string self_id_;
    std::string specialization_;
    bool intranet_only_ = false;
    std::vector<RemotePeerState> peers_;
    uint64_t total_p2p_bytes_sent_ = 0;
    uint64_t total_p2p_bytes_naive_ = 0;

    static bool http_request(const std::string& host,
                             uint16_t port,
                             const std::string& method,
                             const std::string& path,
                             const std::string& body,
                             std::string& out_body) {
#ifndef _WIN32
        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        std::string port_s = std::to_string(port);
        if (::getaddrinfo(host.c_str(), port_s.c_str(), &hints, &res) != 0 || !res) {
            return false;
        }

        int sock = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (sock < 0) {
            ::freeaddrinfo(res);
            return false;
        }

        timeval tv{2, 0};
        ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        if (::connect(sock, res->ai_addr, res->ai_addrlen) != 0) {
            ::close(sock);
            ::freeaddrinfo(res);
            return false;
        }
        ::freeaddrinfo(res);

        std::string req = method + " " + path + " HTTP/1.1\r\nHost: " + host + ":" + port_s +
                          "\r\nContent-Type: application/json\r\nContent-Length: " +
                          std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        (void)::send(sock, req.data(), req.size(), 0);

        std::string raw;
        char buf[4096];
        ssize_t n = 0;
        while ((n = ::recv(sock, buf, sizeof(buf), 0)) > 0) {
            raw.append(buf, static_cast<size_t>(n));
        }
        ::close(sock);

        size_t hdr_end = raw.find("\r\n\r\n");
        if (hdr_end == std::string::npos) return false;
        if (raw.rfind("HTTP/1.1 200", 0) != 0 && raw.rfind("HTTP/1.0 200", 0) != 0) return false;
        out_body = raw.substr(hdr_end + 4);
        return true;
#else
        return false;
#endif
    }
};

} // namespace mouse
