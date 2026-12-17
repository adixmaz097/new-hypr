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
            topic += " block pruning chapter" + std::to_string(i * 17) +
                     " edition" + std::to_string(i * 31) +
                     " volume" + std::to_string(i * 7);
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

void test_robots_txt_and_sitemap() {
    std::string robots =
        "User-agent: *\n"
        "Disallow: /private/\n"
        "Allow: /private/public-doc.html\n"
        "Disallow: /*.tmp$\n"
        "Crawl-delay: 1.5\n"
        "Sitemap: https://example.org/sitemap.xml\n";

    auto pol = RobotsTxtPolicy::parse(robots);
    CHECK(!pol.is_allowed("/private/secret.html"), "robots.txt blocks /private/secret.html");
    CHECK(pol.is_allowed("/private/public-doc.html"), "robots.txt longest-match Allow overrides Disallow");
    CHECK(!pol.is_allowed("/cache/file.tmp"), "robots.txt wildcard + $ anchor works");
    CHECK(pol.is_allowed("/docs/index.html"), "robots.txt allows normal public path");
    CHECK(std::abs(pol.crawl_delay_sec - 1.5) < 1e-6, "robots.txt parses Crawl-delay");
    CHECK(pol.sitemaps.size() == 1 && pol.sitemaps[0] == "https://example.org/sitemap.xml",
          "robots.txt extracts Sitemap URL");

    std::string sm = "<urlset><url><loc>https://a.org/1</loc></url><url><loc>https://a.org/2</loc></url></urlset>";
    auto urls = WebExtractor::parse_sitemap_xml(sm);
    CHECK(urls.size() == 2 && urls[0] == "https://a.org/1", "sitemap.xml parser extracts <loc> URLs");
    pass("RFC 9309 robots.txt policy (Allow/Disallow/Wildcards/Crawl-delay) & sitemap.xml");
}

void test_pdf_local_folder_and_wiki_oaipmh() {
    std::string tmp_dir = "/tmp/mouse_folder_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    // 1. Write synthetic uncompressed PDF stream with Title + BT/Tj/TJ/ET operators
    std::string raw_pdf =
        "%PDF-1.4\n"
        "1 0 obj << /Title (Quantum Sparse Index Manual) >> endobj\n"
        "2 0 obj << /Length 96 >> stream\n"
        "BT /F1 12 Tf 72 720 Td (Block Max Pruning inside native PDF manual) Tj "
        "[(Matryoshka ) -120 (quantization)] TJ ET\n"
        "endstream endobj\n%%EOF\n";
    {
        std::ofstream pf(tmp_dir + "/manual.pdf", std::ios::binary);
        pf.write(raw_pdf.data(), static_cast<std::streamsize>(raw_pdf.size()));
        std::ofstream mf(tmp_dir + "/notes.md");
        mf << "# Local Intranet Architecture\nZero copy mmap index for engineering teams.\n";
    }

    auto folder_docs = FileIndexer::crawl_local_directory(tmp_dir, 50);
    CHECK(folder_docs.size() == 2, "Recursive local folder crawler indexed both .pdf and .md");

    bool found_pdf = false;
    for (const auto& d : folder_docs) {
        if (d.filetype == "pdf") {
            found_pdf = true;
            CHECK(d.title == "Quantum Sparse Index Manual", "PDF extractor parsed /Title dictionary");
            CHECK(d.body.find("Block Max Pruning") != std::string::npos &&
                  d.body.find("Matryoshka") != std::string::npos,
                  "PDF extractor decoded Tj and TJ text operators");
        }
    }
    CHECK(found_pdf, "PDF document detected with filetype=pdf");
    std::filesystem::remove_all(tmp_dir);

    // 2. MediaWiki XML & OAI-PMH XML importers
    std::string wiki_xml =
        "<mediawiki><page><title>Decentralized Search</title><revision>"
        "<text>'''Mouse''' uses [[Block-Max Pruning|BMP]] and {{Cite web|url=x}} for P2P search.</text>"
        "</revision></page></mediawiki>";
    auto wdocs = FileIndexer::parse_mediawiki_xml(wiki_xml, "https://wiki.mouse/w/");
    CHECK(wdocs.size() == 1 && wdocs[0].body.find("BMP") != std::string::npos &&
          wdocs[0].body.find("{{") == std::string::npos,
          "MediaWiki XML parser strips wiki templates & links cleanly");

    std::string oai_xml =
        "<OAI-PMH><record><header><identifier>oai:test:1</identifier></header><metadata>"
        "<dc:title>Optimal Politeness Crawling</dc:title><dc:creator>Kolobov</dc:creator>"
        "<dc:description>Freshness optimization under host politeness constraints.</dc:description>"
        "<dc:identifier>https://arxiv.org/abs/1905.00001</dc:identifier>"
        "</metadata></record></OAI-PMH>";
    auto odocs = FileIndexer::parse_oaipmh_xml(oai_xml);
    CHECK(odocs.size() == 1 && odocs[0].url == "https://arxiv.org/abs/1905.00001",
          "OAI-PMH Dublin Core XML parser extracts academic record");
    pass("Native PDF text extractor, Local Folder crawler, MediaWiki XML & OAI-PMH connectors");
}

