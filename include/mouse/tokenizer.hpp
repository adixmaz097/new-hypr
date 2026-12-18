#pragma once

#include "mouse/types.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mouse {

class TextProcessor {
public:
    static bool is_stopword(const std::string& w) {
        static const std::unordered_set<std::string> stops = {
            "a", "an", "and", "are", "as", "at", "be", "by", "for", "from",
            "has", "he", "in", "is", "it", "its", "of", "on", "or", "that",
            "the", "their", "there", "these", "they", "this", "to", "was",
            "were", "will", "with", "into", "about", "than", "then", "can"
        };
        return stops.find(w) != stops.end();
    }

    static std::string stem(std::string w) {
        if (w.size() <= 4) return w;
        if (w == "c++" || w == "c++20") return w;

        auto ends_with = [&](std::string_view suf) {
            return w.size() > suf.size() + 2 &&
                   std::string_view(w).substr(w.size() - suf.size()) == suf;
        };

        if (ends_with("ing")) {
            w.resize(w.size() - 3);
            if (w.size() >= 4 && w[w.size() - 1] == w[w.size() - 2]) w.pop_back();
        } else if (ends_with("tion")) {
            w.resize(w.size() - 3); // -> "...t"
        } else if (ends_with("ments")) {
            w.resize(w.size() - 5);
        } else if (ends_with("ment")) {
            w.resize(w.size() - 4);
        } else if (ends_with("ies") && w.size() > 4) {
            w.resize(w.size() - 3);
            w.push_back('y');
        } else if (ends_with("ed")) {
            w.resize(w.size() - 2);
        } else if (ends_with("es") && w.size() > 4) {
            w.resize(w.size() - 2);
        } else if (w.back() == 's' && w[w.size() - 2] != 's' && w.size() > 3) {
            w.pop_back();
        }
        return w;
    }

    static std::vector<std::string> tokenize(std::string_view text, bool remove_stops = true, bool apply_stem = true) {
        std::vector<std::string> tokens;
        tokens.reserve(text.size() / 6 + 4);

        std::string cur;
        for (size_t i = 0; i < text.size(); ++i) {
            unsigned char uc = static_cast<unsigned char>(text[i]);
            if (std::isalnum(uc) || uc >= 0x80) {
                cur.push_back(static_cast<char>(std::tolower(uc)));
            } else if (uc == '+' && !cur.empty() && (cur == "c" || cur == "c+")) {
                cur.push_back('+');
            } else {
                if (!cur.empty()) {
                    flush_token(cur, tokens, remove_stops, apply_stem);
                    cur.clear();
                }
            }
        }
        if (!cur.empty()) {
            flush_token(cur, tokens, remove_stops, apply_stem);
        }
        return tokens;
    }

    static std::string detect_language(std::string_view text) {
        size_t devanagari_bytes = 0;
        size_t code_symbols = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(text[i]);
            if (c == 0xE0 && i + 1 < text.size()) {
                unsigned char c2 = static_cast<unsigned char>(text[i + 1]);
                if (c2 == 0xA4 || c2 == 0xA5) devanagari_bytes += 3;
            }
            if (c == '{' || c == '}' || c == ';' || c == '#') ++code_symbols;
        }
        if (devanagari_bytes > 12) return "hi";

