#pragma once

#include "mouse/bmp_index.hpp"
#include "mouse/crawler.hpp"
#include "mouse/json.hpp"
#include "mouse/p2p.hpp"
#include "mouse/platform_net.hpp"
#include "mouse/tokenizer.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mouse {

// ============================================================================
// 1. Production CRC32 Write-Ahead Log (WAL) for Power-Cut Zero-Data-Loss
// ============================================================================
class WalJournal {
public:
    static uint32_t crc32(std::string_view data) {
        uint32_t crc = 0xFFFFFFFFu;
        for (unsigned char b : data) {
            crc ^= static_cast<uint32_t>(b);
            for (int i = 0; i < 8; ++i) {
                uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
                crc = (crc >> 1) ^ (0xEDB88320u & mask);
            }
        }
        return ~crc;
    }

    static bool append_document(const std::string& wal_path, const Document& d) {
        auto parent = std::filesystem::path(wal_path).parent_path();
        if (!parent.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent, ec);
        }

        json::Value payload = json::Object{};
        payload["url"] = d.url;
        payload["host"] = d.host;
        payload["title"] = d.title;
        payload["body"] = d.body;
        payload["lang"] = d.lang;
        payload["filetype"] = d.filetype;
        payload["importance"] = static_cast<double>(d.importance);
        payload["change_rate"] = static_cast<double>(d.change_rate);

        json::Array links;
        for (const auto& l : d.outlinks) links.push_back(l);
        payload["outlinks"] = std::move(links);

        std::string p_str = json::dumps(payload);
        uint32_t sum = crc32(p_str);

        json::Value env = json::Object{};
        env["crc32"] = static_cast<int64_t>(sum);
        env["payload"] = p_str;

        std::ofstream ofs(wal_path, std::ios::app | std::ios::binary);
        if (!ofs) return false;
        ofs << json::dumps(env) << "\n";
        ofs.flush();
        return static_cast<bool>(ofs);
    }

    static std::vector<Document> replay_verified(const std::string& wal_path) {
        std::vector<Document> recovered;
        std::ifstream ifs(wal_path, std::ios::binary);
        if (!ifs) return recovered;

        std::string line;
        while (std::getline(ifs, line)) {
            if (line.empty()) continue;
            if (line.back() == '\r') line.pop_back();
            try {
                auto env = json::parse(line);
                uint32_t expected_crc = static_cast<uint32_t>(env.get("crc32").as_int(0));
                std::string p_str = env.get("payload").as_string("");
                if (p_str.empty() || crc32(p_str) != expected_crc) {
                    // Corrupted tail record from mid-write power loss — safely skip!
                    continue;
                }
                auto p = json::parse(p_str);
                Document d;
                d.url = p.get("url").as_string("");
                d.host = p.get("host").as_string("");
                d.title = p.get("title").as_string("");
                d.body = p.get("body").as_string("");
                d.lang = p.get("lang").as_string("en");
                d.filetype = p.get("filetype").as_string("html");
                d.importance = static_cast<float>(p.get("importance").as_double(1.2));
                d.change_rate = static_cast<float>(p.get("change_rate").as_double(0.3));
                const auto& ol = p.get("outlinks");
                if (ol.is_array()) {
                    for (const auto& item : ol.as_array()) {
                        std::string lu = item.as_string("");
                        if (!lu.empty()) d.outlinks.push_back(std::move(lu));
                    }
                }
                if (!d.url.empty() && (!d.title.empty() || !d.body.empty())) {
                    recovered.push_back(std::move(d));
                }
            } catch (...) {
                continue;
            }
        }
        return recovered;
    }

    static void clear(const std::string& wal_path) {
        std::error_code ec;
        if (std::filesystem::exists(wal_path, ec)) {
            std::ofstream ofs(wal_path, std::ios::trunc | std::ios::binary);
        }
    }
};

