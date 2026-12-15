#include "mouse/node.hpp"
#include "mouse/seed_corpus.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace mouse;

namespace {

int g_passed = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::cerr << "[FAIL] " << (msg) << " (" << __FILE__ << ":"          \
                      << __LINE__ << ")\n";                                     \
            std::exit(1);                                                       \
        }                                                                       \
    } while (0)

void pass(const std::string& name) {
    ++g_passed;
    std::cout << "  [PASS] " << name << "\n";
}

void test_tokenizer_and_query_syntax() {
    auto spec = TextProcessor::parse_query("C++20 \"block max\" site:arxiv.org lang:en filetype:pdf -casino");
    CHECK(spec.filter_site == "arxiv.org", "site: filter parsed");
    CHECK(spec.filter_lang == "en", "lang: filter parsed");
    CHECK(spec.filter_filetype == "pdf", "filetype: filter parsed");
    CHECK(spec.phrases.size() == 1 && spec.phrases[0] == "block max", "phrase parsed");
    CHECK(spec.exclude_terms.size() == 1 && spec.exclude_terms[0] == "casino", "exclude term parsed");

    bool has_cpp20 = false;
    for (const auto& t : spec.terms) {
        if (t == "c++20") has_cpp20 = true;
    }
    CHECK(has_cpp20, "C++20 token preserved intact");

    auto hi_lang = TextProcessor::detect_language("Mouse ek halka aur tez search engine hai jo aam computer par chalta hai");
    CHECK(hi_lang == "hi", "Hinglish language detection works");

    auto exp = TextProcessor::expand_sparse_query({"p2p"});
    CHECK(exp.size() >= 3, "SPLATE sparse vocabulary adapter expands query");
    pass("Tokenizer, Hinglish detection & YaCy advanced query syntax");
}

void test_proof_bloom_summary() {
    BloomSummary b;
    std::vector<std::string> words = {"minerva", "proof", "matryoshka", "qama", "splate", "bmp"};
    for (const auto& w : words) b.add(w);

    CHECK(b.might_contain_all(words), "Zero false negatives on inserted terms");
    CHECK(b.precision() > 0.98f && b.precision() <= 1.0f, "Proof Bloom precision formula in valid high range");

    auto hex = b.to_hex();
    auto b2 = BloomSummary::from_hex(hex, b.inserted_count);
    CHECK(b.overlap_ratio(b2) > 0.999f, "Bloom hex round-trip exact");
    pass("Proof (IEEE WI'06) 512-bit Bloom Summary & precision estimator");
}

void test_mrl_qama_2bit_embeddings() {
    QamaMrlEmbedder emb;
    std::vector<std::array<float, QamaMrlEmbedder::FULL_DIM>> batch;
    for (const auto& d : SeedCorpus::alpha_docs()) batch.push_back(emb.embed_continuous(d.title + " " + d.body));
    for (const auto& d : SeedCorpus::gamma_docs()) batch.push_back(emb.embed_continuous(d.title + " " + d.body));
    emb.adapt_thresholds(batch);

    auto q_sem = emb.encode_text("decentralized peer to peer dht search routing");
    auto d_match = emb.encode_text("collaborative p2p peer search over distributed dht directory");
    auto d_unrel = emb.encode_text("homemade garlic butter pasta cooking recipe kitchen");

    for (uint32_t mrl_dim : {32U, 64U, 128U}) {
        float s_match = QamaMrlEmbedder::similarity(q_sem, d_match, mrl_dim);
        float s_unrel = QamaMrlEmbedder::similarity(q_sem, d_unrel, mrl_dim);
        CHECK(s_match > s_unrel + 0.15f, "QAMA 2-bit XOR+POPCOUNT separates semantic match at MRL prefix");
    }
    CHECK(sizeof(QamaCode::packed_2bit) == 32, "128-dim 2-bit packed code occupies exactly 32 bytes");
    pass("MRL + QAMA (NeurIPS'22 + CIKM'25) nested 32/64/128-dim 2-bit Hamming search");
}