        auto raw_tokens = tokenize(text, false, false);
        static const std::unordered_set<std::string> hinglish_words = {
            "hai", "hain", "nahi", "kya", "kaise", "aur", "mein", "se", "ko", "bhi", "karo"
        };
        size_t hi_hits = 0;
        for (const auto& t : raw_tokens) {
            if (hinglish_words.count(t)) ++hi_hits;
        }
        if (raw_tokens.size() >= 6 && hi_hits * 12 >= raw_tokens.size()) return "hi";
        if (text.size() > 40 && code_symbols * 25 > text.size()) return "code";
        return "en";
    }

    static std::string extract_host(std::string_view url) {
        size_t pos = url.find("://");
        size_t start = (pos == std::string_view::npos) ? 0 : pos + 3;
        size_t end = url.find_first_of(":/?#", start);
        std::string host(url.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        std::transform(host.begin(), host.end(), host.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (host.rfind("www.", 0) == 0) host = host.substr(4);
        return host.empty() ? "local.mouse" : host;
    }

    static std::string infer_filetype(std::string_view url) {
        size_t qpos = url.find_first_of("?#");
        std::string_view clean = url.substr(0, qpos);
        auto dot = clean.rfind('.');
        if (dot != std::string_view::npos && clean.size() - dot <= 6) {
            std::string ext(clean.substr(dot + 1));
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == "pdf" || ext == "md" || ext == "rss" || ext == "xml" ||
                ext == "json" || ext == "cpp" || ext == "hpp" || ext == "txt") {
                return ext == "xml" ? "rss" : ext;
            }
        }
        return "html";
    }

    static QuerySpec parse_query(std::string_view raw) {
        QuerySpec spec;
        spec.raw_query = std::string(raw);

        size_t i = 0;
        std::vector<std::string> free_words;

        while (i < raw.size()) {
            while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
            if (i >= raw.size()) break;

            if (raw[i] == '"') {
                ++i;
                size_t start = i;
                while (i < raw.size() && raw[i] != '"') ++i;
                std::string phrase(raw.substr(start, i - start));
                std::transform(phrase.begin(), phrase.end(), phrase.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (!phrase.empty()) {
                    spec.phrases.push_back(phrase);
                    auto ptoks = tokenize(phrase, true, true);
                    for (auto& pt : ptoks) free_words.push_back(std::move(pt));
                }
                if (i < raw.size() && raw[i] == '"') ++i;
                continue;
            }

            size_t start = i;
            while (i < raw.size() && !std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
            std::string chunk(raw.substr(start, i - start));

            std::string lower_chunk = chunk;
            std::transform(lower_chunk.begin(), lower_chunk.end(), lower_chunk.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            if (lower_chunk.rfind("lang:", 0) == 0 && lower_chunk.size() > 5) {
                spec.filter_lang = lower_chunk.substr(5);
            } else if ((lower_chunk.rfind("site:", 0) == 0 && lower_chunk.size() > 5) ||
                       (lower_chunk.rfind("url:", 0) == 0 && lower_chunk.size() > 4)) {
                size_t colon = lower_chunk.find(':');
                spec.filter_site = extract_host(lower_chunk.substr(colon + 1));
            } else if (lower_chunk.rfind("filetype:", 0) == 0 && lower_chunk.size() > 9) {
                spec.filter_filetype = lower_chunk.substr(9);
            } else if (lower_chunk.size() > 1 && lower_chunk[0] == '-') {
                auto negs = tokenize(lower_chunk.substr(1), false, true);
                for (auto& nt : negs) spec.exclude_terms.push_back(std::move(nt));
            } else {
                auto u_toks = tokenize(lower_chunk, true, false);
                for (auto& ut : u_toks) spec.raw_terms.push_back(std::move(ut));
                auto toks = tokenize(lower_chunk, true, true);
                for (auto& t : toks) free_words.push_back(std::move(t));
            }
        }

        // Deduplicate while preserving order
        std::unordered_set<std::string> seen;
        for (auto& w : free_words) {
            if (seen.insert(w).second) {
                spec.terms.push_back(std::move(w));
            }
        }
        return spec;
    }

    // SPLATE-inspired (SIGIR'24) sparse vocabulary expansion with learned-style impact weights.
    // Original query tokens carry weight 1.0; high-affinity vocabulary expansions carry 0.28..0.52
    // so Block-Max Pruning's beta knob can dynamically prune low-weight tail expansions.
    static std::vector<std::pair<std::string, float>> expand_sparse_query(const std::vector<std::string>& base_terms) {
        static const std::unordered_map<std::string, std::vector<std::pair<std::string, float>>> vocab_adapter = {
            {"search",       {{"retriev", 0.48f}, {"index", 0.42f}, {"query", 0.38f}, {"rank", 0.34f}}},
            {"p2p",          {{"peer", 0.52f}, {"decentraliz", 0.49f}, {"dht", 0.45f}, {"federat", 0.36f}}},
            {"peer",         {{"p2p", 0.50f}, {"dht", 0.42f}, {"minerva", 0.35f}, {"overlay", 0.31f}}},
            {"decentraliz",  {{"p2p", 0.50f}, {"peer", 0.44f}, {"ipfs", 0.33f}, {"dht", 0.38f}}},
            {"crawl",        {{"spider", 0.44f}, {"frontier", 0.45f}, {"polit", 0.40f}, {"freshnes", 0.38f}}},
            {"crawler",      {{"crawl", 0.52f}, {"frontier", 0.45f}, {"polit", 0.40f}, {"tres", 0.36f}}},
            {"semantic",     {{"embed", 0.52f}, {"vector", 0.48f}, {"matryoshka", 0.41f}, {"neural", 0.37f}}},
            {"vector",       {{"embed", 0.50f}, {"quantiz", 0.44f}, {"semantic", 0.42f}, {"hamm", 0.35f}}},
            {"quantiz",      {{"bit", 0.48f}, {"qama", 0.44f}, {"hamm", 0.42f}, {"compres", 0.36f}}},
            {"fast",         {{"latenc", 0.46f}, {"prun", 0.42f}, {"simd", 0.39f}, {"lightweight", 0.35f}}},
            {"lightweight",  {{"memory", 0.47f}, {"mmap", 0.45f}, {"compact", 0.41f}, {"edge", 0.34f}}},
            {"memory",       {{"ram", 0.50f}, {"mmap", 0.46f}, {"lightweight", 0.40f}, {"compact", 0.35f}}},
            {"c++",          {{"c++20", 0.52f}, {"simd", 0.42f}, {"native", 0.40f}, {"mmap", 0.34f}}},
            {"c++20",        {{"c++", 0.52f}, {"popcount", 0.44f}, {"native", 0.40f}}},
            {"rust",         {{"native", 0.42f}, {"memory", 0.38f}, {"bmp", 0.34f}}},
            {"spam",         {{"filter", 0.48f}, {"dga", 0.44f}, {"classifi", 0.40f}, {"gate", 0.35f}}},
            {"logic",        {{"boolean", 0.50f}, {"gate", 0.48f}, {"bitwise", 0.45f}, {"dga", 0.42f}}},
            {"yacy",         {{"p2p", 0.48f}, {"solr", 0.40f}, {"decentraliz", 0.44f}, {"intranet", 0.36f}}}
        };

        std::unordered_map<std::string, float> merged;
        for (const auto& t : base_terms) {
            merged[t] = std::max(merged[t], 1.0f);
            auto it = vocab_adapter.find(t);
            if (it != vocab_adapter.end()) {
                for (const auto& [exp_term, w] : it->second) {
                    merged[exp_term] = std::max(merged[exp_term], w);
                }
            }
        }

        std::vector<std::pair<std::string, float>> out(merged.begin(), merged.end());
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first < b.first;
        });
        return out;
    }

    static std::string make_snippet(std::string_view body, const std::vector<std::string>& query_terms, size_t max_len = 200) {
        if (body.empty()) return "";
        std::string lower_body(body);
        std::transform(lower_body.begin(), lower_body.end(), lower_body.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        size_t best_pos = 0;
        for (const auto& qt : query_terms) {
            if (qt.empty()) continue;
            size_t p = lower_body.find(qt);
            if (p != std::string::npos) {
                best_pos = (p > 40) ? (p - 40) : 0;
                break;
            }
        }

        while (best_pos > 0 && best_pos < body.size() && !std::isspace(static_cast<unsigned char>(body[best_pos]))) {
            --best_pos;
        }
        if (best_pos > 0 && std::isspace(static_cast<unsigned char>(body[best_pos]))) ++best_pos;

        std::string snip(body.substr(best_pos, max_len));
        for (char& c : snip) {
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        }
        if (best_pos > 0) snip = "..." + snip;
        if (best_pos + max_len < body.size()) snip += "...";
        return snip;
    }

    // 64-bit Charikar SimHash for near-duplicate document detection
    static uint64_t compute_simhash64(std::string_view text) {
        auto toks = tokenize(text, true, true);
        if (toks.empty()) return 0ULL;
        std::unordered_map<std::string, int32_t> tf;
        for (const auto& t : toks) ++tf[t];

        std::array<int32_t, 64> weights{};
        for (const auto& [term, w] : tf) {
            uint64_t h = 14695981039346656037ULL;
            for (unsigned char c : term) {
                h ^= c;
                h *= 1099511628211ULL;
            }
            h ^= (h >> 30);
            h *= 0xbf58476d1ce4e5b9ULL;
            h ^= (h >> 27);
            for (int b = 0; b < 64; ++b) {
                weights[b] += (h & (1ULL << b)) ? w : -w;
            }
        }
        uint64_t sig = 0ULL;
        for (int b = 0; b < 64; ++b) {
            if (weights[b] > 0) sig |= (1ULL << b);
        }
        return sig;
    }

    static uint32_t simhash_distance(uint64_t a, uint64_t b) {
        return static_cast<uint32_t>(std::popcount(a ^ b));
    }

    // Bounded Levenshtein edit distance for "Did you mean?" spellcheck
    static uint32_t edit_distance(std::string_view a, std::string_view b) {
        if (a == b) return 0;
        if (a.size() > 32 || b.size() > 32) return 99;
        std::vector<uint32_t> prev(b.size() + 1), cur(b.size() + 1);
        for (size_t j = 0; j <= b.size(); ++j) prev[j] = static_cast<uint32_t>(j);
        for (size_t i = 1; i <= a.size(); ++i) {
            cur[0] = static_cast<uint32_t>(i);
            for (size_t j = 1; j <= b.size(); ++j) {
                uint32_t cost = (a[i - 1] == b[j - 1]) ? 0U : 1U;
                cur[j] = std::min({prev[j] + 1U, cur[j - 1] + 1U, prev[j - 1] + cost});
            }
            std::swap(prev, cur);
        }
        return prev[b.size()];
    }

    // Clean MediaWiki wikitext ([[Page|Label]] -> Label, strip {{templates}} and '''markup''')
    static std::string strip_wiki_markup(std::string_view src) {
        std::string out;
        out.reserve(src.size());
        int brace_depth = 0;
        for (size_t i = 0; i < src.size(); ++i) {
            if (i + 1 < src.size() && src[i] == '{' && src[i + 1] == '{') {
                ++brace_depth; ++i; continue;
            }
            if (i + 1 < src.size() && src[i] == '}' && src[i + 1] == '}') {
                if (brace_depth > 0) --brace_depth;
                ++i; continue;
            }
            if (brace_depth > 0) continue;

            if (i + 1 < src.size() && src[i] == '[' && src[i + 1] == '[') {
                size_t close = src.find("]]", i + 2);
                if (close != std::string_view::npos) {
                    std::string_view inner = src.substr(i + 2, close - (i + 2));
                    size_t pipe = inner.rfind('|');
                    std::string_view label = (pipe == std::string_view::npos) ? inner : inner.substr(pipe + 1);
                    out.append(label);
                    i = close + 1;
                    continue;
                }
            }
            if (src[i] == '\'' || src[i] == '=') {
                out.push_back(' ');
                continue;
            }
            out.push_back(src[i]);
        }
        return out;
    }

private:
    static void flush_token(std::string& cur, std::vector<std::string>& out, bool remove_stops, bool apply_stem) {
        if (cur.size() < 2 && cur != "c") return;
        if (remove_stops && is_stopword(cur)) return;
        if (apply_stem) cur = stem(std::move(cur));
        if (!cur.empty()) out.push_back(std::move(cur));
    }
};

} // namespace mouse