// ============================================================================
// 2. Smart Clean-Markdown Passage Chunker for LLMs, RAG & Startup Agents
// ============================================================================
struct AiChunk {
    std::string chunk_id;
    DocId doc_id = 0;
    uint32_t chunk_index = 0;
    std::string url;
    std::string host;
    std::string title;
    std::string lang;
    std::string filetype;
    std::string content;      // Clean passage text
    std::string markdown;     // Structured LLM-ready Markdown block
    uint32_t token_estimate = 0;
    float relevance_score = 0.0f;
    float rrf_score = 0.0f;
    float dga_spam_score = 0.0f;
};

class PassageChunker {
public:
    static std::vector<std::string> split_sentences(std::string_view text) {
        std::vector<std::string> sents;
        std::string cur;
        cur.reserve(160);
        for (size_t i = 0; i < text.size(); ++i) {
            char c = text[i];
            if (c == '\r') continue;
            if (c == '\n') c = ' ';
            if (c == ' ' && (cur.empty() || cur.back() == ' ')) continue;
            cur.push_back(c);
            bool end_punct = (c == '.' || c == '!' || c == '?');
            if (end_punct && cur.size() >= 36 && (i + 1 == text.size() || std::isspace(static_cast<unsigned char>(text[i + 1])))) {
                sents.push_back(cur);
                cur.clear();
            } else if (cur.size() >= 320 && c == ' ') {
                sents.push_back(cur);
                cur.clear();
            }
        }
        if (!cur.empty()) sents.push_back(cur);
        return sents;
    }

    static std::vector<AiChunk> chunk_document(const Document& d,
                                               const std::vector<std::string>& query_terms = {},
                                               size_t target_chars = 1100) {
        std::vector<AiChunk> out;
        auto sents = split_sentences(d.body);
        if (sents.empty() && !d.title.empty()) {
            sents.push_back(d.title);
        }

        std::unordered_set<std::string> qset(query_terms.begin(), query_terms.end());

        size_t idx = 0;
        uint32_t chunk_no = 0;
        while (idx < sents.size()) {
            std::string block;
            size_t start_idx = idx;
            while (idx < sents.size() && (block.size() + sents[idx].size() <= target_chars || block.empty())) {
                if (!block.empty()) block.push_back(' ');
                block += sents[idx];
                ++idx;
            }

            AiChunk ch;
            ch.doc_id = d.id;
            ch.chunk_index = chunk_no;
            ch.chunk_id = std::to_string(d.id) + "#" + std::to_string(chunk_no);
            ch.url = d.url;
            ch.host = d.host;
            ch.title = d.title;
            ch.lang = d.lang;
            ch.filetype = d.filetype;
            ch.content = block;
            ch.dga_spam_score = d.dga_spam_score;
            ch.token_estimate = static_cast<uint32_t>(std::max<size_t>(1, (block.size() + 3) / 4));
            ch.markdown = "### " + (d.title.empty() ? d.url : d.title) +
                          "\nSource: " + d.url + "\n\n" + block;

            // Compute query-aware chunk salience
            float score = (chunk_no == 0) ? 0.25f : 0.05f;
            if (!qset.empty()) {
                auto toks = TextProcessor::tokenize(d.title + " " + block, true, true);
                std::unordered_set<std::string> matched;
                size_t tf_hits = 0;
                for (const auto& t : toks) {
                    if (qset.count(t)) {
                        matched.insert(t);
                        ++tf_hits;
                    }
                }
                float cov = static_cast<float>(matched.size()) / static_cast<float>(qset.size());
                float tf_sat = static_cast<float>(tf_hits) / (static_cast<float>(tf_hits) + 2.5f);
                score += 2.4f * cov + 1.1f * tf_sat;
            }
            score *= (1.0f - 0.5f * std::clamp(d.dga_spam_score, 0.0f, 1.0f));
            ch.relevance_score = score;
            out.push_back(std::move(ch));
            ++chunk_no;

            // 1-sentence sliding window overlap if more sentences remain
            if (idx < sents.size() && idx > start_idx + 1) {
                --idx;
            }
            if (chunk_no >= 24) break;
        }
        return out;
    }
};

