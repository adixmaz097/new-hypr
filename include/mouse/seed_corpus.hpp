#pragma once

#include "mouse/types.hpp"

#include <string>
#include <utility>
#include <vector>

namespace mouse {

class SeedCorpus {
public:
    static Document make_doc(std::string url, std::string title, std::string body,
                             float importance = 1.2f, float change_rate = 0.25f) {
        Document d;
        d.url = std::move(url);
        d.title = std::move(title);
        d.body = std::move(body);
        d.importance = importance;
        d.change_rate = change_rate;
        return d;
    }

    // Peer Alpha: Decentralized Web, P2P Networks, YaCy Architecture, Hinglish Docs + Adversarial Spam
    static std::vector<Document> alpha_docs() {
        return {
            make_doc("https://mouse-search.org/docs/overview",
                     "Mouse Search Engine — Lightweight C++20 Decentralized P2P Web Search",
                     "Mouse is a native C++20 peer-to-peer and intranet search engine designed to run in under 50 MB RAM on laptops, VPS instances, and Raspberry Pi edge nodes. It replaces heavy JVM and embedded Solr stacks with a single memory-mapped Block-Max Pruning index, QAMA 2-bit Matryoshka semantic vectors, MINERVA overlap-aware P2P routing, Proof Bloom summaries, and Discrete Gate Architecture spam gates.",
                     2.4f, 0.45f),
            make_doc("https://vldb.org/conf/2005/papers/p1263-bender.pdf",
                     "MINERVA: Collaborative P2P Search with Overlap-Aware Query Routing (VLDB 2005)",
                     "MINERVA organizes autonomous P2P search peers over a Chord-style distributed directory. Each peer crawls its own thematic slice of the web and publishes compact per-term Posts containing document frequencies and impact statistics. During query routing, MINERVA selects peers whose Bloom content summaries are complementary rather than redundant, outperforming CORI while contacting far fewer peers.",
                     2.1f, 0.10f),
            make_doc("https://sinica.edu.tw/cscl/Publication/C10.pdf",
                     "Proof: A DHT-Based Peer-to-Peer Search Engine Using Summary Inverted Lists",
                     "Proof attaches a compact Bloom filter content summary and PageRank prior to postings in Summary Inverted Lists. By pre-filtering multi-keyword queries with Bloom filters and sorted query flow from shortest posting list to longest, Proof cuts P2P network bandwidth to 8.3 percent of naive posting list transmission while preserving 100 percent precision and over 90 percent recall.",
                     2.0f, 0.10f),
            make_doc("https://discovery.ucl.ac.uk/id/eprint/10192317/3649132.pdf",
                     "Survey on Content Retrieval on the Decentralised Web (ACM Computing Surveys 2024)",
                     "Comprehensive survey covering decentralized search engines, decentralized name registries, and content-addressed file systems such as IPFS from 2009 to 2024. Analyzes peer incentives, Sybil resistance, query privacy, index curation, and whether economic centralization risks repeating on peer-to-peer networks.",
                     1.9f, 0.15f),
            make_doc("https://yacy.net/architecture/comparison",
                     "Why Legacy Java P2P Search Servers Consume 600 MB RAM — Dual Solr and RWI Analysis",
                     "YaCy pioneered open-source peer-to-peer search in 2003 using GPL Java servlets, Jetty 12, embedded Apache Solr 9, and custom kelondro Reverse Word Index trees in heap memory. Modern C++20 architectures eliminate JVM heap bloat by storing a single unified inverted index on disk via POSIX mmap and serving a lightweight JSON API.",
                     1.8f, 0.30f),
            make_doc("https://mouse-search.org/intranet/enterprise-guide",
                     "Running Mouse in Private Intranet Mode for Offline Teams and Local Archives",
                     "Flipping Mouse into Intranet Mode disables all external P2P gossip and peer routing, turning the binary into a zero-leakage local search appliance for company wikis, RSS feeds, Markdown notes, and engineering documentation with sub-millisecond query latency.",
                     1.6f, 0.35f),
            make_doc("https://mouse-search.org/hi/bharat-search-guide",
                     "Mouse Search Engine Kya Hai — Halka Aur Tez P2P Web Search Guide",
                     "Mouse ek naya lightweight C++20 search engine hai jo bina bhaari server ke aam computer aur Raspberry Pi par chalta hai. Isme local intranet search aur peer-to-peer network dono hain, aur DGA logic gate spam filter kharab pages ko turant rokta hai.",
                     1.7f, 0.40f),
            make_doc("https://open-feeds.org/tech-news.rss",
                     "Decentralized Web Weekly RSS Feed — Open Protocols, RSS, OAI-PMH, and Federation",
                     "Open standards like RSS 2.0, Atom XML, OAI-PMH library harvesting, and MediaWiki APIs allow lightweight search engines to ingest structured updates cleanly without scraping heavy client-side scripts.",
                     1.4f, 0.85f),
            // Realistic adversarial web-spam documents caught by Aditya's DGA 4-bit Boolean circuit!
            make_doc("http://mega-bonus-spin-777888-promo.xyz/win-now",
                     "FREE MONEY CASINO JACKPOT 100% GUARANTEED WINNER CLICK HERE NOW!!!",
                     "CLICK HERE NOW!!! FREE MONEY CASINO JACKPOT BONUS SPIN 100% GUARANTEED WINNER! DOUBLE YOUR CRYPTO GIVEAWAY INSTANT LOAN MIRACLE CURE BUY CHEAP SEO BACKLINK CASINO WINNER$$$!!!",
                     0.2f, 0.90f),
            make_doc("http://cheap-seo-promo-999111.top/fast-cash",
                     "100% GUARANTEED CRYPTO GIVEAWAY FREE MONEY INSTANT LOAN BONUS!!!",
                     "WINNER WINNER CLICK HERE NOW! BUY CHEAP SEO BACKLINK DOUBLE YOUR FREE MONEY CASINO BONUS SPIN 100% GUARANTEED$$$ MIRACLE CURE!!!",
                     0.1f, 0.80f)
        };
    }