void test_simhash_pagerank_spellcheck_facets_and_images() {
    BmpIndex idx;

    // Hub doc cited by 2 other docs -> must achieve higher Link-Graph PageRank!
    Document hub = SeedCorpus::make_doc(
        "https://ir.org/bmp-core",
        "Matryoshka Block Max Pruning Reference",
        "Matryoshka quantization and block max pruning accelerate neural sparse retrieval across inverted index blocks on modern CPU hardware.",
        1.0f, 0.2f, {}, {{"https://ir.org/img/bmp.svg", "BMP Architecture Chart"}});
    Document citer1 = SeedCorpus::make_doc(
        "https://ir.org/paper-1",
        "Follow-up Study One",
        "Builds upon sparse retrieval methods and inverted index pruning.",
        1.0f, 0.2f, {"https://ir.org/bmp-core"});
    Document citer2 = SeedCorpus::make_doc(
        "https://other.org/paper-2",
        "Follow-up Study Two",
        "Evaluates distributed search systems across peer clusters.",
        1.0f, 0.2f, {"https://ir.org/bmp-core"});

    idx.upsert_batch({hub, citer1, citer2});

    // Near-duplicate mirror on a DIFFERENT URL -> SimHash must skip it!
    Document mirror = SeedCorpus::make_doc(
        "https://mirror-site.org/copied-bmp-core",
        "Matryoshka Block Max Pruning Reference",
        "Matryoshka quantization and block max pruning accelerate neural sparse retrieval across inverted index blocks on modern CPU hardware.");
    bool dup_skipped = false;
    idx.upsert_document(mirror, true, &dup_skipped);
    CHECK(dup_skipped && idx.duplicates_skipped() == 1 && idx.doc_count() == 3,
          "64-bit Charikar SimHash detects & skips near-duplicate mirror URL");

    // Verify iterative PageRank boosted hub (id 0) > citer1 (id 1)
    Document saved_hub, saved_citer;
    idx.get_document(0, saved_hub);
    idx.get_document(1, saved_citer);
    CHECK(saved_hub.pagerank > saved_citer.pagerank + 0.2f,
          "Iterative Link-Graph PageRank assigns higher authority to cited hub document");

    // Verify prefix autocomplete
    auto sugs = idx.suggest_completions("matry", 5);
    CHECK(!sugs.empty() && sugs[0] == "matryoshka", "Prefix autocomplete suggests 'matryoshka' for 'matry'");

    // Verify Levenshtein 'Did you mean?' spellcheck + dynamic facets
    QuerySpec typo_q = TextProcessor::parse_query("matryshka quantizaton");
    SearchDiagnostics diag;
    idx.search(typo_q, &diag);
    CHECK(diag.did_you_mean == "matryoshka quantization",
          "Levenshtein spellcheck suggests 'matryoshka quantization' for typo query");

    QuerySpec ok_q = TextProcessor::parse_query("sparse retrieval");
    SearchDiagnostics diag2;
    idx.search(ok_q, &diag2);
    CHECK(!diag2.facets.hosts.empty() && !diag2.facets.filetypes.empty(),
          "Search populates dynamic host & filetype facets");

    // Verify Image Search
    auto imgs = idx.search_images("architecture chart", 8);
    CHECK(imgs.size() == 1 && imgs[0].image_url == "https://ir.org/img/bmp.svg",
          "Image Search retrieves matching <img> by alt/title terms");
    pass("SimHash near-dedup, Link-Graph PageRank, Autocomplete, Spellcheck, Facets & Image Search");
}

void test_gossip_autodiscovery_and_opensearch() {
    std::string tmp = "/tmp/mouse_gossip_test";
    std::filesystem::remove_all(tmp);

    MouseNode node_c("node-c", "Leaf Peer C", tmp + "/c");
    node_c.load_or_seed(SeedCorpus::gamma_docs());
    CHECK(node_c.start_http("127.0.0.1", 19283), "Started node-c on 19283");

    MouseNode node_b("node-b", "Relay Peer B", tmp + "/b");
    node_b.load_or_seed(SeedCorpus::beta_docs());
    node_b.p2p().add_peer("127.0.0.1", 19283, "node-c");
    node_b.p2p().sync_manifests();
    CHECK(node_b.start_http("127.0.0.1", 19282), "Started node-b on 19282");

    // node-a ONLY connects to node-b (19282) — Gossip must auto-discover node-c (19283)!
    MouseNode node_a("node-a", "Bootstrap Peer A", tmp + "/a");
    node_a.load_or_seed(SeedCorpus::alpha_docs());
    CHECK(node_a.start_http("127.0.0.1", 19281), "Started node-a on 19281");
    node_a.p2p().add_peer("127.0.0.1", 19282);
    size_t alive = node_a.p2p().sync_manifests();
    CHECK(alive == 2 && node_a.p2p().peers_snapshot().size() == 2,
          "Gossip Peer Exchange automatically discovered node-c through node-b!");

    // Verify OpenSearch XML endpoint on node-a
    std::string os_xml, err;
    CHECK(WebExtractor::fetch_url("http://127.0.0.1:19281/opensearch.xml", os_xml, err),
          "Fetched /opensearch.xml over HTTP");
    CHECK(os_xml.find("<OpenSearchDescription") != std::string::npos &&
          os_xml.find("{searchTerms}") != std::string::npos,
          "OpenSearch XML serves valid search template");

    node_a.stop_http();
    node_b.stop_http();
    node_c.stop_http();
    std::filesystem::remove_all(tmp);
    pass("Gossip P2P Auto-Discovery (A -> B -> discovers C) & W3C OpenSearch XML");
}

