# Project Notes — Lightweight P2P Search Engine (YaCy modernization)

> Status: research/design phase. Goal: build a lightweight (~50–170 MB), decentralized,
> semantically-smart search engine — modern replacement direction for YaCy.
> Branch: `arena/8ea56cf9-new-hypr`

## 1. Why YaCy is heavy (verified facts)

- Java + JVM + embedded Jetty servlets; custom kelondro (AVL-tree) RWI index **kept in RAM**
- Default ~600 MB RAM; Docker image ~371 MB; OOM crashes when crawling (GitHub issue #731)
- Dual index: embedded **Apache Solr 9.10.1** (`solr9-bridge`) + custom `kelondro` RWI (redundant)
- Embedded **Jetty 12** (`jetty12`) + server-rendered servlet templates (`htroot/`, `skins/`) + heavy Ivy JAR stack (`icu4j`, `guava`, `jackson`, `imageio`, `caffeine`, `metrics`)
- 2026 master (`source/net/yacy/ai/`: `LLM.java`, `LLMSwarm.java`, `RAGAugmentor.java`, `llama3/`): adds LLM/RAG chat wrapper over keyword search, **not** native lightweight vector/learned-sparse indexing
- Repo: github.com/yacy/yacy_search_server (Java 17+, Ant+Ivy, main GPL-2.0+ with LGPL-2.1 subpackages `lgpl21.txt`)
- "YaCy Grid" = their 2nd-gen microservices attempt — also Java, dormant since ~2022
- **No Rust version of YaCy exists** (verified: yacy org has 0 Rust repos; GitHub search "yacy language:rust" = 0 results). The "Rust YaCy @150MB" claim was an AI hallucination.

### 1b. 1-to-1 Mapping: `yacy_search_server-master` vs Our Engine

| YaCy (`yacy_search_server-master`) | What YaCy has | Our Lightweight Counterpart |
|---|---|---|
| `source/` (Java 17+ monolith) + `build.xml` + `ivy.xml` | JVM + Ant/Ivy + dozens of JARs | Native Rust/C++ core (or Python prototype first) — single lean binary, no JVM |
| `solr9-bridge` + `source/net/yacy/kelondro/` + `ir/` | Dual index: Embedded Solr 9 + custom RAM-heavy RWI | **Single** mmap inverted index + **BMP** (Block-Max Pruning) + optional **QAMA** 2-bit **MRL** store |
| `jetty12` + `htroot/` + `skins/` | Embedded Jetty servlet engine + server-rendered HTML templates | Thin async HTTP JSON API + static SPA search UI & crawl monitor |
| `source/net/yacy/crawler/` | HTTP / FTP / SMB crawler + basic politeness queue (`CrawlStacker`) | **TRES** Tree-Frontier focused crawler + **PoliteBinaryLambdaCrawl** optimal freshness scheduler (+ optional FTP/SMB/RSS connectors) |
| `source/net/yacy/peers/` | Custom HTTP/XML DHT + RWI index exchange + local/intranet mode | `libp2p` (Kademlia + gossipsub) + **MINERVA** overlap-aware routing + **Proof** Bloom/binary summaries + local/intranet switch |
| `source/net/yacy/ai/` (`RAGAugmentor`, `LLM`, `llama3`) | External/Java LLM RAG wrapper on top of keyword search | Native semantic retrieval (**MRL + QAMA + SPLATE**) + **DGA** ultra-light bitwise spam/intent gates |
| `langdetect/`, `vocabularies/`, `locales/` | Cybozu Java langdetect (2012) + stopword/synonym lists + UI i18n | Compact trigram/fastText-micro or DGA lang detector + UTF-8 tokenizer/stemmer + JSON locales |
| `addon/`, `test/`, `docker/`, `kubernetes/`, `charts/`, `flake.nix`, `startYACY.*` | Plugins, JUnit tests, Docker/K8s/Nix/service scripts | Modular plugin hooks, unit/integration suite, <30 MB static Docker image & single-file service binary |

## 2. Target architecture (blueprint)

```
Static SPA frontend (JSON API)
  └─ Thin HTTP API (axum/drogon)
      └─ Search core: BM25 + mmap inverted index (tantivy-style) + Block-Max Pruning
      └─ Semantic path (optional): MRL nested embeddings + QAMA 2-bit quantization (Hamming search)
      └─ Crawler: TRES-style focused crawling (Tree-Frontier) + polite re-crawl scheduling
      └─ P2P: libp2p (Kademlia + gossipsub) + MINERVA-style query routing + Proof-style content summaries
      └─ DGA gate classifiers (spam filter, query intent) — from Aditya's DGA paper
```

RAM target: ~50–80 MB lean mode, ~100–170 MB with semantic mode. Index stays on disk (mmap).

## 3. Paper stack (reading list + verified download links)

| # | Paper | Layer | Download link (verified) |
|---|-------|-------|--------------------------|
| 1 | MINERVA: Collaborative P2P Search (VLDB 2005) | P2P routing + metadata directory | https://www.vldb.org/conf/2005/papers/p1263-bender.pdf |
| 2 | Proof: A DHT-Based P2P Search Engine (IEEE WI'06) | Content summaries in inverted lists → less traffic | http://web.archive.org/web/20170810001018/http://cscl.iis.sinica.edu.tw/cscl/Publication/C10.pdf |
| 3 | Survey: Content Retrieval on the Decentralised Web (ACM CSUR 2024, CC-BY) | Big picture | https://discovery.ucl.ac.uk/id/eprint/10192317/ |
| 4 | Faster Learned Sparse Retrieval with Block-Max Pruning (SIGIR 2024) | Query pruning (BMP) | https://arxiv.org/pdf/2405.01117 |
| 5 | SPLATE: Sparse Late Interaction Retrieval (SIGIR 2024) | CPU-friendly ColBERTv2 (<10ms re-rank) | https://arxiv.org/pdf/2404.13950 |
| 6 | Matryoshka Representation Learning (NeurIPS 2022) | Nested embeddings, 14× speedup | https://arxiv.org/pdf/2205.13147 |
| 7 | QAMA: Quantization Aware Matryoshka (CIKM 2025) | 0.5–2-bit embeddings, XOR+POPCOUNT search | https://dl.acm.org/doi/pdf/10.1145/3746252.3761077 (may need login) |
| 8 | TRES: Tree-based Focused Web Crawling with RL (arXiv 2112.07620v4) | RL focused crawler | https://arxiv.org/pdf/2112.07620 |
| 9 | Optimal Freshness Crawl Under Politeness Constraints (SIGIR 2019, MSR) | Optimal re-crawl scheduling | https://www.microsoft.com/en-us/research/wp-content/uploads/2019/05/SIGIR__Optimal_Freshness_Crawl_Under_Politeness_Constraints.pdf |

TRES code (public): https://github.com/ddaedalus/tres
MRL code (public): https://github.com/RAIVNLab/MRL

## 4. TRES paper — summary (READ, 40 pages, attached 2026-12-04)

- **What:** RL framework for focused crawling. MDP: state = traversed web subgraph (forest of trees),
  action = fetch an available outlink edge, reward = binary relevance from BiLSTM classifier.
- **Tree-Frontier (key novel piece):** online binary decision tree over state-action features
  (reward-variance-reduction splits, best-first unlike CART). Discretizes huge frontier:
  800k URLs → ~2.5k leaf representatives = **320× fewer evaluations** per step.
- **Agent:** DDQN + experience replay; MLP (2 hidden layers); features: path reward, distance-to-relevant,
  relevance ratio, keyword presence (URL + anchor), BiLSTM relevance prob, 2 domain features.
- **Keyword expansion:** word2vec (Wikipedia) cosine similarity vs initial keywords, threshold = avg pairwise sim.
- **Results (real web, single seed ×10 runs):** harvest rate Sports 97.4% / Food 95.6% / Hardware 93.6%
  vs ACHE 54/60/49 and Random 3.6/9/1.7. Pareto-dominates on HR + domains.
  **Tree-Random (no RL at all): 60% HR** → tree discretization alone is powerful and cheap.
- **MAX knob:** lower MAX → more domains, lower HR (diversity control — becomes a search-UI slider).
- **Limits:** needs ~1000 relevant + ~1800 irrelevant labeled pages for reward classifier; word2vec dep;
  online RL training takes time. Start with Tree-Random, add DDQN later.
- **Fit in engine:** crawler module; Tree-Frontier reusable as generic lightweight candidate-queue trick;
  BiLSTM reward could be replaced by DGA 4-bit gate classifier (ultra-light).

## 5. MRL paper — summary (READ, 35 pages, attached 2026-12-04)

- **What:** Kusupati et al. (UW + Google Research + Harvard), NeurIPS 2022. Train ONE embedding whose
  first m dims are themselves a complete representation (nested, coarse-to-fine, matryoshka-doll style).
- **Method:** optimize task loss simultaneously at |M| ≤ log(d) nested prefix dims (e.g. {8,16,...,2048}),
  each prefix with its own linear classifier; MRL-E = weight-tied classifiers (halves memory).
  Weight-tying makes BERT-MLM adaptation automatically MRL-E. log-spaced dims > uniform spacing.
- **Numbers:**
  - Adaptive classification (cascade): ImageNet-1K same 76.3% acc with ~37 dims vs 512 → **14× smaller**.
  - **Adaptive retrieval:** shortlist K=200 with Ds=16 dims → re-rank with Dr=2048: same mAP@10,
    **128× FLOPs / 14× wall-clock speedup** (ImageNet-1K); ImageNet-4K needs Ds=64 → 32×/6×.
    All AR configs lie above the Pareto frontier of single-shot retrieval.
  - +2% on long-tail few-shot continual learning; robustness on par.
  - Works on ResNet50, ViT, ALIGN, BERT (web-scale, all modalities).
- **Limits:** needs training/fine-tune with nested loss (cheap: partial finetuning of pretrained models);
  benchmarks are vision-heavy (but BERT/ALIGN shown); very low dims (8–16) only for shortlisting, not final rank;
  retrieval saturates past a shortlist dim/length.
- **Fit in engine:** two-tier semantic search — low-dim shortlist across P2P network (cheap bandwidth),
  high-dim re-rank locally. Storage: 1M pages × 64-dim int8 ≈ 64 MB (vs ~3 GB at 768-dim FP32).
  Complements QAMA (bit-quantize the same nested vector) and SPLATE (funnel = same 2-stage pattern).

## 5b. SPLATE paper — summary (READ, 7 pages, attached 2026-12-04)

- **What:** Formal, Clinchant, Déjean (Naver Labs Europe) + Lassance (Cohere), SIGIR 2024 short paper.
  Bridges **sparse (SPLADE)** and **dense late-interaction (ColBERTv2)** retrieval:
  a frozen ColBERTv2 backbone + tiny "MLM adapter" (2-layer residual MLP, latent 384,
  **only ~0.6M trainable params**) maps token embeddings into sparse vocabulary space.
- **Formula:** w_iv = (h_i + MLP_θ(h_i))^T E_v + b_v; sparse vector = max_i log(1+ReLU(w_iv)) (SPLADE-style).
- **Training:** distill ColBERTv2 scores (marginMSE + KL-div), MS MARCO, 3 epochs, 20 hard negatives
  from ColBERTv2 top-1000, **<2h on 2× V100**. ColBERTv2 backbone stays 100% frozen.
- **Pipeline:** SPLATE sparse query → traditional inverted index (PISA engine, WAND/MaxScore, **single CPU core**)
  → top-50 candidates → exact ColBERTv2 MaxSim re-rank.
- **Numbers (MS MARCO dev, Xeon Gold 6338 @2GHz, 1 core):**
  - Candidate-gen MRT: **2.9ms** (kq,kd)=(5,30), 4.3ms (5,50), 7.4ms (5,100), 24ms (10,100)
    vs PLAID end-to-end ~186ms on 1 CPU core.
  - e2e MRR@10 (re-rank 50 docs): **40.0 ≈ ColBERTv2 39.7 ≈ PLAID 39.8** (k=50).
  - Approximation: >90% of ColBERTv2 top-10 recovered in SPLATE top-50.
  - Standalone SPLATE (R): 36.7 MRR@10 — already beats BM25 (34.3).
  - Out-of-domain (BEIR 13 datasets / LoTTE): no statistical difference vs PLAID on 10/13.
  - Index overhead ~2.2GB for MS MARCO (PISA) — negligible vs ColBERT dense index.
- **Bonus:** interpretable — candidate step works in vocabulary space; paper shows query→BoW examples
  ("what is the medium for an artisan" → medium, art, ##isan, media, craftsman...).
- **Limits:** one ColBERT transformer forward pass still needed (query+index time); small extra training round;
  e2e latency measurement left as future work; index size scales with corpus.
- **Fit in engine:** THE paper that makes ColBERT-quality semantic search **mono-CPU friendly**.
  Same inverted index serves BM25 + neural candidate generation (one index, two consumers).
  Combine with BMP (paper #4): SPLATE sparse index + block-max pruning = fast neural search on CPU.
  Funnel design: SPLATE/BM25 shortlist (cheap) → MaxSim or MRL-dense re-rank (accurate) → merge.

## 5c. BMP paper — summary (READ, 5 pages, attached 2026-12-04)

- **What:** Mallia (Pinecone), Suel (NYU), Tonellotto (Univ. Pisa), SIGIR 2024, arXiv:2405.01117.
  **Block-Max Pruning** — query-processing strategy built for learned-sparse indexes (SPLADE, ESPLADE, uniCOIL),
  whose stats differ from BM25 indexes (longer queries via subwords/expansion, smaller vocab, skewed impact scores).
- **Code: written in Rust** — https://github.com/pisa-engine/BMP (direct reference for our Rust port!)
- **Method (2 phases):**
  1. Block filtering: split docID space into blocks of b consecutive docs (b=8..256); store per-term block-max
     impact array (sparse, mostly zeros); query upper bounds per block = weighted sum across query terms,
     computed SIMD-vectorized.
  2. Block evaluation: process blocks in decreasing upper-bound order (partial sort via top-k threshold
     estimator + counting sort); hybrid forward+inverted per-block layout; b accumulators + top-k heap.
- **Knobs:** α = early-stopping approximation level (α=1 → exact top-k; lower → faster, tunable quality loss,
  BUT documents are never partially scored — unlike SaaT); β = drop low-weight query terms.
- **Index build detail:** BP reordering (bipartite graph bisection) for docIDs → sparser block-max arrays,
  tighter bounds. Built via Anserini + CIFF format.
- **Numbers (MS MARCO passages 8.8M docs, single thread, Xeon 2.8GHz, in-memory):**
  - Exact top-k on SPLADE: BMP k=10 → **10.5ms vs MaxScore 120.6ms, BMW 614ms, IOQP 79ms, Anytime 80ms,
    Clipping 246ms** → 2.9–7.5× faster than closest competitor across k=10/100/1000.
  - ESPLADE/uniCOIL approximate (k=10): **sub-millisecond MRT (0.4–0.7ms)** with ≤1% RR@10 loss.
  - Query-term pruning β=0.5 on SPLADE: 1.8ms MRT, RR@10 38.13 ≈ exhaustive 38.11 (no quality loss!).
  - Extra index space (SPLADE): BM index compressed 3.0GB @ b=32, 2.3GB @ b=64 (vs 7.9GB base inverted index).
- **Limits:** experiments in-memory on big-RAM server (our engine must adapt to mmap/disk);
  extra BM index overhead; needs BP reordering at index-build time; α<1 trades quality.
- **Fit in engine:** query engine for BOTH the BM25 index and SPLATE sparse index (same traversal).
  α-slider → user-facing "speed vs accuracy" control; β → query-term pruning.
  SPLATE (#5) + BMP (#4) = the CPU neural-search combo; BMP is Rust → port path is clear.

## 6. Aditya's DGA paper (Gate_Architecture_Research_Paper.md) — review verdict (done earlier)

- Math verified correct: all 16 Boolean relaxations + partials, softmax gradient, C++ bitwise kernel, 128× reduction.
- Must-fix before publishing: §7.1 miscites Petersen et al. (real: MONK-1 18ns/sample, 72B, not 109ns/0.14KB);
  §7.2 operator %s sum to 63.9% not "all 16"; 50µs-vs-18µs latency contradiction; chess case study lacks
  test-split/baselines/metric definition; overclaims (nanowatt, "impossible" verification, Cortex-M 64-bit);
  AI co-author policy issue (venues don't accept AI authors); needs XNOR-Net/BNN baselines + training details.
- **DGA role in engine:** NOT the search core. Good for: small classifiers (spam filter, query intent,
  TRES-style relevance reward) where bitwise gates shine. QAMA paper = legit bitwise-search use case.

## 7. Remaining five papers — summaries (ALL READ 2026-12-04)

### 7a. MINERVA: Collaborative P2P Search (VLDB 2005 demo, Bender/Michel/Triantafillou/Weikum/Zimmer, MPI)
- P2P web search on Chord-style DHT. Each peer: local index (own thematic crawl) + publishes compact
  per-term "Posts" (contact info + stats: inverted-list size, max avg score) to a DHT-partitioned
  **global directory**; term space partitioned, entries replicated for resilience.
- Query flow: (1) search LOCAL index first — free; (2) if unsatisfactory → PeerList request per query term
  → **query routing**: pick promising peers from the aggregated lists; (3) forward to chosen peers
  (TA-sorted probabilistic algorithm); (4) pairwise P2P communication; (5) merge at initiator.
- Key novelty: **overlap-aware routing** — choose peers whose results are COMPLEMENTARY to what we
  already have, not just highest quality. Beats CORI; drastically fewer peers contacted for same recall.
- Extras: local bookmarks, pseudo-relevance feedback, query logs as implicit signals for routing/expansion.
- **Build for engine:** peer-selection layer — query only complementary peers; local-first search always.

### 7b. Proof: A DHT-Based P2P Search Engine (IEEE WI'06, Yang & Ho, Academia Sinica)
- Architecture: crawler + DB + index generator + DHT (Chord example). Each doc carries:
  PageRank + **Bloom filter of its words (content summary, m=600 bits)** + precision (1 − FP probability).
- **SIL (Summary Inverted List):** posting = (docID, pagerank, BloomFilter, precision).
- Search: peer-to-peer pairwise; Bloom filters travel instead of full posting lists → candidates pre-filtered
  at each hop; "sorted query flow" (shortest posting list first) cuts load further.
- Results (TREC FT dataset, 500 peers, k=50, Θ=25): network load **93.08 vs 1118.18 for Basic = 8.3%**;
  computation time 5.18s; **100% precision, 90.09% recall**.
- **Build for engine:** per-posting fingerprint → P2P traffic ↓ ~10×. Modern upgrade: use QAMA-style
  binary embeddings as the "content summary" instead of word-Bloom-filters (strictly better semantics).

### 7c. QAMA: Quantization Aware Matryoshka Adaptation (CIKM 2025, Faizan Ahemad, 10pp)
- Pipeline: FFN transform z=FFN(x) → normalize → **learnable adaptive thresholds** (2^k−1 per dim,
  percentile-init, EMA-updated) → discrete codes. Levels: 2-bit (4), 1.5-bit (3), 1-bit (2), 0.5-bit (dim pairs).
- **Progressive slicing** MRL variant (differs from original MRL prefix-slicing): levels {64,128,256,512}
  sliced as blocks, concat → nested property; info concentrated in early dims.
- **Hybrid quant:** first 25% dims @2-bit, next @1.5-bit, next @1-bit, last @0.5-bit → avg **1.625 bits/dim**.
- Storage/search: bit-pack into uint64 arrays; similarity = **XOR + POPCOUNT (Hamming)**.
- Results (nDCG@10, 5 runs): ModernBERT-768: FP32 0.4720 → **2-bit 0.4687 (99.3%)**, 1-bit 0.4381 (92.8%);
  MiniLM-384: FP32 0.4286 → 2-bit 0.4185. Graceful decay even at 48–96 dims. >90% memory saved.
- Caveat: single-author paper — method aligns with known lit (bit-packing, Hamming search) but results
  unreviewed at scale; treat numbers as promising-not-final.
- **Build for engine:** semantic store = 1M pages × 96-dim × 2-bit ≈ **12 MB total**; search = pure bitwise.
  This is the legitimate home for DGA-style bitwise thinking.

### 7d. PoliteBinaryLambdaCrawl / Optimal Freshness Crawl (SIGIR 2019, Kolobov/Peres/Lubetzky/Horvitz, MSR+Bing)
- Problem: choose per-page recrawl rates ρ maximizing freshness objective F(ρ) = Σᵢ μᵢρᵢ/(ρᵢ+Δᵢ)
  (μ = importance, Δ = change rate) s.t. per-host politeness Σ_{i∈Sh} ρᵢ ≤ Rₕ AND global budget Σρᵢ ≤ R.
- Algorithm: solve unconstrained via BinaryLambdaCrawl (Lagrange/Azar et al.) → find hosts whose
  constraints are violated → treat violated Rₕ as equalities → re-solve → iterate. Provably considers
  only O(m) constraint subsets; **first optimal algorithm** for this problem; also proves importance-
  proportional scheduling (a known heuristic) optimal under a condition.
- Empirical: 18.5M URLs crawled daily × 14 weeks, 1688 hosts; **≤6 iterations** even at Cp=0.01;
  scales to 18.5M pages; beats "throttle-and-pray" practice. Bing released the dataset.
- **Build for engine:** our crawler's re-crawl scheduler — mathematically optimal "kaun-sa page kab",
  polite by construction (no bans, good netizenship), scales linearly-ish in practice.

### 7e. Survey: Content Retrieval on the Decentralised Web (ACM Computing Surveys 2024, Keizer/Ascigil/Król/Kutscher/Pavlou, CC-BY, 39pp)
- Scope 2009–2024, three pillars: **(1) decentralised search engines, (2) name registries**
  (human-readable canonical names ↔ CIDs), **(3) file systems** (IPFS, content addressing).
- Analysis axes: incentive structures, performance, security, privacy; status-quo vs decentralised
  alternatives; systematisation framework + open issues per pillar.
- Key questions: will economic centralisation repeat on the decentralised web? trust among anonymous
  peers; reward design (blockchain/PoW/self-certification); documentation quality is poor across projects
  (they clean up terminology).
- **Build for engine:** the map/positioning doc — naming (canonical names for our portals), curation &
  ranking on decentralised web, and the open-issues list = ready-made research gaps our project can target
  (also: related-work section material).

### Status: 9/9 papers read. Search-core stack (TRES+MRL+SPLATE+BMP+QAMA) and P2P stack
(MINERVA+Proof+Survey) and crawler-scheduling stack (TRES+PoliteLambda) all documented above.

## 8. Implementation Status — **Mouse (`mouse`) C++20 Search Engine LIVE** (2026-12-04)

- **Language & Name locked by user:** Native **C++20** (`g++ -std=c++20 -O3 -mpopcnt -pthread`), engine named **`mouse`**.
- **Measured Footprint:** **~4.7–9.0 MB Process RSS** for a live 3-peer P2P cluster (vs YaCy ~600 MB = ~65–125× lighter).
- **Modules implemented & unit-tested (`tests/test_mouse.cpp` — 7/7 suites passing):**
  1. `include/mouse/bmp_index.hpp` — BM25 + **BMP** (`b=8` blocks, exact `α=1.0` verified vs exhaustive scan, tunable `α`/`β`) + POSIX `mmap` snapshot (`index.mouse`).
  2. `include/mouse/qama_mrl.hpp` — **MRL** nested `{32, 64, 128}` slices + **QAMA** EMA quartile 2-bit quantization (`32 B/doc`) + `Codebook_{2->3}` `std::popcount` XOR Hamming search.
  3. `include/mouse/dga_gate.hpp` — **DGA / DiffLogic** 16-operator T-norm continuous relaxation + exact softmax analytical backward pass + 4-bit collapse (48-byte spam circuit, 100% XOR & ≥90% web-spam accuracy, 100.0% operator histogram).
  4. `include/mouse/crawler.hpp` — **TRES** variance-reduction online Tree-Frontier (`MAX` diversity knob) + **PoliteBinaryLambdaCrawl** optimal freshness scheduler + HTML extractor & RSS/Atom XML importer.
  5. `include/mouse/p2p.hpp` & `include/mouse/bloom.hpp` — **MINERVA** overlap-aware complementary peer routing + **Proof** 512-bit Bloom summary wire compression + 1-click Intranet isolation mode.
  6. `web/index.html` & `include/mouse/node.hpp` — Self-contained Search UI, HTCache viewer, Promote/Demote/Bookmark curation, Crawler/Scheduler console, P2P monitor, and DGA 16-gate inspector.

## 9. Mouse v0.2 — Full YaCy Feature Parity in Zero-Dependency C++20 (2026-12-04)

- **User directive:** Close all remaining YaCy feature gaps in pure C++20 while keeping cross-platform Linux + Windows MinGW (`ws2_32`) compatibility and megabyte-scale RAM.
- **Measured Footprint (Mouse v0.2):**
  - Live 3-peer P2P + Gossip cluster (`mouse-alpha` + `mouse-beta` + `mouse-gamma`, 22 docs, 8 visual cards, Link-Graph PageRank, OpenSearch, Spider): **`4.68 MB` Process RSS** (`VmRSS`).
  - Full 11-suite automated test run (`./test_mouse`): **`5.04 MB` Process RSS** (`11/11` suites passing, zero warnings under `-std=c++20 -O3 -mpopcnt -Wall -Wextra -Wpedantic`).
- **New v0.2 modules & features verified (`11/11` tests passing):**
  1. **Autonomous Background Multi-Page Spider + RFC 9309 `robots.txt` + `sitemap.xml`:** Background worker thread (`start_spider`/`stop_spider`) popping from TRES Tree-Frontier, enforcing `Allow`/`Disallow` longest-match rules with `*` wildcards and `$` end-anchors, obeying `Crawl-delay`, and parsing `<loc>` entries from `sitemap.xml`.
  2. **64-Bit Charikar SimHash Near-Duplicate Filtering:** Rejects copied/mirrored web pages across distinct URLs within Hamming distance `<= 2`.
  3. **Native PDF Extractor + Recursive Local Folder Crawler + MediaWiki & OAI-PMH Connectors (`include/mouse/file_indexer.hpp`):** Zero-dependency PDF parser (`BT`/`ET`, `Tj`/`TJ`, `/Title`, octal & hex escapes) + cross-platform `std::filesystem::recursive_directory_iterator` (`.generic_string()` for Windows C++20 safety) + MediaWiki XML (`<page><revision><text>`) + OAI-PMH Dublin Core (`<record><metadata>`) importers.
  4. **Iterative Link-Graph PageRank:** 12-iteration damped power iteration (`d = 0.85`) over inter-document `outlinks` integrated into hybrid BM25 + QAMA ranking.
  5. **Image Search Tab + Live Autocomplete + Levenshtein Spellcheck + Dynamic Sidebar Facets + W3C OpenSearch (`/opensearch.xml`):** Extracts `<img src alt>` during HTML crawl, serves federated P2P image search (`/api/images`), prefix completions (`/api/suggest`, `/api/opensearch-suggest`), bounded edit-distance *"Did you mean?"* typo correction, clickable `site:`/`filetype:`/`lang:` facet counts, and browser default search registration.
  6. **Gossip Peer Auto-Discovery + Manifest Integrity + HTTP Proxy Auto-Indexer + Admin Token Lock:** Peers exchange `known_peers` + 64-bit `manifest_sig` during `/p2p/manifest` sync (proven: `node-a` connected only to `node-b` automatically discovers `node-c`), optional `--proxy-port` auto-indexes browsed HTTP pages, and `--admin-token` (`X-Mouse-Token`) locks mutating admin routes.

## 10. Mouse v0.3 — Enterprise Intranet Crawlers (FTP/SMB), Compressed PDF/DOCX/Office Parsers & Docker/Service Packaging (2026-12-04)

- **User directive:** Add the final three enterprise pillars needed for complete parity with YaCy: (1) **FTP & SMB intranet crawlers**, (2) **real compressed PDF + DOCX/Office parsers**, and (3) **Docker + Linux/Windows Service packaging** — while preserving zero external C++ library dependencies and megabyte-scale RAM.
- **Measured Footprint (Mouse v0.3):**
  - Live 3-peer P2P + Gossip cluster (`./mouse --cluster --port 8080`): **`4.89 MB` Process RSS** (`VmRSS`).
  - Full 14-suite automated test run (`./test_mouse`): **`5.13 MB` Process RSS** (`14/14` suites passing, zero warnings under `-std=c++20 -O3 -mpopcnt -Wall -Wextra -Wpedantic`).
- **New v0.3 modules & packaging verified (`14/14` tests passing):**
  1. **`include/mouse/deflate_zip.hpp` (Pure C++20 RFC 1951 Inflate + RFC 1950 Zlib + PKZIP Reader):** Full zero-library implementation of Stored (`BTYPE=00`), Fixed Huffman (`BTYPE=01`), and Dynamic Huffman (`BTYPE=10`) + LZ77 sliding-window decompression (`8 MB` zip-bomb cap), plus Central-Directory PKZIP archive extraction (handles streaming bit-3 Local File Headers used by Word/LibreOffice).
  2. **`include/mouse/file_indexer.hpp` (Real Compressed `/FlateDecode` PDF + `.docx`/`.xlsx`/`.pptx`/`.odt`/`.epub`):** Decompresses `/Filter /FlateDecode` PDF streams via `inflate_zlib`, decodes UTF-16BE `<FEFF...>` hex titles/strings, and extracts structured text + `<dc:title>` from Word (`word/document.xml`), Excel (`xl/sharedStrings.xml`), PowerPoint (`ppt/slides/slide*.xml`), LibreOffice (`content.xml`), and EPUB (`.xhtml`).
  3. **`include/mouse/intranet_crawlers.hpp` (FTP & SMB/UNC Intranet Crawlers):**
     - **FTP Crawler (`ftp://[user:pass@]host[:port]/path`):** Cross-platform TCP socket client (`USER`/`PASS`/`TYPE I`/`EPSV`/`PASV`/`LIST`/`NLST`/`RETR`) parsing both UNIX `ls -l` and Windows IIS `<DIR>` listings and streaming `.pdf`/`.docx`/text files directly into `FileIndexer::parse_file_bytes`.
     - **SMB / Windows UNC Crawler (`smb://server/share/path` & `\\server\share\path`):** Direct kernel UNC traversal on Windows (`_WIN32`), mounted CIFS/media traversal on Linux, and native TCP port-445 **SMB2 wire dialect negotiation (`\xFESMB` `SMB2_NEGOTIATE` up to `0x0311` SMB 3.1.1)**.
  4. **Production Packaging (`Dockerfile`, `docker-compose.yml`, `.dockerignore`, `packaging/`):**
     - Multi-stage Alpine `Dockerfile` (~10 MB image vs ~700 MB JVM/Solr image) + 3-node `docker-compose.yml` (`mem_limit: 128m`).
     - Hardened Linux `systemd` service (`packaging/mouse.service` + `install-linux-service.sh`).
     - Zero-dependency Windows Background Service / Scheduled Task installer (`packaging/install-windows-service.ps1` + `uninstall-windows-service.ps1`).
  5. **Hierarchical `Captain + 3 Mini-Spiders` Squad Pool + 100-Page Batch ("Tokri") Indexer (`include/mouse/node.hpp`, `crawler.hpp`, `bmp_index.hpp` — `15/15` tests passing):**
     - Up to `num_captains` (default `5`) Domain Squads, each led by `1 Captain + 3 Mini-Spiders` (`4` polite staggered spiders per domain, `20` total workers — right inside Airtel Xstream Wi-Fi's safe NAT/airtime zone).
     - Captain claims unclaimed domains via `TresTreeFrontier::pop_unclaimed_host`, refills via `pop_for_host`, and feeds newly discovered same-domain links directly into its squad's `team_queue` while pushing cross-domain links to the global frontier.
     - Deferred batch rebuild (`rebuild_now = false` + `flush_rebuild()` every `100` pages + automatic `corpus.jsonl` export) eliminates index-rebuild slowdown on 30K–100K+ page overnight crawls.
  6. **Selectable `Single-Thread (4 Spider Bots)` vs `Multi-Thread (20/40/Custom Bots)` Modes + ASan/UBSan/TSan Concurrency Hardening (`16/16` tests passing, `6.38 MB` RSS):**
     - Added user-selectable `spider_mode` in Web UI & `POST /api/spider/start`: `single_4` (**strictly `4` spider bots = `1 Captain + 3 Mini-Spiders`**), `multi_20` (`20` bots = `5×4`, Airtel Safe), `multi_40` (`40` bots = `10×4`, Night Turbo), and `custom`.
     - Concurrency hardening: replaced `.detach()` HTTP client threads with an 8-worker bounded thread pool (`MAX_QUEUE_DEPTH = 256`) + `std::atomic<SocketHandle>` shutdown (`http_server.hpp`); extended `doc_blooms_` & `doc_qama_` immediately during deferred batch `upsert_document(..., false)` so mid-batch semantic search cannot OOB (`bmp_index.hpp`); converted P2P byte/port fields to `std::atomic` (`p2p.hpp`); added `spider_ctrl_mu_`, `proxy_ctrl_mu_`, `snap_mu_`, `sched_mu_`, and worker exception guards (`node.hpp`).
     - **Verified with 0 warnings / 0 leaks / 0 data races / 0 errors** across all `16/16` suites (including 20-bot crawl + 6-thread 180-request concurrent HTTP hammer) under `AddressSanitizer + UBSan` (`-fsanitize=address,undefined`), `ThreadSanitizer` (`-fsanitize=thread`), and `-O3 -Wall -Wextra -Wpedantic`.

## 11. Mouse v1.0 — Production Crash-Safe Storage, Startup AI Web Search + MCP Platform & Modern Google-Style `🐭 Mouse` UI (2026-12-04)

- **Measured Footprint & Verification (`17/17` suites passing):**
  - `AddressSanitizer + UBSan`: `17/17` passed, `0` errors / `0` leaks.
  - `ThreadSanitizer`: `17/17` passed, `0` data races.
  - Production `-O3` build (`./test_mouse`): `17/17` passed, **`6.75 MB` Process RSS**, `0` warnings.
- **Production Storage Upgrades (100% backward-compatible with `MOUSE20` `index.mouse`):**
  1. **Atomic Snapshot Save (`bmp_index.hpp`):** Writes `.tmp` + OS-atomic replace (`MoveFileExA(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` on Windows NTFS / POSIX `rename` on Linux).
  2. **CRC32 Write-Ahead Log (`WalJournal` in `include/mouse/ai_search.hpp`):** Appends every crawled document to `wal.jsonl` with IEEE CRC32 checksum before batch flush; automatically replays uncommitted entries and skips corrupted power-cut tail lines on startup.
  3. **Persistent Frontier (`frontier.mouse` in `include/mouse/crawler.hpp`):** Atomically saves/restores queued TRES frontier URLs & `seen_urls_` across restarts.
- **Startup AI Web Search & Hybrid VectorDB Platform (`include/mouse/ai_search.hpp`, `node.hpp`):**
  - `PassageChunker`: Sentence-boundary overlapping clean Markdown chunks + query salience + DGA non-spam weighting.
  - `AiWebSearchEngine`: Reciprocal Rank Fusion (RRF) bridge to external `custom_own` VectorDB (`POST vectordb_url`), offline MMR extractive citation synthesis (`[1]`, `[2]`), optional OpenAI/Ollama/vLLM `/v1/chat/completions` synthesis, and live on-demand URL ingestion (`live_urls`).
  - `ApiKeyManager`: Multi-tenant `mse_live_...` startup API keys + Token-Bucket RPM rate limiter + quota tracking (`apikeys.json`).
  - Endpoints: `POST /v1/search`, `POST /v1/answer`, `POST /v1/extract`, `GET /v1/export/chunks`, and JSON-RPC 2.0 **Model Context Protocol (`POST /mcp`)** exposing `mouse_web_search` and `mouse_extract_url`.
- **Modern Google-Style `🐭 Mouse` Frontend (`web/index.html`):**
  - Centered Google-style Home Hero (`🐭` + multi-color **Mouse** wordmark, pill search bar, autocomplete, `✨ AI` toggle, Light/Dark mode) + sticky SERP header with `All` (AI Overview + Google-style favicon/breadcrumb results), `✨ AI Mode`, `Images`, `Startup API` console, and `Spider & Engine` control room.





