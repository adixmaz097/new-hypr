# 🐭 Mouse v1.0 — Lightweight C++20 Web, P2P & Startup AI Search Engine

**Mouse v1.0** (`mouse`) is a zero-dependency **C++20** web, enterprise-intranet, decentralized P2P, and **Startup AI Search Engine** engineered to run in **~4.8–6.8 MB RAM** (compared to ~600 MB+ for legacy JVM + embedded Solr9/Jetty12 search servers — **~120× lighter**).

It combines modern sparse/quantized information retrieval, a **modern Google-style `🐭 Mouse` Web & AI Overview UI**, **crash-safe CRC32 Write-Ahead Logging (WAL) + atomic snapshots + persistent frontier**, **selectable 4-Bot (`1 Captain + 3 Mini-Spiders`) & Multi-Thread squad crawlers**, **Hybrid VectorDB Reciprocal Rank Fusion (RRF)**, **Startup AI Search REST + MCP (`Model Context Protocol`) APIs**, **FTP & SMB/UNC intranet crawlers**, and **compressed PDF (`/FlateDecode`) & Office (`.docx`, `.xlsx`, `.pptx`, `.odt`, `.epub`) parsers** in a single cross-platform C++20 codebase.

---

## Architecture & Full Capabilities in Mouse v1.0

| Subsystem | Header / File | Capabilities & Research Foundation |
|---|---|---|
| **Startup AI Search, VectorDB RRF & MCP Server** | `include/mouse/ai_search.hpp`, `node.hpp` | **`POST /v1/search`**, **`/v1/answer`**, **`/v1/extract`**, **`GET /v1/export/chunks`**, JSON-RPC 2.0 **`POST /mcp`** (`mouse_web_search`, `mouse_extract_url`), clean Markdown passage chunker, **`custom_own` VectorDB RRF bridge**, offline MMR + OpenAI/Ollama grounded `[1][2]` citations, and multi-tenant `mse_live_...` API keys + RPM rate limiter |
| **Crash-Safe Storage & Persistent Frontier** | `include/mouse/ai_search.hpp`, `bmp_index.hpp`, `crawler.hpp` | **CRC32 Write-Ahead Log (`wal.jsonl`)** + OS-atomic `.tmp` snapshot swap (`index.mouse`) + **persistent waiting queue (`frontier.mouse`)** + automatic `corpus.jsonl` export |
| **Block-Max Pruning + PageRank + SimHash** | `include/mouse/bmp_index.hpp`, `tokenizer.hpp` | **BMP** (SIGIR 2024) + **SPLATE** sparse expansion + 12-iteration **Link-Graph PageRank** + 64-bit Charikar **SimHash** dedup + **Autocomplete** + Levenshtein **Spellcheck** + **Facets** + POSIX `mmap` v2 snapshots |
| **Nested 2-Bit Semantic Search** | `include/mouse/qama_mrl.hpp` | **MRL** (NeurIPS 2022, `32/64/128`-dim slices) + **QAMA** (CIKM 2025, EMA quartile thresholds, `Codebook_{2->3}` bit-packing, hardware `std::popcount` XOR distance — `32 B/doc`) |
| **Captain + Mini-Spiders Squad Crawler** | `include/mouse/crawler.hpp`, `node.hpp` | Selectable **`SINGLE_4` (`4` Bots: `1 Captain + 3 Mini-Spiders`)**, **`MULTI_20` (`20` Bots)**, **`MULTI_40` (`40` Bots)** & **`Custom`** modes + 100-page batch Tokri commits + RFC 9309 **`robots.txt`** + **`sitemap.xml`** + **TRES** Tree-Frontier + **PoliteBinaryLambdaCrawl** (SIGIR 2019) |
| **Pure C++20 DEFLATE/ZIP + Compressed PDF & Office Parsers** | `include/mouse/deflate_zip.hpp`, `file_indexer.hpp` | Zero-library RFC 1951 **Inflate** (Stored + Fixed + Dynamic Huffman + LZ77) + RFC 1950 **Zlib** (`/FlateDecode` + UTF-16BE PDFs) + **PKZIP Central Directory** reader for **`.docx`, `.xlsx`, `.pptx`, `.odt`, `.epub`** + MediaWiki & OAI-PMH XML |
| **FTP & SMB/UNC Intranet Crawlers** | `include/mouse/intranet_crawlers.hpp` | Native RFC 959 / RFC 2428 Passive-Mode (`EPSV`/`PASV`) **FTP Crawler (`ftp://...`)** + Cross-platform **SMB / Windows UNC Share Crawler (`smb://...`, `\\server\share`)** + TCP Port-445 **SMB2 Dialect Handshake (`\xFESMB`)** |
| **Gossip P2P & Complementary Routing** | `include/mouse/p2p.hpp`, `bloom.hpp` | **MINERVA** (VLDB 2005) overlap-aware peer selection + **Proof** (IEEE WI'06) 512-bit Bloom wire compression + **Gossip Peer Auto-Discovery** + Federated Image Search + 1-click Intranet Mode |
| **Zero-MAC Spam & Intent Gates** | `include/mouse/dga_gate.hpp` | **Discrete Gate Architecture (DGA / DiffLogic)** — 16 continuous T-norm operators, analytical softmax backprop, 4-bit collapse (`48 B` spam circuit), 64-parallel `uint64_t` inference |
| **Modern Google-Style UI & Service Packaging** | `web/index.html`, `Dockerfile`, `packaging/` | Clean Google-style **`🐭 Mouse`** Web + AI Overview UI (Light/Dark mode), ~10 MB Alpine **Docker** image, 3-node **`docker-compose.yml`**, Linux **`systemd`** unit (`MemoryMax=128M`), and **Windows Background Service** installer |

---

## Quick Start

### 1. Linux / macOS / WSL

```bash
# Compile Mouse v1.0 + run all 17 C++20 test suites (ASan/UBSan/TSan verified)
make all test

# Start live 3-peer P2P + AI Search cluster (Google-style UI + API on http://0.0.0.0:8080)
./mouse --cluster --port 8080
```

### 2. Windows (PowerShell / CMD with MinGW-w64 `g++`)

```powershell
# Compile standalone Mouse v1.0 Windows binary (zero external libraries — only Winsock2 ws2_32)
g++ -std=c++20 -O3 -mpopcnt -Iinclude src/main.cpp -lws2_32 -o mouse.exe

# Run all 17 automated test suites on Windows
g++ -std=c++20 -O3 -mpopcnt -Iinclude tests/test_mouse.cpp -lws2_32 -o test_mouse.exe
.\test_mouse.exe

# Start interactively OR install as an auto-starting Windows Background Service:
.\mouse.exe --cluster --port 8080
powershell -ExecutionPolicy Bypass -File packaging\install-windows-service.ps1
```

### 3. Startup AI Web Search API & MCP Quick Example

```bash
# Grounded AI Search + Clean Markdown Chunks (Tavily / Exa style)
curl -X POST http://localhost:8080/v1/search \
  -H "Content-Type: application/json" \
  -d '{"query": "block max pruning sparse retrieval", "max_results": 5, "include_answer": true}'

# Clean Ad-Free URL / PDF to Markdown Extractor
curl -X POST http://localhost:8080/v1/extract \
  -H "Content-Type: application/json" \
  -d '{"url": "https://example.com"}'

# Model Context Protocol (MCP JSON-RPC 2.0) for Cursor / Claude Desktop / AI Agents
# Endpoint: POST http://localhost:8080/mcp
```

### 4. Docker & Linux `systemd` Daemon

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