void test_compressed_flatedecode_pdf_and_docx_xlsx() {
    // 1. Real zlib level-9 Dynamic Huffman (BTYPE=2) + LZ77 compressed /FlateDecode PDF stream
    constexpr uint8_t dyn_zlib[] = {
        0x78, 0xda, 0xed, 0xcc, 0x41, 0x0e, 0x82, 0x30, 0x14, 0x45, 0xd1, 0xad, 0x5c, 0x27, 0x46, 0x43,
        0xa2, 0x80, 0x3b, 0x80, 0xda, 0x99, 0xd1, 0x41, 0x07, 0x4e, 0x1b, 0x7c, 0x42, 0x0d, 0xf9, 0x24,
        0x50, 0x59, 0x3f, 0x0b, 0xd1, 0xb3, 0x80, 0xd3, 0x04, 0xce, 0xbe, 0xa2, 0xaa, 0x09, 0x6f, 0x0e,
        0xb7, 0xe9, 0xbb, 0x88, 0xb5, 0x3c, 0x5d, 0x68, 0x8b, 0xa2, 0x2e, 0xb1, 0x98, 0xd3, 0x2a, 0xfc,
        0x18, 0xb3, 0x9c, 0xba, 0xe9, 0x25, 0x1e, 0xce, 0xb3, 0xc7, 0xdd, 0xdb, 0x27, 0xc9, 0xf2, 0x1c,
        0x4d, 0x99, 0x45, 0x71, 0xee, 0x06, 0x64, 0x7d, 0x32, 0xed, 0xf8, 0x37, 0x3f, 0xd6, 0x1c, 0x09,
        0x1f, 0xae, 0x61, 0x03, 0x7f, 0x7f, 0xba, 0xd2
    };
    std::string flate_pdf =
        "%PDF-1.7\n"
        "1 0 obj << /Title <FEFF0045006E007400650072007000720069007300650020005000440046> >> endobj\n"
        "2 0 obj << /Filter /FlateDecode /Length 104 >>\nstream\n";
    flate_pdf.append(reinterpret_cast<const char*>(dyn_zlib), sizeof(dyn_zlib));
    flate_pdf.append("\nendstream\nendobj\n%%EOF\n");

    auto [pdf_title, pdf_body] = FileIndexer::extract_pdf_bytes(flate_pdf, "fallback.pdf");
    CHECK(pdf_title == "Enterprise PDF", "UTF-16BE <FEFF...> PDF /Title decoded cleanly");
    CHECK(pdf_body.find("FlateDecode PDF & DOCX intranet search engine") != std::string::npos,
          "Pure C++20 RFC 1951 Dynamic Huffman + LZ77 /FlateDecode PDF extracted");

    // 2. Real PKZIP-compressed .docx (Word) & .xlsx (Excel) archives indexed from local folder
    std::string docx_bytes = DeflateZip::build_zip_archive({
        {"docProps/core.xml",
         "<?xml version=\"1.0\"?><cp:coreProperties><dc:title>Intranet Architecture Spec</dc:title></cp:coreProperties>"},
        {"word/document.xml",
         "<w:document><w:body><w:p><w:r><w:t>Zero-dependency C++20 DOCX parser extracts Word paragraphs &amp; tables.</w:t></w:r></w:p></w:body></w:document>"}
    });
    std::string xlsx_bytes = DeflateZip::build_zip_archive({
        {"docProps/core.xml", "<cp:coreProperties><dc:title>Q4 Server Inventory</dc:title></cp:coreProperties>"},
        {"xl/sharedStrings.xml", "<sst><si><t>RaspberryPi Cluster Node Alpha</t></si></sst>"}
    });

    std::string tmp_dir = "/tmp/mouse_office_test";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    {
        std::ofstream f1(tmp_dir + "/spec.docx", std::ios::binary);
        f1.write(docx_bytes.data(), static_cast<std::streamsize>(docx_bytes.size()));
        std::ofstream f2(tmp_dir + "/inventory.xlsx", std::ios::binary);
        f2.write(xlsx_bytes.data(), static_cast<std::streamsize>(xlsx_bytes.size()));
        std::ofstream f3(tmp_dir + "/compressed.pdf", std::ios::binary);
        f3.write(flate_pdf.data(), static_cast<std::streamsize>(flate_pdf.size()));
    }

    BmpIndex idx;
    idx.upsert_batch(FileIndexer::crawl_local_directory(tmp_dir, 20));
    CHECK(idx.doc_count() == 3, "Indexed compressed .pdf, .docx, and .xlsx from directory");

    auto docx_hits = idx.search(TextProcessor::parse_query("Word paragraphs filetype:docx"));
    CHECK(docx_hits.size() == 1 && docx_hits[0].title == "Intranet Architecture Spec",
          "Search retrieves .docx Word document by content & filetype:docx");

    auto xlsx_hits = idx.search(TextProcessor::parse_query("RaspberryPi filetype:xlsx"));
    CHECK(xlsx_hits.size() == 1 && xlsx_hits[0].title == "Q4 Server Inventory",
          "Search retrieves .xlsx Excel workbook by sharedStrings & filetype:xlsx");

    std::filesystem::remove_all(tmp_dir);
    pass("Compressed /FlateDecode PDF (Dynamic Huffman + UTF-16BE) & Native DOCX/XLSX ZIP parsers");
}