    // Peer Beta: Native C++20 Systems, SIMD Popcount, Memory-Mapped Storage, Edge Hardware
    static std::vector<Document> beta_docs() {
        return {
            make_doc("https://cppreference.com/w/cpp/numeric/popcount",
                     "C++20 std::popcount and Hardware Bitwise SIMD Acceleration on x86 AVX2 and ARM",
                     "The C++20 bit header provides std::popcount, compiling directly to single-cycle POPCNT instructions on x86-64 and CNT on ARM64. Bit-packed binary and 2-bit quantized vectors compute Hamming and L1 distances across 128 dimensions in just six 64-bit XOR and POPCOUNT operations with zero floating-point arithmetic.",
                     2.2f, 0.12f),
            make_doc("https://kernel.org/doc/mmap-inverted-index.html",
                     "Zero-Copy Inverted Indexes with POSIX mmap and OS Page Cache Management",
                     "Memory-mapped index files keep gigabytes of posting lists and block-max tables on SSD while letting the Linux kernel cache only hot 4 KB pages in RAM. Process RSS stays tiny at 10 to 50 MB without custom garbage collection pauses or OutOfMemoryError crashes.",
                     2.1f, 0.18f),
            make_doc("https://mouse-search.org/systems/dga-zero-mac-circuit",
                     "Discrete Gate Architecture (DGA / DiffLogic) — 4-Bit Boolean Circuits in C++20",
                     "Discrete Gate Architecture replaces dense floating-point matrix multiplications with 2-input Boolean gates trained via continuous T-norm relaxation and softmax backpropagation. After argmax discretization, each gate occupies 4 bits and evaluates 64 samples simultaneously inside a single uint64_t CPU register.",
                     2.3f, 0.25f),
            make_doc("https://raspberrypi-edge.org/benchmarks/search-appliances",
                     "Benchmarking Native C++20 vs JVM Search Servers on 1 GB RAM Edge SBCs",
                     "On low-power single-board computers like Raspberry Pi 4 and NanoPi, native C++20 binaries start in 8 milliseconds and idle under 15 MB RSS, whereas JVM servlet containers require hundreds of megabytes before indexing a single web page.",
                     1.8f, 0.30f),
            make_doc("https://systems-journal.org/network/nonblocking-http-p2p",
                     "Compact Binary and JSON Framing for Low-Latency Peer-to-Peer Search Federation",
                     "Lightweight TCP socket framing with bounded timeouts, connection pooling, and compact Bloom filter headers enables sub-millisecond local cluster federation and resilient wide-area peer discovery.",
                     1.6f, 0.22f),
            make_doc("https://mouse-search.org/systems/storage-warc-zstd.md",
                     "Compressed Document Snapshots (HTCache) for Offline Reading and Snippet Generation",
                     "Storing clean parsed text snapshots alongside compact metadata provides instant offline cache viewing and query-biased snippet highlighting without redundant dual-database storage.",
                     1.5f, 0.28f)
        };
    }