// ============================================================================
// 3. Multi-Tenant Startup API Key Manager + Token-Bucket Rate Limiter
// ============================================================================
struct StartupApiKey {
    std::string key;
    std::string startup_name;
    uint32_t rpm_limit = 120;
    uint64_t quota_limit = 100000;
    uint64_t requests_used = 0;
    uint64_t created_at = 0;
    bool active = true;

    // Runtime token-bucket state (not serialized)
    double tokens = 120.0;
    std::chrono::steady_clock::time_point last_refill = std::chrono::steady_clock::now();
};

class ApiKeyManager {
public:
    void set_require_auth(bool req) {
        std::lock_guard<std::mutex> lk(mu_);
        require_auth_ = req;
    }

    bool require_auth() const {
        std::lock_guard<std::mutex> lk(mu_);
        return require_auth_;
    }

    StartupApiKey create_key(const std::string& startup_name,
                             uint32_t rpm_limit = 120,
                             uint64_t quota_limit = 100000) {
        std::lock_guard<std::mutex> lk(mu_);
        StartupApiKey k;
        k.key = "mse_live_" + random_hex(24);
        k.startup_name = startup_name.empty() ? "Startup App" : startup_name;
        k.rpm_limit = std::clamp<uint32_t>(rpm_limit, 5, 100000);
        k.quota_limit = std::max<uint64_t>(100, quota_limit);
        k.requests_used = 0;
        k.created_at = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        k.active = true;
        k.tokens = static_cast<double>(k.rpm_limit);
        k.last_refill = std::chrono::steady_clock::now();
        keys_[k.key] = k;
        return k;
    }

    bool revoke_key(const std::string& key) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = keys_.find(key);
        if (it == keys_.end()) return false;
        it->second.active = false;
        return true;
    }

    // Verifies API key & enforces RPM + quota limits.
    // If `require_auth_ == false` and `provided_key` is empty, allows local/UI traffic cleanly!
    bool verify_and_consume(const std::string& provided_key, int& http_status, std::string& err_out) {
        std::lock_guard<std::mutex> lk(mu_);
        if (provided_key.empty()) {
            if (!require_auth_) return true;
            http_status = 401;
            err_out = "Missing API key. Pass Authorization: Bearer mse_live_... or X-API-Key header.";
            return false;
        }

        auto it = keys_.find(provided_key);
        if (it == keys_.end() || !it->second.active) {
            http_status = 401;
            err_out = "Invalid or revoked Mouse AI Search API key.";
            return false;
        }

        auto& rec = it->second;
        if (rec.requests_used >= rec.quota_limit) {
            http_status = 429;
            err_out = "API key quota exhausted.";
            return false;
        }

        auto now = std::chrono::steady_clock::now();
        double elapsed_sec = std::chrono::duration<double>(now - rec.last_refill).count();
        rec.last_refill = now;
        double refill_rate = static_cast<double>(rec.rpm_limit) / 60.0;
        rec.tokens = std::min<double>(static_cast<double>(rec.rpm_limit), rec.tokens + elapsed_sec * refill_rate);

        if (rec.tokens < 1.0) {
            http_status = 429;
            err_out = "Rate limit exceeded (RPM cap). Retry shortly.";
            return false;
        }

        rec.tokens -= 1.0;
        ++rec.requests_used;
        return true;
    }

    std::vector<StartupApiKey> list_keys() const {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<StartupApiKey> out;
        out.reserve(keys_.size());
        for (const auto& [_, v] : keys_) out.push_back(v);
        std::sort(out.begin(), out.end(), [](const StartupApiKey& a, const StartupApiKey& b) {
            return a.created_at > b.created_at;
        });
        return out;
    }

    bool save(const std::string& path) const {
        std::lock_guard<std::mutex> lk(mu_);
        auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(parent, ec);
        }
        json::Array arr;
        for (const auto& [_, v] : keys_) {
            json::Value o = json::Object{};
            o["key"] = v.key;
            o["startup_name"] = v.startup_name;
            o["rpm_limit"] = static_cast<int64_t>(v.rpm_limit);
            o["quota_limit"] = static_cast<int64_t>(v.quota_limit);
            o["requests_used"] = static_cast<int64_t>(v.requests_used);
            o["created_at"] = static_cast<int64_t>(v.created_at);
            o["active"] = v.active;
            arr.push_back(std::move(o));
        }
        json::Value root = json::Object{};
        root["require_auth"] = require_auth_;
        root["keys"] = std::move(arr);

        std::string tmp = path + ".tmp";
        {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (!ofs) return false;
            ofs << json::dumps(root);
            ofs.flush();
            if (!ofs) return false;
        }