void test_dga_difflogic_circuit() {
    // 1. Verify continuous relaxation + analytical softmax backprop learns non-linear XOR -> 4-bit collapse
    DgaCircuit xor_net;
    xor_net.build({2, 8, 1}, 7);
    std::vector<std::vector<float>> X = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}};
    std::vector<float> y = {0.0f, 1.0f, 1.0f, 0.0f};
    float acc = xor_net.train_binary(X, y, 220, 0.12f);
    CHECK(acc == 1.0f, "DGA learns exact non-linear XOR after 4-bit discrete collapse");

    // 2. Verify Web Spam DGA circuit & operator histogram = 100%
    DgaSearchGates gates;
    CHECK(gates.spam_circuit().discrete_accuracy() >= 0.90f, "DGA spam classifier >=90% post-collapse accuracy");

    double pct_sum = 0.0;
    const auto& hist = gates.spam_circuit().op_histogram();
    for (uint32_t c : hist) {
        pct_sum += 100.0 * static_cast<double>(c) / static_cast<double>(gates.spam_circuit().total_gates());
    }
    CHECK(std::abs(pct_sum - 100.0) < 1e-5, "DGA 16-operator histogram sums strictly to 100.0%");

    float clean_s = gates.score_spam(
        "https://arxiv.org/pdf/2405.01117.pdf",
        "Faster Learned Sparse Retrieval with Block-Max Pruning",
        "We present a fast block-max pruning algorithm for learned sparse retrieval over inverted indexes.");
    float spam_s = gates.score_spam(
        "http://bonus-spin-777888-promo.xyz/cash",
        "FREE MONEY CASINO JACKPOT 100% GUARANTEED WINNER!!!",
        "CLICK HERE NOW!!! FREE MONEY CASINO BONUS SPIN DOUBLE YOUR CRYPTO GIVEAWAY INSTANT LOAN$$$!!!");
    CHECK(clean_s < 0.45f && spam_s >= 0.55f, "DGA cleanly separates research paper from casino spam");
    pass("Aditya's DGA / DiffLogic 4-bit zero-MAC circuit (XOR + Spam classifier)");
}

void test_bmp_exactness_and_mmap() {
    BmpIndex idx;
    std::vector<Document> docs;
    for (int i = 0; i < 96; ++i) {
        std::string topic = (i % 12 == 0)
            ? "sparse retrieval inverted index latency fast query engine architecture"
            : "general web document note number " + std::to_string(i) + " archive";
        std::string title = "Doc " + std::to_string(i) + ((i % 12 == 0) ? " Sparse Retrieval" : " Archive");
        if (i == 36) {
            title = "Doc 36 Block Max Pruning Exact Sparse Retrieval";
            topic = "block max pruning accelerates block max pruning over inverted index blocks";
        } else if (i % 12 == 0) {
            topic += " block pruning";
        }
        docs.push_back(SeedCorpus::make_doc("https://test.mouse/doc-" + std::to_string(i), title, topic));
    }
    idx.upsert_batch(docs);

    QuerySpec q = TextProcessor::parse_query("block max pruning");
    q.top_k = 5;
    q.use_semantic = false;
    q.alpha = 1.0f;

    SearchDiagnostics diag;
    auto hits = idx.search(q, &diag);
    CHECK(!hits.empty() && hits[0].url == "https://test.mouse/doc-36", "BMP ranks top exact BM25 document #1");
    CHECK(diag.pruned_blocks > 0, "BMP prunes non-competitive blocks while preserving exactness");

    // Verify exact top-5 match against exhaustive k=96 evaluation
    QuerySpec q_exh = q;
    q_exh.top_k = 96;
    auto exh_hits = idx.search(q_exh);
    CHECK(hits.size() == std::min<size_t>(5, exh_hits.size()), "BMP top-k size matches exhaustive");
    for (size_t k = 0; k < hits.size(); ++k) {
        CHECK(hits[k].doc_id == exh_hits[k].doc_id, "BMP alpha=1.0 is 100% exact vs exhaustive scoring");
    }

    // Verify binary snapshot + POSIX mmap reload
    std::string snap = "/tmp/mouse_unit_test/index.mouse";
    CHECK(idx.save_snapshot(snap), "Saved binary snapshot");
    BmpIndex reloaded;
    CHECK(reloaded.load_snapshot_mmap(snap), "Reloaded binary snapshot via POSIX mmap");
    CHECK(reloaded.doc_count() == 96, "Reloaded exact doc count");
    auto hits2 = reloaded.search(q);
    CHECK(!hits2.empty() && hits2[0].url == hits[0].url, "mmap reloaded index produces identical top ranking");
    std::filesystem::remove_all("/tmp/mouse_unit_test");
    pass("BMP (SIGIR'24) Block-Max Pruning exact top-k & POSIX mmap persistence");
}

