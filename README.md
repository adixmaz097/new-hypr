# 🐭 Mouse v0.2 — Lightweight C++20 Decentralized P2P & Intranet Search Engine

**Mouse** (`mouse`) is a zero-dependency **C++20** peer-to-peer and private-intranet web search engine engineered to run in **~4.7–5.5 MB RAM** (compared to ~600 MB+ for legacy JVM + embedded Solr9/Jetty12 P2P search servers — **~125× lighter**).

It combines modern sparse/quantized information retrieval, autonomous polite web crawling, local file/PDF indexing, gossip P2P federation, and zero-MAC Boolean gate classification in a single cross-platform C++20 codebase (Linux, macOS, and Windows MinGW `ws2_32`).

---

## Research Foundations & Full YaCy Feature Parity in Mouse v0.2

| Module | File | Capabilities & Research Foundation |
|---|---|---|
| **Block-Max Pruning + Link-Graph PageRank + SimHash** | `include/mouse/bmp_index.hpp`, `tokenizer.hpp` | **BMP** (SIGIR 2024) + **SPLATE** sparse expansion + 12-iteration **Link-Graph PageRank** + 64-bit Charikar **SimHash** near-duplicate filtering + **Autocomplete** + Levenshtein **"Did you mean?"** spellcheck + Dynamic **Facets** + POSIX `mmap` v2 snapshots |
| **Nested 2-Bit Semantic Search** | `include/mouse/qama_mrl.hpp` | **MRL** (NeurIPS 2022, `32/64/128`-dim slices) + **QAMA** (CIKM 2025, EMA quartile thresholds, `Codebook_{2->3}` bit-packing, hardware `std::popcount` XOR distance — `32 B/doc`) |
| **Gossip P2P & Complementary Routing** | `include/mouse/p2p.hpp`, `bloom.hpp` | **MINERVA** (VLDB 2005) overlap-aware peer selection + **Proof** (IEEE WI'06) 512-bit Bloom wire compression + **Gossip Peer Auto-Discovery** + Federated Image Search + 1-click Intranet Mode |
| **Autonomous Spider + `robots.txt` + Politeness** | `include/mouse/crawler.hpp`, `node.hpp` | Multi-page background spider thread + RFC 9309 **`robots.txt`** (`Allow`/`Disallow`/`*`/`$`/`Crawl-delay`/`Sitemap`) + **`sitemap.xml`** + **TRES** Tree-Frontier + **PoliteBinaryLambdaCrawl** (SIGIR 2019) |
| **Native PDF, Local Folder & Archive Connectors** | `include/mouse/file_indexer.hpp` | Zero-dependency **PDF text extractor** (`BT/Tj/TJ/ET`) + Recursive **Local Folder Crawler** (`F:\...` / `/path/...`) + **MediaWiki XML** dump & **OAI-PMH** academic XML importers + RSS/Atom |
| **Image Search, OpenSearch, Proxy & Admin Lock** | `include/mouse/node.hpp`, `web/index.html` | Visual **Image Search** tab + W3C **`/opensearch.xml`** browser default search + **HTTP Proxy Auto-Indexer** (`--proxy-port`) + Optional **Admin Token** (`--admin-token` / `X-Mouse-Token`) |
| **Zero-MAC Spam & Intent Gates** | `include/mouse/dga_gate.hpp` | **Discrete Gate Architecture (DGA / DiffLogic)** — 16 continuous T-norm operators, analytical softmax backprop, 4-bit collapse (`48 B` spam circuit), 64-parallel `uint64_t` inference |

---

## Quick Start

### Linux / macOS / WSL

```bash
# Compile Mouse v0.2 + run all 11 C++20 test suites
make all test

# Start live 3-peer P2P + Gossip cluster (Web UI + API on http://0.0.0.0:8080)
./mouse --cluster --port 8080

# Or run a one-shot CLI query
./mouse --query "block max pruning sparse retrieval"
```

### Windows (PowerShell / CMD with MinGW-w64 `g++`)

```powershell
# Compile standalone Windows binary (zero external libraries — only Winsock2 ws2_32)
g++ -std=c++20 -O3 -mpopcnt -Iinclude src/main.cpp -lws2_32 -o mouse.exe

# Run all 11 automated tests on Windows
g++ -std=c++20 -O3 -mpopcnt -Iinclude tests/test_mouse.cpp -lws2_32 -o test_mouse.exe
.\test_mouse.exe

# Start Mouse v0.2 on http://localhost:8080
.\mouse.exe --cluster --port 8080
```

---

## Advanced Query Syntax & Browser Default Search

- **Operators:** `"exact phrase"`, `site:arxiv.org`, `lang:en` / `lang:hi` / `lang:code`, `filetype:pdf` / `filetype:md` / `filetype:wiki` / `filetype:oai`, `-casino`
- **Browser Default Search:** Open `http://localhost:8080` in Chrome, Edge, or Firefox — `/opensearch.xml` auto-registers **Mouse Search** with live address-bar suggestions (`/api/opensearch-suggest`).