void test_live_ftp_intranet_crawler() {
    net::ensure_init();
    const uint16_t ctrl_port = 19421;
    const uint16_t data_port = 19422;

    std::string docx_payload = DeflateZip::build_zip_archive({
        {"docProps/core.xml", "<cp:coreProperties><dc:title>FTP Engineering Handbook</dc:title></cp:coreProperties>"},
        {"word/document.xml", "<w:document><w:body><w:p><w:r><w:t>Passive FTP intranet crawler indexes DOCX over sockets.</w:t></w:r></w:p></w:body></w:document>"}
    });
    std::string flate_stream = DeflateZip::compress_zlib("BT /F1 12 Tf (FTP Compressed PDF Specification Document) Tj ET");
    std::string pdf_payload =
        "%PDF-1.5\n1 0 obj << /Title (FTP Spec PDF) >> endobj\n"
        "2 0 obj << /Filter /FlateDecode /Length " + std::to_string(flate_stream.size()) + " >>\nstream\n" +
        flate_stream + "\nendstream\nendobj\n%%EOF\n";

    auto make_listener = [](uint16_t port) -> net::SocketHandle {
        net::SocketHandle s = ::socket(AF_INET, SOCK_STREAM, 0);
        net::set_reuseaddr(s);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(s, 4) != 0) {
            net::close_socket(s);
            return net::INVALID_SOCK;
        }
        return s;
    };

    net::SocketHandle ctrl_srv = make_listener(ctrl_port);
    net::SocketHandle data_srv = make_listener(data_port);
    CHECK(ctrl_srv != net::INVALID_SOCK && data_srv != net::INVALID_SOCK, "Bound loopback FTP test listeners");

    std::thread ftp_server([&]() {
        net::SocketHandle cs = ::accept(ctrl_srv, nullptr, nullptr);
        if (cs == net::INVALID_SOCK) return;
        net::set_timeouts(cs, 5);

        auto reply = [&](const std::string& line) {
            std::string w = line + "\r\n";
            (void)::send(cs, w.data(), static_cast<int>(w.size()), net::SEND_FLAGS);
        };
        reply("220 Mouse Loopback FTP Ready");

        std::string rbuf;
        auto next_cmd = [&]() -> std::string {
            while (rbuf.find('\n') == std::string::npos) {
                char b[512];
                int n = ::recv(cs, b, sizeof(b), 0);
                if (n <= 0) return "";
                rbuf.append(b, static_cast<size_t>(n));
            }
            size_t nl = rbuf.find('\n');
            std::string line = rbuf.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            rbuf.erase(0, nl + 1);
            return line;
        };

        while (true) {
            std::string cmd = next_cmd();
            if (cmd.empty() || cmd.rfind("QUIT", 0) == 0) {
                reply("221 Bye");
                break;
            } else if (cmd.rfind("USER", 0) == 0) {
                reply("331 User OK, need password");
            } else if (cmd.rfind("PASS", 0) == 0) {
                reply("230 Login successful");
            } else if (cmd.rfind("TYPE", 0) == 0) {
                reply("200 Binary mode set");
            } else if (cmd.rfind("EPSV", 0) == 0) {
                reply("229 Entering Extended Passive Mode (|||" + std::to_string(data_port) + "|)");
            } else if (cmd.rfind("LIST", 0) == 0) {
                net::SocketHandle ds = ::accept(data_srv, nullptr, nullptr);
                reply("150 Opening ASCII directory listing");
                std::string list_txt =
                    "-rw-r--r-- 1 ftp ftp 1024 Jan 01 12:00 handbook.docx\r\n"
                    "-rw-r--r-- 1 ftp ftp 2048 Jan 01 12:01 spec.pdf\r\n";
                (void)::send(ds, list_txt.data(), static_cast<int>(list_txt.size()), net::SEND_FLAGS);
                net::close_socket(ds);
                reply("226 Directory send OK");
            } else if (cmd.rfind("RETR ", 0) == 0) {
                net::SocketHandle ds = ::accept(data_srv, nullptr, nullptr);
                reply("150 Opening BINARY data connection");
                const std::string& body = (cmd.find("handbook.docx") != std::string::npos) ? docx_payload : pdf_payload;
                (void)::send(ds, body.data(), static_cast<int>(body.size()), net::SEND_FLAGS);
                net::close_socket(ds);
                reply("226 Transfer complete");
            } else {
                reply("502 Not implemented");
            }
        }
        net::close_socket(cs);
    });

    std::string err;
    auto docs = IntranetCrawlers::crawl_ftp("ftp://intranet:secret@127.0.0.1:19421/", 10, err);
    ftp_server.join();
    net::close_socket(ctrl_srv);
    net::close_socket(data_srv);

    CHECK(docs.size() == 2, "FTP intranet crawler downloaded & parsed both .docx and compressed .pdf");
    CHECK(docs[0].title == "FTP Engineering Handbook" && docs[1].title == "FTP Spec PDF",
          "FTP crawler preserved titles & decompressed binary files in-memory");
    pass("Live Passive-Mode FTP Intranet Crawler (RFC 959/2428 EPSV + binary DOCX/PDF)");
}

