#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mouse {

using DocId = uint32_t;

struct ImageRecord {
    std::string image_url;
    std::string alt;
    std::string page_url;
    std::string page_title;
    std::string host;
};

struct ImageHit {
    std::string image_url;
    std::string alt;
    std::string page_url;
    std::string page_title;
    std::string host;
    std::string origin_peer = "local";
    float score = 0.0f;
};

struct FacetCount {
    std::string key;
    uint32_t count = 0;
};

struct SearchFacets {
    std::vector<FacetCount> hosts;
    std::vector<FacetCount> filetypes;
    std::vector<FacetCount> langs;
};

struct Document {
    DocId id = 0;
    std::string url;
    std::string host;
    std::string title;
    std::string body;
    std::string lang = "en";
    std::string filetype = "html";
    uint64_t crawled_at = 0;
    uint32_t token_count = 0;
    uint64_t content_simhash = 0;

    // Outbound links & extracted images (for PageRank & Image Search)
    std::vector<std::string> outlinks;
    std::vector<std::pair<std::string, std::string>> images; // (img_url, alt)

    // PageRank + PoliteBinaryLambdaCrawl parameters (SIGIR 2019)
    float pagerank = 1.0f;
    float importance = 1.0f;    // mu_i (blended prior + link-graph PageRank)
    float change_rate = 0.2f;   // Delta_i (changes/day)
    float recrawl_rate = 0.0f;  // Optimal rho_i* solved under politeness constraints

    // DGA (DiffLogic) 64-bit zero-MAC spam gate outputs
    float dga_spam_score = 0.0f;
    bool is_spam = false;

    // YaCy-inspired community curation signals
    int32_t user_boost = 0;     // +1 promoted, -1 demoted, 0 neutral
    bool bookmarked = false;
};

struct QuerySpec {
    std::string raw_query;
    std::vector<std::string> raw_terms; // unstemmed tokens for spellcheck & autocomplete
    std::vector<std::string> terms;
    std::vector<std::string> phrases;
    std::vector<std::string> exclude_terms;
    std::string filter_lang;
    std::string filter_site;
    std::string filter_filetype;

    size_t top_k = 10;
    float alpha = 1.0f;         // BMP early-stopping knob (1.0 = exact top-k, <1.0 = fast approx)
    float beta = 1.0f;          // BMP query-term pruning ratio (0.2 .. 1.0)
    bool use_semantic = true;   // QAMA 2-bit + MRL nested embeddings
    uint32_t mrl_dims = 128;    // Nested Matryoshka slice: 32, 64, or 128
    bool use_p2p = true;        // P2P federated mode vs private Intranet mode
    bool filter_spam = true;    // DGA bitwise spam gate filter
};

struct SearchHit {
    DocId doc_id = 0;
    std::string url;
    std::string host;
    std::string title;
    std::string snippet;
    std::string lang;
    std::string filetype;
    std::string origin_peer = "local";

    float final_score = 0.0f;
    float bmp_lexical_score = 0.0f;
    float qama_semantic_score = 0.0f;
    float pagerank = 1.0f;
    float bloom_precision = 1.0f;
    float dga_spam_score = 0.0f;
    bool is_spam = false;
    int32_t user_boost = 0;
    bool bookmarked = false;
    float recrawl_rate = 0.0f;
};

struct SearchDiagnostics {
    double total_latency_us = 0.0;
    double local_bmp_us = 0.0;
    double qama_rerank_us = 0.0;
    double dga_gate_us = 0.0;
    double p2p_federation_us = 0.0;

    uint32_t total_blocks = 0;
    uint32_t evaluated_blocks = 0;
    uint32_t pruned_blocks = 0;
    uint32_t active_query_terms = 0;
    uint32_t expanded_query_terms = 0;
    uint32_t spam_filtered_count = 0;
    uint32_t duplicates_skipped = 0;

    std::string query_intent = "GENERAL";
    std::string did_you_mean;
    SearchFacets facets;

    uint32_t peers_known = 0;
    uint32_t peers_contacted = 0;
    uint64_t p2p_bytes_sent = 0;
    uint64_t p2p_bytes_naive = 0;
    std::vector<std::string> routed_peers;
};

} // namespace mouse