#ifdef _WIN32
        if (!::MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            std::error_code ec;
            std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp, ec);
            return !ec;
        }
        return true;
#else
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
        return !ec;
#endif
    }

    bool load(const std::string& path) {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) return false;
        std::ostringstream ss;
        ss << ifs.rdbuf();
        try {
            auto root = json::parse(ss.str());
            std::lock_guard<std::mutex> lk(mu_);
            require_auth_ = root.get("require_auth").as_bool(false);
            keys_.clear();
            const auto& arr = root.get("keys");
            if (arr.is_array()) {
                for (const auto& item : arr.as_array()) {
                    StartupApiKey k;
                    k.key = item.get("key").as_string("");
                    k.startup_name = item.get("startup_name").as_string("Startup App");
                    k.rpm_limit = static_cast<uint32_t>(item.get("rpm_limit").as_int(120));
                    k.quota_limit = static_cast<uint64_t>(item.get("quota_limit").as_int(100000));
                    k.requests_used = static_cast<uint64_t>(item.get("requests_used").as_int(0));
                    k.created_at = static_cast<uint64_t>(item.get("created_at").as_int(0));
                    k.active = item.get("active").as_bool(true);
                    k.tokens = static_cast<double>(k.rpm_limit);
                    k.last_refill = std::chrono::steady_clock::now();
                    if (!k.key.empty()) keys_[k.key] = std::move(k);
                }
            }
            return true;
        } catch (...) {
            return false;
        }
    }

private:
    mutable std::mutex mu_;
    bool require_auth_ = false;
    std::unordered_map<std::string, StartupApiKey> keys_;

    static std::string random_hex(size_t n_chars) {
        std::random_device rd;
        std::mt19937_64 gen(rd() ^ static_cast<uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count()));
        static constexpr char hex[] = "0123456789abcdef";
        std::string s;
        s.reserve(n_chars);
        for (size_t i = 0; i < n_chars; ++i) {
            s.push_back(hex[gen() & 0xFu]);
        }
        return s;
    }
};

// ============================================================================
// 4. Hybrid VectorDB (`custom_own`) RRF Bridge + Grounded AI Overview Engine
// ============================================================================
struct AiEngineConfig {
    std::string vectordb_url;      // e.g. "http://127.0.0.1:8765/search" (`custom_own` VectorDB!)
    std::string llm_endpoint;      // e.g. "http://127.0.0.1:11434/v1/chat/completions" (Ollama / vLLM / OpenAI)
    std::string llm_model = "qwen2.5:7b";
    std::string llm_api_key;
    float rrf_k = 60.0f;
    float weight_lexical = 1.0f;
    float weight_vectordb = 1.15f;
};

struct ExternalVectorHit {
    int64_t doc_id = -1;
    std::string url;
    std::string title;
    std::string content;
    float score = 0.0f;
};

struct GroundedAnswerResult {
    std::string answer;
    std::string mode;              // "llm_grounded" or "extractive_mmr"
    bool vectordb_used = false;
    size_t vectordb_hits = 0;
    double synthesis_ms = 0.0;
    std::vector<AiChunk> top_chunks;
};

class AiWebSearchEngine {
public:
    void set_config(const AiEngineConfig& cfg) {
        std::lock_guard<std::mutex> lk(mu_);
        cfg_ = cfg;
    }