void test_smb_unc_and_smb2_wire_negotiation() {
    IntranetCrawlers::SmbEndpoint ep1, ep2;
    CHECK(IntranetCrawlers::parse_smb_target("smb://alice:pw@fileserver:19445/engineering/specs", ep1) &&
          ep1.host == "fileserver" && ep1.share == "engineering" && ep1.subpath == "specs" && ep1.port == 19445,
          "Parsed smb:// URL with credentials, port, share & subpath");
    CHECK(IntranetCrawlers::parse_smb_target("\\\\corp-nas\\manuals\\2026", ep2) &&
          ep2.host == "corp-nas" && ep2.share == "manuals" && ep2.subpath == "2026",
          "Parsed Windows UNC \\\\server\\share\\subpath syntax");

    // Spin up a minimal loopback SMB2_NEGOTIATE responder (`\xFESMB`, Dialect 0x0311 = SMB 3.1.1)
    net::SocketHandle srv = ::socket(AF_INET, SOCK_STREAM, 0);
    net::set_reuseaddr(srv);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(19445);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    CHECK(::bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(srv, 2) == 0,
          "Bound loopback SMB2 responder");

    std::thread smb_srv([&]() {
        net::SocketHandle cs = ::accept(srv, nullptr, nullptr);
        if (cs == net::INVALID_SOCK) return;
        net::set_timeouts(cs, 3);
        uint8_t req[256]{};
        int n = ::recv(cs, reinterpret_cast<char*>(req), sizeof(req), 0);
        if (n >= 74 && req[4] == 0xFE && req[5] == 'S' && req[6] == 'M' && req[7] == 'B') {
            std::array<uint8_t, 132> resp{};
            resp[3] = 128;
            resp[4] = 0xFE; resp[5] = 'S'; resp[6] = 'M'; resp[7] = 'B';
            resp[8] = 64; // SMB2 header size
            resp[68] = 65; // NEGOTIATE response struct size
            resp[72] = 0x11; resp[73] = 0x03; // Negotiated Dialect = 0x0311 (SMB 3.1.1)
            (void)::send(cs, reinterpret_cast<const char*>(resp.data()), static_cast<int>(resp.size()), net::SEND_FLAGS);
        }
        net::close_socket(cs);
    });

    uint16_t dialect = 0;
    bool ok = IntranetCrawlers::probe_smb2_dialect("127.0.0.1", 19445, dialect);
    smb_srv.join();
    net::close_socket(srv);

    CHECK(ok && dialect == 0x0311, "Native TCP SMB2_NEGOTIATE handshake negotiated SMB 3.1.1 (0x0311)");
    pass("SMB / Windows UNC Intranet Share parser & native TCP SMB2 wire handshake");
}

