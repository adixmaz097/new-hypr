# 🐭 Mouse — Lightweight C++20 Decentralized P2P & Intranet Search Engine

**Mouse** (`mouse`) is a native **C++20** peer-to-peer and private-intranet web search engine engineered to run in **~5–50 MB RAM** (compared to ~600 MB+ for legacy JVM + embedded Solr P2P search servers).

It combines modern sparse/quantized information retrieval, optimal polite crawling, collaborative P2P routing, and zero-MAC Boolean gate classification in a single dependency-free C++20 codebase.

---

## Research Foundations Implemented in Mouse

| Module | File | Paper / Technique |
|---|---|---|
| **Block-Max Pruning + Sparse Expansion** | `include/mouse/bmp_index.hpp`, `tokenizer.hpp` | **BMP** (SIGIR 2024) + **SPLATE**-style weighted vocabulary expansion + POSIX `mmap` persistence |
| **Nested 2-Bit Semantic Search** | `include/mouse/qama_mrl.hpp` | **MRL** (NeurIPS 2022, `32/64/128`-dim slices) + **QAMA** (CIKM 2025, EMA quartile thresholds, `Codebook_{2->3}` bit-packing, hardware `std::popcount` XOR distance) |
| **P2P Complementary Routing** | `include/mouse/p2p.hpp` | **MINERVA** (VLDB 2005) local-first search & overlap-aware peer selection |
| **Bloom Summary Wire Compression** | `include/mouse/bloom.hpp` | **Proof** (IEEE WI'06) 512-bit Bloom summaries & precision estimation |
| **Focused Frontier + Optimal Politeness** | `include/mouse/crawler.hpp` | **TRES** online variance-reduction Tree-Frontier (`MAX` diversity knob) + **PoliteBinaryLambdaCrawl** (SIGIR 2019) provably optimal freshness rates $\rho_i^*$ |
| **Zero-MAC Spam & Intent Gates** | `include/mouse/dga_gate.hpp` | **Discrete Gate Architecture (DGA / DiffLogic)** — 16 continuous T-norm operators, analytical softmax backprop, 4-bit collapse, 64-parallel `uint64_t` inference |

---

## Quick Start (Linux / macOS / WSL)

```bash
# Compile Mouse + run full 7-part C++20 test suite
make all test

# Start live 3-peer P2P cluster (Web UI + JSON API on http://0.0.0.0:8080)
./mouse --cluster --port 8080

# Or run a one-shot CLI query
./mouse --query "block max pruning sparse retrieval"
```

### Cross-Platform CMake Build (Linux / macOS / Windows)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

---

## Advanced Query Syntax

Mouse supports YaCy-style search operators out of the box:
- `"block max"` — exact phrase match
- `site:arxiv.org` or `url:github.com` — domain/host filter
- `lang:en`, `lang:hi`, `lang:code` — automatic language filter (including Hinglish/Devanagari)
- `filetype:pdf`, `filetype:rss`, `filetype:md` — document format filter
- `-casino` — term exclusion
