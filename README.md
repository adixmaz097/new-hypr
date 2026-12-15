# 🐭 Mouse v0.3 — Lightweight C++20 Decentralized P2P & Enterprise Intranet Search Engine

**Mouse** (`mouse`) is a zero-dependency **C++20** peer-to-peer and enterprise-intranet web search engine engineered to run in **~4.9–5.5 MB RAM** (compared to ~600 MB+ for legacy JVM + embedded Solr9/Jetty12 P2P search servers — **~120× lighter**).

It combines modern sparse/quantized information retrieval, autonomous polite web crawling, **FTP & SMB/UNC intranet crawlers**, **compressed PDF (`/FlateDecode`) & Office (`.docx`, `.xlsx`, `.pptx`, `.odt`, `.epub`) parsers**, gossip P2P federation, zero-MAC Boolean gate classification, and **Docker / systemd / Windows Service packaging** in a single cross-platform C++20 codebase.

---

## Architecture & Full Enterprise + YaCy Parity in Mouse v0.3

| Subsystem | Header / File | Capabilities & Research Foundation |
|---|---|---|
| **Block-Max Pruning + PageRank + SimHash** | `include/mouse/bmp_index.hpp`, `tokenizer.hpp` | **BMP** (SIGIR 2024) + **SPLATE** sparse expansion + 12-iteration **Link-Graph PageRank** + 64-bit Charikar **SimHash** dedup + **Autocomplete** + Levenshtein **Spellcheck** + **Facets** + POSIX `mmap` v2 snapshots |
| **Nested 2-Bit Semantic Search** | `include/mouse/qama_mrl.hpp` | **MRL** (NeurIPS 2022, `32/64/128`-dim slices) + **QAMA** (CIKM 2025, EMA quartile thresholds, `Codebook_{2->3}` bit-packing, hardware `std::popcount` XOR distance — `32 B/doc`) |
| **Pure C++20 DEFLATE/ZIP + Compressed PDF & Office Parsers** | `include/mouse/deflate_zip.hpp`, `file_indexer.hpp` | Zero-library RFC 1951 **Inflate** (Stored + Fixed + Dynamic Huffman + LZ77) + RFC 1950 **Zlib** (`/FlateDecode` + UTF-16BE PDFs) + **PKZIP Central Directory** reader for **`.docx`, `.xlsx`, `.pptx`, `.odt`, `.epub`** + MediaWiki & OAI-PMH XML |
| **FTP & SMB/UNC Intranet Crawlers** | `include/mouse/intranet_crawlers.hpp` | Native RFC 959 / RFC 2428 Passive-Mode (`EPSV`/`PASV`) **FTP Crawler (`ftp://...`)** + Cross-platform **SMB / Windows UNC Share Crawler (`smb://...`, `\\server\share`)** + TCP Port-445 **SMB2 Dialect Handshake (`\xFESMB`)** |
| **Gossip P2P & Complementary Routing** | `include/mouse/p2p.hpp`, `bloom.hpp` | **MINERVA** (VLDB 2005) overlap-aware peer selection + **Proof** (IEEE WI'06) 512-bit Bloom wire compression + **Gossip Peer Auto-Discovery** + Federated Image Search + 1-click Intranet Mode |
| **Autonomous Spider + `robots.txt` + Politeness** | `include/mouse/crawler.hpp`, `node.hpp` | Multi-page background spider thread + RFC 9309 **`robots.txt`** (`Allow`/`Disallow`/`*`/`$`/`Crawl-delay`/`Sitemap`) + **`sitemap.xml`** + **TRES** Tree-Frontier + **PoliteBinaryLambdaCrawl** (SIGIR 2019) |
| **Zero-MAC Spam & Intent Gates** | `include/mouse/dga_gate.hpp` | **Discrete Gate Architecture (DGA / DiffLogic)** — 16 continuous T-norm operators, analytical softmax backprop, 4-bit collapse (`48 B` spam circuit), 64-parallel `uint64_t` inference |
| **Docker & Native Service Packaging** | `Dockerfile`, `docker-compose.yml`, `packaging/` | ~10 MB Alpine multi-stage **Docker** image, 3-node **`docker-compose.yml`** gossip cluster, hardened Linux **`systemd`** unit (`MemoryMax=128M`), and **Windows Background Service** PowerShell installer |

---

## Quick Start

### 1. Linux / macOS / WSL

```bash
# Compile Mouse v0.3 + run all 14 C++20 test suites
make all test

# Start live 3-peer P2P + Gossip cluster (Web UI + API on http://0.0.0.0:8080)
./mouse --cluster --port 8080
```

### 2. Windows (PowerShell / CMD with MinGW-w64 `g++`)

```powershell
# Compile standalone Windows binary (zero external libraries — only Winsock2 ws2_32)
g++ -std=c++20 -O3 -mpopcnt -Iinclude src/main.cpp -lws2_32 -o mouse.exe

# Run all 14 automated test suites on Windows
g++ -std=c++20 -O3 -mpopcnt -Iinclude tests/test_mouse.cpp -lws2_32 -o test_mouse.exe
.\test_mouse.exe

# Start interactively OR install as an auto-starting Windows Background Service:
.\mouse.exe --cluster --port 8080
powershell -ExecutionPolicy Bypass -File packaging\install-windows-service.ps1
```

### 3. Docker & Linux `systemd` Daemon

```bash
# Launch 3-container P2P Gossip cluster in Docker (capped at 128 MB per container)
docker compose up --build -d

# Or install as a native Linux systemd service (/opt/mouse, MemoryMax=128M)
sudo bash packaging/install-linux-service.sh
```

---

## Advanced Query Syntax & Browser Default Search

- **Operators:** `"exact phrase"`, `site:arxiv.org`, `lang:en` / `lang:hi` / `lang:code`, `filetype:pdf` / `filetype:docx` / `filetype:xlsx` / `filetype:pptx` / `filetype:odt` / `filetype:wiki`, `-casino`
- **Browser Default Search:** Open `http://localhost:8080` in Chrome, Edge, or Firefox — `/opensearch.xml` auto-registers **Mouse Search** with live address-bar suggestions (`/api/opensearch-suggest`).