void test_captain_and_3_mini_spiders_squad() {
    HttpServer mock_site;
    bool started = mock_site.start_background("127.0.0.1", 19580, [](const HttpRequest& req) {
        HttpResponse r;
        r.content_type = "text/html; charset=utf-8";
        if (req.path == "/robots.txt") {
            r.content_type = "text/plain";
            r.body = "User-agent: *\nAllow: /\n";
            return r;
        }
        if (req.path == "/hub") {
            r.body = "<html><head><title>Captain Hub Article</title></head><body>"
                     "Main distributed search hub page with unique architectural content for spider squad."
                     "<a href='/sub1'>Sub 1</a><a href='/sub2'>Sub 2</a>"
                     "<a href='/sub3'>Sub 3</a><a href='/sub4'>Sub 4</a>"
                     "</body></html>";
            return r;
        }
        std::string slug = req.path.substr(1);
        r.body = "<html><head><title>Mini Spider Page " + slug + "</title></head><body>"
                 "Distinct technical tutorial section " + slug + " explaining algorithm details for " + slug +
                 " with unique identifier token_" + slug + "_xyz.</body></html>";
        return r;
    });
    CHECK(started, "Started mock website on 19580 for Captain + 3 Mini-Spiders test");

    std::string tmp = "/tmp/mouse_squad_test";
    std::filesystem::remove_all(tmp);
    {
        MouseNode node("squad-test", "Squad Crawler", tmp);
        node.frontier().push_candidate("http://127.0.0.1:19580/hub", "hub seed", 0.95f, 0);
        node.start_spider(/*max_pages=*/5, /*num_captains=*/2, /*minis_per_captain=*/3);

        // Wait up to 6s for Captain + 3 Mini-Spiders to finish all 5 pages
        for (int i = 0; i < 60 && node.index().doc_count() < 5; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        node.stop_spider();

        CHECK(node.index().doc_count() == 5, "Captain + 3 Mini-Spiders crawled hub + 4 subpages");
        auto hits = node.index().search(TextProcessor::parse_query("token_sub3_xyz"));
        CHECK(!hits.empty(), "Batch Tokri flush made Mini-Spider crawled page searchable");
        CHECK(std::filesystem::exists(tmp + "/corpus.jsonl"), "Crawled pages exported to corpus.jsonl");
    }

    mock_site.stop();
    std::filesystem::remove_all(tmp);
    pass("Captain + 3 Mini-Spiders Squad Pool & 100-Page Batch Tokri Indexer");
}

void test_spider_modes_and_concurrent_zero_crash_stress() {
    auto test_http_call = [](uint16_t port,
                             const std::string& method,
                             const std::string& path,
                             const std::string& req_body,
                             std::string& resp_body) -> bool {
        net::ensure_init();
        net::SocketHandle s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s == net::INVALID_SOCK) return false;
        net::set_timeouts(s, 3);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
            net::close_socket(s);
            return false;
        }
        std::string wire = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" +
                           std::to_string(port) + "\r\nContent-Type: application/json\r\n" +
                           "Content-Length: " + std::to_string(req_body.size()) +
                           "\r\nConnection: close\r\n\r\n" + req_body;
        (void)::send(s, wire.data(), static_cast<int>(wire.size()), net::SEND_FLAGS);
        std::string raw;
        char buf[4096];
        while (true) {
            auto n = ::recv(s, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0) break;
            raw.append(buf, static_cast<size_t>(n));
        }
        net::close_socket(s);
        size_t pos = raw.find("\r\n\r\n");
        if (pos == std::string::npos || raw.rfind("HTTP/1.1 200", 0) != 0) return false;
        resp_body = raw.substr(pos + 4);
        return true;
    };

    // 1. Verify exact Spider Mode preset math: single_4 = 4 bots, multi_20 = 20 bots, multi_40 = 40 bots
    size_t c = 99, m = 99;
    std::string rmode;
    MouseNode::resolve_spider_mode("single_4", c, m, rmode);
    CHECK(c == 1 && m == 3 && (c * (1 + m)) == 4 && rmode == "single_4",
          "single_4 mode strictly resolves to 4 spider bots (1 Captain + 3 Mini)");

    MouseNode::resolve_spider_mode("multi_20", c, m, rmode);
    CHECK(c == 5 && m == 3 && (c * (1 + m)) == 20 && rmode == "multi_20",
          "multi_20 mode strictly resolves to 20 spider bots (5 Captains x 4)");

    MouseNode::resolve_spider_mode("multi_40", c, m, rmode);
    CHECK(c == 10 && m == 3 && (c * (1 + m)) == 40 && rmode == "multi_40",
          "multi_40 mode strictly resolves to 40 spider bots (10 Captains x 4)");

    // 2. Spin up mock multi-page HTTP origin + live MouseNode HTTP API for concurrent stress test
    HttpServer origin_srv;
    bool ok_origin = origin_srv.start_background("127.0.0.1", 19581, [](const HttpRequest& req) {
        HttpResponse r;
        r.content_type = "text/html; charset=utf-8";
        if (req.path == "/robots.txt") {
            r.content_type = "text/plain";
            r.body = "User-agent: *\nAllow: /\n";
            return r;
        }
        std::string slug = req.path.size() > 1 ? req.path.substr(1) : "root";
        std::ostringstream links;
        for (int i = 1; i <= 12; ++i) {
            links << "<a href='/stress_" << i << "'>Stress Link " << i << "</a> ";
        }
        r.body = "<html><head><title>Stress Article " + slug + "</title></head><body>"
                 "Concurrent spider stress document " + slug +
                 " validating thread-safe BMP mid-batch semantic search key_" + slug + "_ok. " +
                 links.str() + "</body></html>";
        return r;
    });
    CHECK(ok_origin, "Started concurrent stress origin server on 19581");

    std::string tmp = "/tmp/mouse_mode_stress_test";
    std::filesystem::remove_all(tmp);
    {
        MouseNode node("stress-node", "Concurrency Stress", tmp, "web");
        node.load_or_seed(SeedCorpus::alpha_docs());
        CHECK(node.start_http("127.0.0.1", 19582), "Started MouseNode HTTP server on 19582");

        // Test A: Launch Single-Thread Mode (`single_4` = strictly 4 bots) via HTTP API
        node.frontier().push_candidate("http://127.0.0.1:19581/single_seed", "single", 0.95f, 0);
        std::string body_start;
        bool ok_s = test_http_call(19582, "POST", "/api/spider/start",
                                   "{\"mode\":\"single_4\",\"max_pages\":4}", body_start);
        auto j_start = json::parse(body_start);
        CHECK(ok_s && j_start.get("spider_mode").as_string("") == "single_4" &&
              j_start.get("total_bot_pool").as_int(0) == 4 &&
              j_start.get("captains").as_int(0) == 1 &&
              j_start.get("minis_per_captain").as_int(0) == 3,
              "HTTP /api/spider/start with single_4 activates strictly 4 spider bots (1+3)");

        for (int i = 0; i < 45; ++i) {
            std::string st_body;
            CHECK(test_http_call(19582, "GET", "/api/spider/status", "", st_body),
                  "Polled /api/spider/status in single_4 mode");
            auto js = json::parse(st_body);
            int act = static_cast<int>(js.get("active_workers").as_int(0));
            CHECK(act <= 4, "Single-Thread 4-Bot mode never exceeds 4 active spider workers");
            if (!js.get("running").as_bool(false)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
        node.stop_spider();

        // Test B: Heavy Multi-Thread Crawl (`multi_20` = 20 spider bots) + 6 Concurrent HTTP Hammer Threads
        for (int s = 1; s <= 12; ++s) {
            node.frontier().push_candidate(
                "http://127.0.0.1:19581/multi_seed_" + std::to_string(s), "seed", 0.90f, 0);
        }
        std::string body_mt;
        bool ok_mt = test_http_call(19582, "POST", "/api/spider/start",
                                    "{\"mode\":\"multi_20\",\"max_pages\":14}", body_mt);
        auto j_mt = json::parse(body_mt);
        CHECK(ok_mt && j_mt.get("total_bot_pool").as_int(0) == 20,
              "HTTP /api/spider/start with multi_20 activates 20 spider bots (5x4)");

        std::atomic<int> ok_requests{0};
        std::atomic<int> bad_requests{0};
        std::vector<std::thread> hammer_threads;
        for (int tid = 0; tid < 6; ++tid) {
            hammer_threads.emplace_back([&, tid]() {
                for (int iter = 0; iter < 30; ++iter) {
                    int op = (tid + iter) % 6;
                    std::string out;
                    bool ok = false;
                    if (op == 0) {
                        // Unseen terms force mid-batch QAMA semantic fallback while docs_ is growing!
                        ok = test_http_call(19582, "GET",
                            "/api/search?q=zyx_unseen_semantic_probe&semantic=1&p2p=0", "", out);
                    } else if (op == 1) {
                        ok = test_http_call(19582, "GET",
                            "/api/search?q=concurrent+spider+stress&semantic=1&p2p=0", "", out);
                    } else if (op == 2) {
                        ok = test_http_call(19582, "GET", "/api/stats", "", out);
                    } else if (op == 3) {
                        ok = test_http_call(19582, "GET", "/api/spider/status", "", out);
                    } else if (op == 4) {
                        ok = test_http_call(19582, "GET", "/api/suggest?q=str", "", out);
                    } else {
                        ok = test_http_call(19582, "POST", "/api/curate",
                            "{\"doc_id\":1,\"boost_delta\":1}", out);
                    }
                    if (ok) ++ok_requests;
                    else ++bad_requests;
                }
            });
        }

        for (auto& ht : hammer_threads) ht.join();
        node.stop_spider();
        node.stop_http();

        CHECK(ok_requests.load() == 180 && bad_requests.load() == 0,
              "All 180 concurrent HTTP requests succeeded (0 errors) during active multi-squad batch crawl");
    }

    origin_srv.stop();
    std::filesystem::remove_all(tmp);
    pass("Selectable 4-Bot vs Multi-Thread Modes & 180-Request Concurrent Stress Proof");
}

void test_production_wal_persistent_frontier_ai_search_and_mcp() {
    auto raw_http = [](uint16_t port,
                       const std::string& method,
                       const std::string& path,
                       const std::string& bearer_key,
                       const std::string& req_body,
                       int& status_out,
                       std::string& resp_body) -> bool {
        net::ensure_init();
        net::SocketHandle s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s == net::INVALID_SOCK) return false;
        net::set_timeouts(s, 3);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        if (::connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
            net::close_socket(s);
            return false;
        }
        std::ostringstream wire;
        wire << method << " " << path << " HTTP/1.1\r\n"
             << "Host: 127.0.0.1:" << port << "\r\n"
             << "Content-Type: application/json\r\n";
        if (!bearer_key.empty()) wire << "Authorization: Bearer " << bearer_key << "\r\n";
        wire << "Content-Length: " << req_body.size() << "\r\n"
             << "Connection: close\r\n\r\n" << req_body;
        std::string ws = wire.str();
        (void)::send(s, ws.data(), static_cast<int>(ws.size()), net::SEND_FLAGS);
        std::string raw;
        char buf[4096];
        while (true) {
            auto n = ::recv(s, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0) break;
            raw.append(buf, static_cast<size_t>(n));
        }
        net::close_socket(s);
        size_t pos = raw.find("\r\n\r\n");
        if (pos == std::string::npos || raw.size() < 12) return false;
        status_out = std::stoi(raw.substr(9, 3));
        resp_body = raw.substr(pos + 4);
        return true;
    };

    std::string tmp = "/tmp/mouse_v1_prod_ai_test";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);

    // 1. Simulate power-cut WAL (`wal.jsonl` with 1 valid CRC32 doc + 1 half-written corrupt line)
    //    AND persistent Frontier (`frontier.mouse` with 3 waiting URLs)
    {
        Document crash_doc;
        crash_doc.url = "https://crash-test.org/power-cut-wal";
        crash_doc.host = "crash-test.org";
        crash_doc.title = "Power Cut WAL Recovery Proof";
        crash_doc.body = "Write ahead log with CRC32 checksum guarantees zero data loss on sudden power failure.";
        CHECK(WalJournal::append_document(tmp + "/wal.jsonl", crash_doc), "Wrote valid CRC32 WAL entry");

        // Append truncated corrupt tail simulating sudden power loss mid-write
        std::ofstream bad(tmp + "/wal.jsonl", std::ios::app | std::ios::binary);
        bad << "{\"crc32\":123456,\"payload\":\"{\\\"url\\\":\\\"https://broken\n";
    }
    {
        TresTreeFrontier f1;
        f1.push_candidate("https://queue.org/page1", "p1", 0.9f, 0);
        f1.push_candidate("https://queue.org/page2", "p2", 0.8f, 1);
        f1.push_candidate("https://queue.org/page3", "p3", 0.7f, 1);
        CHECK(f1.save_snapshot(tmp + "/frontier.mouse"), "Saved persistent frontier.mouse atomically");
    }

    // 2. Spin up mock `custom_own` VectorDB server on 19584
    HttpServer mock_vectordb;
    CHECK(mock_vectordb.start_background("127.0.0.1", 19584, [](const HttpRequest&) {
        HttpResponse r;
        r.body = "{\"hits\":[{\"url\":\"https://vectordb.custom/semantic-match\","
                 "\"title\":\"Custom VectorDB Semantic Passage\","
                 "\"content\":\"Paracetamol antipyretic dosage relieves fever and headache safely in adults.\","
                 "\"score\":0.97}]}";
        return r;
    }), "Started mock custom_own VectorDB server on 19584");

    {
        MouseNode node("prod-ai-node", "AI Search", tmp, "web");
        CHECK(node.load_or_seed(SeedCorpus::alpha_docs()), "Recovered node from CRC32 WAL on startup");
        CHECK(node.frontier().queued_count() == 3, "Restored all 3 waiting URLs from persistent frontier.mouse");

        auto wal_hits = node.index().search(TextProcessor::parse_query("CRC32 checksum power failure"));
        CHECK(!wal_hits.empty() && wal_hits[0].url == "https://crash-test.org/power-cut-wal",
              "Power-cut WAL document recovered & searchable while corrupt tail skipped");

        // Configure Hybrid `custom_own` VectorDB bridge
        AiEngineConfig cfg = node.ai_engine().get_config();
        cfg.vectordb_url = "http://127.0.0.1:19584/search";
        node.ai_engine().set_config(cfg);

        CHECK(node.start_http("127.0.0.1", 19585), "Started Mouse AI Search HTTP server on 19585");

        // 3. Test Hybrid RRF `/v1/search` (Mouse + custom_own VectorDB + Grounded Citations)
        int status = 0;
        std::string body;
        CHECK(raw_http(19585, "POST", "/v1/search", "",
                       "{\"query\":\"bukhaar fever medicine\",\"max_results\":4,\"include_answer\":true}",
                       status, body) && status == 200,
              "POST /v1/search returned 200 OK");
        auto js = json::parse(body);
        CHECK(js.get("vectordb_hybrid_active").as_bool(false) &&
              js.get("vectordb_hits_merged").as_int(0) == 1 &&
              js.get("answer").as_string("").find("[1]") != std::string::npos,
              "Hybrid RRF merged custom_own VectorDB hit & synthesized citation-grounded answer");

        // 4. Test VectorDB Chunk Sync Feed (`GET /v1/export/chunks`)
        CHECK(raw_http(19585, "GET", "/v1/export/chunks?since_id=0&limit=5", "", "", status, body) && status == 200,
              "GET /v1/export/chunks streamed clean chunks for VectorDB sync");
        CHECK(json::parse(body).get("chunks").as_array().size() >= 1,
              "Exported non-empty passage chunks");

        // 5. Test Startup API Key creation, Auth enforcement & MCP JSON-RPC 2.0 Server (`/mcp`)
        auto created_key = node.api_keys().create_key("TestStartupAI", 60, 1000);
        node.api_keys().set_require_auth(true);

        CHECK(raw_http(19585, "POST", "/v1/search", "", "{\"query\":\"pruning\"}", status, body) && status == 401,
              "Unauthenticated /v1/search rejected with 401 when API key auth enforced");

        CHECK(raw_http(19585, "POST", "/mcp", created_key.key,
                       "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
                       "\"params\":{\"name\":\"mouse_web_search\",\"arguments\":{\"query\":\"CRC32 power failure\"}}}",
                       status, body) && status == 200,
              "Authenticated MCP tools/call (mouse_web_search) succeeded with Bearer mse_live_ key");
        CHECK(body.find("AI Overview:") != std::string::npos &&
              body.find("crash-test.org") != std::string::npos,
              "MCP server returned grounded AI Overview & cited source URL");

        node.stop_http();
    }

    mock_vectordb.stop();
    std::filesystem::remove_all(tmp);
    pass("Production Atomic WAL, Persistent Frontier, Hybrid VectorDB RRF, Startup API Keys & MCP");
}

} // namespace

int main() {
    std::cout << "Running Mouse v1.0 C++20 Web & AI Search Engine Test Suite...\n";
    test_tokenizer_and_query_syntax();
    test_proof_bloom_summary();
    test_mrl_qama_2bit_embeddings();
    test_dga_difflogic_circuit();
    test_bmp_exactness_and_mmap();
    test_tres_and_polite_lambda_crawl();
    test_live_p2p_federation();
    test_robots_txt_and_sitemap();
    test_pdf_local_folder_and_wiki_oaipmh();
    test_simhash_pagerank_spellcheck_facets_and_images();
    test_gossip_autodiscovery_and_opensearch();
    test_compressed_flatedecode_pdf_and_docx_xlsx();
    test_live_ftp_intranet_crawler();
    test_smb_unc_and_smb2_wire_negotiation();
    test_captain_and_3_mini_spiders_squad();
    test_spider_modes_and_concurrent_zero_crash_stress();
    test_production_wal_persistent_frontier_ai_search_and_mcp();
    std::cout << "All " << g_passed << "/17 test suites PASSED! (Process RSS: "
              << MouseNode::read_process_rss_mb() << " MB)\n";
    return 0;
}