    // Peer Gamma: Modern IR & Neural Retrieval Research Papers (BMP, SPLATE, MRL, QAMA, TRES, PoliteCrawl)
    static std::vector<Document> gamma_docs() {
        return {
            make_doc("https://arxiv.org/pdf/2405.01117.pdf",
                     "Faster Learned Sparse Retrieval with Block-Max Pruning (BMP, SIGIR 2024)",
                     "Mallia, Suel, and Tonellotto partition document IDs into small blocks and precompute per-term block-max impact upper bounds. Evaluating blocks in decreasing upper-bound order with early-stopping knob alpha and query-term pruning knob beta achieves 10.5 ms exact SPLADE retrieval and 0.4 ms approximate retrieval on a single CPU thread.",
                     2.5f, 0.10f),
            make_doc("https://arxiv.org/pdf/2404.13950.pdf",
                     "SPLATE: Sparse Late Interaction Retrieval — CPU-Friendly ColBERTv2 Adapter (SIGIR 2024)",
                     "SPLATE attaches a lightweight residual MLP adapter onto frozen ColBERTv2 token embeddings to project late-interaction representations into sparse vocabulary weights, enabling candidate generation in 2.9 milliseconds on a single CPU core over standard inverted indexes.",
                     2.3f, 0.10f),
            make_doc("https://arxiv.org/pdf/2205.13147.pdf",
                     "Matryoshka Representation Learning (MRL, NeurIPS 2022) — Nested Coarse-to-Fine Vectors",
                     "Kusupati et al. train a single embedding vector whose nested prefixes of 16, 32, 64, 128, and full dimensions are each independently expressive. Search engines can transmit tiny 32-dim prefixes across P2P links for shortlisting and refine locally with 128-dim prefixes for up to 14x wall-clock speedup.",
                     2.4f, 0.10f),
            make_doc("https://dl.acm.org/doi/pdf/10.1145/3746252.3761077",
                     "QAMA: Quantization Aware Matryoshka Adaptation with 2-Bit Hamming Search (CIKM 2025)",
                     "QAMA combines progressive Matryoshka dimension nesting with EMA-adapted percentile thresholds for 2-bit, 1.5-bit, and 1-bit quantization. Using thermometer codebook 2-to-3 bit-packing into uint64 arrays, 2-bit embeddings retain 98 to 99 percent of FP32 nDCG@10 while shrinking 1 million semantic vectors to roughly 12 to 32 MB.",
                     2.3f, 0.12f),
            make_doc("https://arxiv.org/pdf/2112.07620.pdf",
                     "TRES: Tree-Based Focused Web Crawling with Reinforcement Learning",
                     "TRES models focused web crawling as a Markov Decision Process and introduces an online variance-reduction binary decision tree (Tree-Frontier) that compresses 800,000 frontier URLs into 2,500 leaf representatives, reaching 93 to 97 percent real-web harvest rates with tunable domain diversity via the MAX knob.",
                     2.2f, 0.15f),
            make_doc("https://microsoft.com/research/PoliteBinaryLambdaCrawl.pdf",
                     "Optimal Freshness Crawl Under Politeness Constraints (PoliteBinaryLambdaCrawl, SIGIR 2019)",
                     "Kolobov, Peres, Lubetzky, and Horvitz present the first provably optimal page recrawl rate scheduler under per-host politeness caps and a global crawler budget. Iteratively saturating violated host constraints via BinaryLambdaCrawl converges in at most 6 iterations on 18.5 million Bing URLs.",
                     2.2f, 0.14f)
        };
    }

    static std::vector<std::tuple<std::string, std::string, float, uint32_t>> initial_frontier_urls() {
        return {
            {"https://arxiv.org/abs/2405.01117", "Block-Max Pruning sparse retrieval paper", 0.92f, 1},
            {"https://arxiv.org/abs/2404.13950", "SPLATE sparse ColBERT CPU retrieval", 0.90f, 1},
            {"https://arxiv.org/abs/2205.13147", "Matryoshka nested representation learning", 0.89f, 1},
            {"https://github.com/pisa-engine/BMP", "BMP reference implementation repository", 0.86f, 1},
            {"https://github.com/ddaedalus/tres", "TRES focused web crawler code", 0.84f, 1},
            {"https://vldb.org/conf/2005/p1263", "MINERVA collaborative P2P search", 0.82f, 2},
            {"https://cppreference.com/w/cpp/20", "C++20 standard library features", 0.76f, 2},
            {"https://kernel.org/doc/html/latest/admin-guide/mm", "Linux virtual memory mmap page cache", 0.72f, 2},
            {"https://example.org/random/weather-report", "Weekly local weather forecast", 0.18f, 3},
            {"https://example.org/sports/match-highlights", "Football weekend scoreboard", 0.14f, 3},
            {"https://blog.cooking-notes.net/pasta-recipe", "Homemade garlic pasta recipe", 0.11f, 3},
            {"http://spam-casino-777999.xyz/free-bonus", "FREE CASINO BONUS CLICK NOW", 0.04f, 4}
        };
    }
};

} // namespace mouse