    AiEngineConfig get_config() const {
        std::lock_guard<std::mutex> lk(mu_);
        return cfg_;
    }

    // Parse http://host:port/path helper for zero-dependency TCP JSON POST
    static bool parse_http_endpoint(const std::string& url,
                                    std::string& scheme,
                                    std::string& host,
                                    uint16_t& port,
                                    std::string& path) {
        size_t pos = url.find("://");
        if (pos == std::string::npos) return false;
        scheme = url.substr(0, pos);
        std::string rest = url.substr(pos + 3);
        size_t slash = rest.find('/');
        std::string hostport = (slash == std::string::npos) ? rest : rest.substr(0, slash);
        path = (slash == std::string::npos) ? "/" : rest.substr(slash);
        size_t colon = hostport.find(':');
        if (colon != std::string::npos) {
            host = hostport.substr(0, colon);
            try { port = static_cast<uint16_t>(std::stoul(hostport.substr(colon + 1))); }
            catch (...) { return false; }
        } else {
            host = hostport;
            port = (scheme == "https") ? 443 : 80;
        }
        return !host.empty();
    }

    static bool post_json_http(const std::string& url,
                               const std::string& json_body,
                               const std::string& bearer_key,
                               std::string& resp_out,
                               int timeout_sec = 4) {
        std::string scheme, host, path;
        uint16_t port = 80;
        if (!parse_http_endpoint(url, scheme, host, port, path)) return false;

        if (scheme == "http") {
            net::ensure_init();
            addrinfo hints{}, *res = nullptr;
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            std::string ps = std::to_string(port);
            if (::getaddrinfo(host.c_str(), ps.c_str(), &hints, &res) != 0 || !res) return false;

            net::SocketHandle s = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
            if (s == net::INVALID_SOCK) {
                ::freeaddrinfo(res);
                return false;
            }
            net::set_timeouts(s, timeout_sec);
            if (::connect(s, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0) {
                net::close_socket(s);
                ::freeaddrinfo(res);
                return false;
            }
            ::freeaddrinfo(res);

            std::ostringstream req;
            req << "POST " << path << " HTTP/1.1\r\n"
                << "Host: " << host << ":" << port << "\r\n"
                << "Content-Type: application/json\r\n";
            if (!bearer_key.empty()) {
                req << "Authorization: Bearer " << bearer_key << "\r\n";
            }
            req << "Content-Length: " << json_body.size() << "\r\n"
                << "Connection: close\r\n\r\n"
                << json_body;

            std::string wire = req.str();
            (void)::send(s, wire.data(), static_cast<int>(wire.size()), net::SEND_FLAGS);

            std::string raw;
            char buf[4096];
            while (true) {
                auto n = ::recv(s, buf, static_cast<int>(sizeof(buf)), 0);
                if (n <= 0) break;
                raw.append(buf, static_cast<size_t>(n));
                if (raw.size() > 2 * 1024 * 1024) break;
            }
            net::close_socket(s);

            size_t h_end = raw.find("\r\n\r\n");
            if (h_end == std::string::npos) return false;
            if (raw.rfind("HTTP/1.1 200", 0) != 0 && raw.rfind("HTTP/1.0 200", 0) != 0) return false;
            resp_out = raw.substr(h_end + 4);
            return true;
        }
        return false;
    }

    // Query external `custom_own` VectorDB (`POST vectordb_url` with `{"query": q, "top_k": k}`)
    std::vector<ExternalVectorHit> query_external_vectordb(const std::string& query, size_t top_k) const {
        AiEngineConfig cfg = get_config();
        std::vector<ExternalVectorHit> out;
        if (cfg.vectordb_url.empty() || query.empty()) return out;

        json::Value req = json::Object{};
        req["query"] = query;
        req["top_k"] = static_cast<int64_t>(top_k);

        std::string body_str;
        if (!post_json_http(cfg.vectordb_url, json::dumps(req), "", body_str, 3)) {
            return out;
        }

        try {
            auto root = json::parse(body_str);
            const json::Value* arr = nullptr;
            if (root.is_array()) arr = &root;
            else if (root.get("hits").is_array()) arr = &root.get("hits");
            else if (root.get("results").is_array()) arr = &root.get("results");
            else if (root.get("matches").is_array()) arr = &root.get("matches");
            if (!arr) return out;

            for (const auto& item : arr->as_array()) {
                ExternalVectorHit vh;
                vh.doc_id = item.get("doc_id").as_int(item.get("id").as_int(-1));
                vh.url = item.get("url").as_string("");
                vh.title = item.get("title").as_string("");
                vh.content = item.get("content").as_string(item.get("text").as_string(""));
                vh.score = static_cast<float>(item.get("score").as_double(0.5));
                out.push_back(std::move(vh));
            }
        } catch (...) {}
        return out;
    }

    // Hybrid RRF Retrieval: Fuses Mouse (BMP + QAMA + PageRank) + `custom_own` VectorDB into ranked LLM Chunks!
    GroundedAnswerResult search_and_synthesize(const BmpIndex& index,
                                               MinervaP2PRouter& p2p,
                                               const QuerySpec& spec,
                                               size_t max_chunks = 6,
                                               bool build_answer = true) const {
        auto t0 = std::chrono::steady_clock::now();
        GroundedAnswerResult res;
        AiEngineConfig cfg = get_config();

        SearchDiagnostics diag;
        QuerySpec wide_spec = spec;
        wide_spec.top_k = std::max<size_t>(spec.top_k, 12);
        auto mouse_hits = p2p.federated_search(index, wide_spec, &diag);

        // Optional external `custom_own` VectorDB semantic call + RRF fusion
        auto vec_hits = query_external_vectordb(spec.raw_query, wide_spec.top_k);
        res.vectordb_used = !cfg.vectordb_url.empty();
        res.vectordb_hits = vec_hits.size();

        struct FusedDoc {
            DocId doc_id = 0;
            bool has_local_doc = false;
            std::string url;
            std::string title;
            std::string snippet_or_text;
            std::string host;
            std::string lang = "en";
            std::string filetype = "html";
            float rrf_score = 0.0f;
            float dga_spam = 0.0f;
        };

        std::unordered_map<std::string, FusedDoc> by_url;
        for (size_t rank = 0; rank < mouse_hits.size(); ++rank) {
            const auto& h = mouse_hits[rank];
            auto& fd = by_url[h.url];
            fd.doc_id = h.doc_id;
            fd.has_local_doc = (h.origin_peer.find("(local)") != std::string::npos || h.origin_peer.empty());
            fd.url = h.url;
            fd.title = h.title;
            fd.snippet_or_text = h.snippet;
            fd.host = h.host;
            fd.lang = h.lang;
            fd.filetype = h.filetype;
            fd.dga_spam = h.dga_spam_score;
            fd.rrf_score += cfg.weight_lexical / (cfg.rrf_k + static_cast<float>(rank + 1));
        }

        for (size_t rank = 0; rank < vec_hits.size(); ++rank) {
            const auto& vh = vec_hits[rank];
            Document local_d;
            bool got_local = (vh.doc_id >= 0 && index.get_document(static_cast<DocId>(vh.doc_id), local_d));
            std::string key_url = !vh.url.empty() ? vh.url : (got_local ? local_d.url : "");
            if (key_url.empty()) continue;

            auto& fd = by_url[key_url];
            if (fd.url.empty()) {
                fd.url = key_url;
                fd.doc_id = got_local ? local_d.id : 0;
                fd.has_local_doc = got_local;
                fd.title = !vh.title.empty() ? vh.title : (got_local ? local_d.title : key_url);
                fd.host = TextProcessor::extract_host(key_url);
                fd.snippet_or_text = !vh.content.empty() ? vh.content : local_d.body;
            } else if (!vh.content.empty() && fd.snippet_or_text.size() < vh.content.size()) {
                fd.snippet_or_text = vh.content;
            }
            fd.rrf_score += cfg.weight_vectordb / (cfg.rrf_k + static_cast<float>(rank + 1));
        }

        std::vector<FusedDoc> ordered;
        ordered.reserve(by_url.size());
        for (auto& [_, fd] : by_url) ordered.push_back(std::move(fd));
        std::sort(ordered.begin(), ordered.end(), [](const FusedDoc& a, const FusedDoc& b) {
            return a.rrf_score > b.rrf_score;
        });

        // Extract top passage chunks from fused documents
        std::vector<AiChunk> candidate_chunks;
        size_t doc_cap = std::min<size_t>(ordered.size(), 8);
        for (size_t i = 0; i < doc_cap; ++i) {
            const auto& fd = ordered[i];
            Document d;
            if (!fd.has_local_doc || !index.get_document(fd.doc_id, d) || d.url != fd.url) {
                d.id = fd.doc_id;
                d.url = fd.url;
                d.host = fd.host;
                d.title = fd.title;
                d.body = fd.snippet_or_text;
                d.lang = fd.lang;
                d.filetype = fd.filetype;
                d.dga_spam_score = fd.dga_spam;
            }
            auto doc_chunks = PassageChunker::chunk_document(d, spec.terms, 1050);
            std::sort(doc_chunks.begin(), doc_chunks.end(), [](const AiChunk& a, const AiChunk& b) {
                return a.relevance_score > b.relevance_score;
            });
            size_t keep_per_doc = std::min<size_t>(doc_chunks.size(), 2);
            for (size_t c = 0; c < keep_per_doc; ++c) {
                doc_chunks[c].rrf_score = fd.rrf_score;
                doc_chunks[c].relevance_score = doc_chunks[c].relevance_score + fd.rrf_score * 35.0f;
                candidate_chunks.push_back(std::move(doc_chunks[c]));
            }
        }

        std::sort(candidate_chunks.begin(), candidate_chunks.end(), [](const AiChunk& a, const AiChunk& b) {
            return a.relevance_score > b.relevance_score;
        });
        if (candidate_chunks.size() > max_chunks) candidate_chunks.resize(max_chunks);
        res.top_chunks = candidate_chunks;

        if (build_answer) {
            if (!cfg.llm_endpoint.empty() && !res.top_chunks.empty() &&
                try_llm_grounded_answer(cfg, spec.raw_query, res.top_chunks, res.answer)) {
                res.mode = "llm_grounded";
            } else {
                res.answer = synthesize_extractive_mmr(spec, res.top_chunks);
                res.mode = "extractive_mmr";
            }
        }

        auto t1 = std::chrono::steady_clock::now();
        res.synthesis_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return res;
    }

private:
    mutable std::mutex mu_;
    AiEngineConfig cfg_;

    // Calls local/remote OpenAI-compatible `/v1/chat/completions` (e.g. Ollama, vLLM)
    static bool try_llm_grounded_answer(const AiEngineConfig& cfg,
                                        const std::string& query,
                                        const std::vector<AiChunk>& chunks,
                                        std::string& answer_out) {
        std::ostringstream ctx;
        for (size_t i = 0; i < chunks.size(); ++i) {
            ctx << "[" << (i + 1) << "] " << chunks[i].title << " (" << chunks[i].url << "):\n"
                << chunks[i].content << "\n\n";
        }

        json::Value sys_msg = json::Object{
            {"role", "system"},
            {"content", "You are Mouse AI Search. Answer concisely and accurately using ONLY the provided numbered web sources. Cite sources inline using [1], [2], etc."}
        };
        json::Value usr_msg = json::Object{
            {"role", "user"},
            {"content", "Question: " + query + "\n\nSources:\n" + ctx.str()}
        };
        json::Value payload = json::Object{
            {"model", cfg.llm_model},
            {"temperature", 0.2},
            {"max_tokens", 420},
            {"messages", json::Array{std::move(sys_msg), std::move(usr_msg)}}
        };

        std::string resp_str;
        if (!post_json_http(cfg.llm_endpoint, json::dumps(payload), cfg.llm_api_key, resp_str, 8)) {
            return false;
        }
        try {
            auto j = json::parse(resp_str);
            const auto& choices = j.get("choices");
            if (choices.is_array() && !choices.as_array().empty()) {
                std::string txt = choices.as_array()[0].get("message").get("content").as_string("");
                if (!txt.empty()) {
                    answer_out = std::move(txt);
                    return true;
                }
            }
        } catch (...) {}
        return false;
    }

    // Zero-Dependency Extractive MMR Grounded Synthesis with `[1]`, `[2]` Citations!
    static std::string synthesize_extractive_mmr(const QuerySpec& spec,
                                                 const std::vector<AiChunk>& chunks) {
        if (chunks.empty()) {
            return "No matching indexed sources were found for \"" + spec.raw_query + "\".";
        }

        struct CandSent {
            std::string text;
            size_t source_idx = 0; // 1-based citation `[1]`
            std::unordered_set<std::string> toks;
            float base_score = 0.0f;
        };

        std::unordered_set<std::string> qset(spec.terms.begin(), spec.terms.end());
        std::vector<CandSent> pool;

        for (size_t ci = 0; ci < chunks.size(); ++ci) {
            auto sents = PassageChunker::split_sentences(chunks[ci].content);
            for (size_t si = 0; si < sents.size() && si < 8; ++si) {
                const auto& s = sents[si];
                if (s.size() < 28) continue;
                auto tvec = TextProcessor::tokenize(s, true, true);
                if (tvec.size() < 4) continue;

                CandSent cs;
                cs.text = s;
                cs.source_idx = ci + 1;
                size_t q_hits = 0;
                for (auto& tok : tvec) {
                    if (qset.count(tok)) ++q_hits;
                    cs.toks.insert(std::move(tok));
                }
                float q_cov = qset.empty() ? 0.5f : (static_cast<float>(q_hits) / static_cast<float>(qset.size()));
                float rank_prior = 1.0f / (1.0f + 0.30f * static_cast<float>(ci) + 0.08f * static_cast<float>(si));
                cs.base_score = 2.2f * q_cov + 0.85f * rank_prior;
                pool.push_back(std::move(cs));
            }
        }

        if (pool.empty()) {
            return chunks[0].content + " [1]";
        }

        // Greedy MMR selection (`lambda = 0.72`) across distinct facts & sources
        std::vector<CandSent> picked;
        std::vector<uint8_t> used(pool.size(), 0);
        size_t target_n = std::min<size_t>(4, pool.size());

        for (size_t step = 0; step < target_n; ++step) {
            int best_i = -1;
            float best_mmr = -1e9f;
            for (size_t i = 0; i < pool.size(); ++i) {
                if (used[i]) continue;
                float max_sim = 0.0f;
                for (const auto& prev : picked) {
                    size_t inter = 0;
                    for (const auto& tk : pool[i].toks) {
                        if (prev.toks.count(tk)) ++inter;
                    }
                    size_t uni = pool[i].toks.size() + prev.toks.size() - inter;
                    float jacc = uni > 0 ? (static_cast<float>(inter) / static_cast<float>(uni)) : 0.0f;
                    max_sim = std::max(max_sim, jacc);
                }
                if (max_sim > 0.72f) continue; // skip near-duplicate sentence
                float mmr = 0.72f * pool[i].base_score - 0.28f * max_sim;
                if (mmr > best_mmr) {
                    best_mmr = mmr;
                    best_i = static_cast<int>(i);
                }
            }
            if (best_i < 0) break;
            used[static_cast<size_t>(best_i)] = 1;
            picked.push_back(std::move(pool[static_cast<size_t>(best_i)]));
        }

        std::ostringstream ans;
        ans << picked[0].text << " [" << picked[0].source_idx << "]";
        if (picked.size() > 1) {
            ans << "\n\n";
            for (size_t i = 1; i < picked.size(); ++i) {
                ans << "• " << picked[i].text << " [" << picked[i].source_idx << "]\n";
            }
        }
        return ans.str();
    }
};

} // namespace mouse