void test_tres_and_polite_lambda_crawl() {
    TresTreeFrontier frontier;
    frontier.set_focus_keywords({"search", "pruning", "sparse"});
    for (int i = 0; i < 24; ++i) {
        std::string host = "host" + std::to_string(i % 6) + ".org";
        std::string anchor = (i % 2 == 0) ? "sparse search pruning paper" : "random recipe blog";
        frontier.push_candidate("https://" + host + "/p" + std::to_string(i), anchor, (i % 2 == 0) ? 0.9f : 0.1f, i % 4);
    }
    auto leaves = frontier.inspect_leaves();
    CHECK(leaves.size() >= 2, "TRES online variance-reduction splits frontier into multiple leaves");

    auto docs = SeedCorpus::alpha_docs();
    auto gdocs = SeedCorpus::gamma_docs();
    docs.insert(docs.end(), gdocs.begin(), gdocs.end());

    double budget_R = 6.0;
    double cap_Rh = 1.2;
    auto sched = PoliteLambdaScheduler::solve(docs, budget_R, cap_Rh);

    std::unordered_map<std::string, double> host_sums;
    double total = 0.0;
    for (size_t i = 0; i < docs.size(); ++i) {
        std::string h = TextProcessor::extract_host(docs[i].url);
        docs[i].host = h;
    }
    sched = PoliteLambdaScheduler::solve(docs, budget_R, cap_Rh);
    for (size_t i = 0; i < docs.size(); ++i) {
        host_sums[docs[i].host] += sched.optimal_rates[i];
        total += sched.optimal_rates[i];
    }
    for (const auto& [h, sum_r] : host_sums) {
        CHECK(sum_r <= cap_Rh + 1e-4, "PoliteBinaryLambdaCrawl strictly obeys per-host politeness R_h");
    }
    CHECK(total <= budget_R + 1e-4, "PoliteBinaryLambdaCrawl obeys global crawler budget R");
    CHECK(sched.optimal_freshness >= sched.uniform_freshness - 1e-6,
          "PoliteBinaryLambdaCrawl beats or matches uniform freshness");
    pass("TRES Tree-Frontier + PoliteBinaryLambdaCrawl (SIGIR'19) optimal politeness solver");
}

void test_live_p2p_federation() {
    std::string tmp = "/tmp/mouse_p2p_test";
    std::filesystem::remove_all(tmp);

    MouseNode peer_b("peer-beta", "Systems", tmp + "/beta");
    peer_b.load_or_seed(SeedCorpus::beta_docs());
    CHECK(peer_b.start_http("127.0.0.1", 19181), "Started peer-beta on 19181");

    MouseNode peer_g("peer-gamma", "IR Papers", tmp + "/gamma");
    peer_g.load_or_seed(SeedCorpus::gamma_docs());
    CHECK(peer_g.start_http("127.0.0.1", 19182), "Started peer-gamma on 19182");

    MouseNode peer_a("peer-alpha", "Gateway", tmp + "/alpha");
    peer_a.load_or_seed(SeedCorpus::alpha_docs());
    peer_a.p2p().add_peer("127.0.0.1", 19181);
    peer_a.p2p().add_peer("127.0.0.1", 19182);
    CHECK(peer_a.p2p().sync_manifests() == 2, "Synced manifests from 2 live TCP peers");

    // Intranet mode should NOT contact remote peers
    QuerySpec q_intra = TextProcessor::parse_query("SPLATE ColBERTv2 adapter");
    q_intra.use_p2p = false;
    q_intra.use_semantic = false;
    SearchDiagnostics d_intra;
    auto h_intra = peer_a.p2p().federated_search(peer_a.index(), q_intra, &d_intra);
    CHECK(d_intra.peers_contacted == 0 && h_intra.empty(), "Intranet mode isolates local index");

    // P2P mode routes via MINERVA to peer-gamma and retrieves SPLATE paper!
    QuerySpec q_p2p = TextProcessor::parse_query("SPLATE ColBERTv2 adapter");
    q_p2p.use_p2p = true;
    SearchDiagnostics d_p2p;
    auto h_p2p = peer_a.p2p().federated_search(peer_a.index(), q_p2p, &d_p2p);
    CHECK(!h_p2p.empty() && h_p2p[0].origin_peer == "peer-gamma",
          "MINERVA routes query to peer-gamma and returns federated hit");
    CHECK(d_p2p.p2p_bytes_sent < d_p2p.p2p_bytes_naive,
          "MINERVA + Proof saves P2P bandwidth vs naive broadcast");

    peer_b.stop_http();
    peer_g.stop_http();
    std::filesystem::remove_all(tmp);
    pass("Live 3-Node TCP/HTTP P2P Federation (MINERVA routing + Proof Bloom filter)");
}

} // namespace

int main() {
    std::cout << "Running Mouse C++20 Search Engine Test Suite...\n";
    test_tokenizer_and_query_syntax();
    test_proof_bloom_summary();
    test_mrl_qama_2bit_embeddings();
    test_dga_difflogic_circuit();
    test_bmp_exactness_and_mmap();
    test_tres_and_polite_lambda_crawl();
    test_live_p2p_federation();
    std::cout << "All " << g_passed << "/7 test suites PASSED! (Process RSS: "
              << MouseNode::read_process_rss_mb() << " MB)\n";
    return 0;
}
