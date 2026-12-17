#include "mouse/node.hpp"
#include "mouse/seed_corpus.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
std::atomic<bool> g_shutdown{false};
void on_signal(int) { g_shutdown.store(true); }
} // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    std::string bind_ip = "0.0.0.0";
    uint16_t port = 8080;
    uint16_t proxy_port = 0;
    std::string admin_token;
    std::string vectordb_url;
    std::string llm_endpoint;
    std::string peer_id = "mouse-alpha";
    std::string data_dir = "data";
    std::string cli_query;
    bool cluster_mode = true;
    bool intranet_only = false;
    std::vector<std::pair<std::string, uint16_t>> extra_peers;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--proxy-port" && i + 1 < argc) {
            proxy_port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--admin-token" && i + 1 < argc) {
            admin_token = argv[++i];
        } else if (arg == "--vectordb" && i + 1 < argc) {
            vectordb_url = argv[++i];
        } else if (arg == "--llm-endpoint" && i + 1 < argc) {
            llm_endpoint = argv[++i];
        } else if (arg == "--bind" && i + 1 < argc) {
            bind_ip = argv[++i];
        } else if (arg == "--peer-id" && i + 1 < argc) {
            peer_id = argv[++i];
        } else if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--single") {
            cluster_mode = false;
        } else if (arg == "--cluster") {
            cluster_mode = true;
        } else if (arg == "--intranet") {
            intranet_only = true;
        } else if (arg == "--peer" && i + 1 < argc) {
            std::string hp = argv[++i];
            auto colon = hp.find(':');
            if (colon != std::string::npos) {
                extra_peers.push_back({
                    hp.substr(0, colon),
                    static_cast<uint16_t>(std::stoi(hp.substr(colon + 1)))
                });
            }
            cluster_mode = false;
        } else if (arg == "--query" && i + 1 < argc) {
            cli_query = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Mouse Search Engine v0.3 (C++20) — Lightweight P2P & Intranet Search\n"
                      << "Usage: mouse [options]\n"
                      << "  --port <num>          HTTP/P2P port (default: 8080)\n"
                      << "  --proxy-port <num>    Enable HTTP Proxy auto-indexer on port\n"
                      << "  --admin-token <str>   Protect admin endpoints with X-Mouse-Token\n"
                      << "  --bind <ip>           Bind address (default: 0.0.0.0)\n"
                      << "  --peer-id <name>      Node identifier (default: mouse-alpha)\n"
                      << "  --data-dir <path>     Snapshot directory (default: data)\n"
                      << "  --cluster             Boot 3-peer P2P federation + gossip demo (default)\n"
                      << "  --single              Boot single standalone node\n"
                      << "  --peer <host:port>    Bootstrap P2P peer (gossip discovers the rest)\n"
                      << "  --intranet            Disable P2P federation (private intranet mode)\n"
                      << "  --query <text>        Run one-shot CLI search and exit\n";
            return 0;
        }
    }

    if (!cli_query.empty()) {
        mouse::MouseNode node(peer_id, "CLI Search", data_dir + "/" + peer_id);
        auto docs = mouse::SeedCorpus::alpha_docs();
        auto bdocs = mouse::SeedCorpus::beta_docs();
        auto gdocs = mouse::SeedCorpus::gamma_docs();
        docs.insert(docs.end(), bdocs.begin(), bdocs.end());
        docs.insert(docs.end(), gdocs.begin(), gdocs.end());
        node.load_or_seed(docs);

        auto spec = mouse::TextProcessor::parse_query(cli_query);
        mouse::SearchDiagnostics diag;
        auto hits = node.index().search(spec, &diag);

        std::cout << "[Mouse v0.3 C++20] Query: \"" << cli_query << "\" | "
                  << hits.size() << " hits in " << diag.total_latency_us << " us "
                  << "| BMP blocks: " << diag.evaluated_blocks << "/" << diag.total_blocks
                  << " | RAM: " << mouse::MouseNode::read_process_rss_mb() << " MB\n";
        if (!diag.did_you_mean.empty()) {
            std::cout << "  Did you mean: " << diag.did_you_mean << " ?\n";
        }
        for (size_t idx = 0; idx < hits.size(); ++idx) {
            std::cout << "  " << (idx + 1) << ". [" << hits[idx].final_score << "] "
                      << hits[idx].title << " (PR=" << hits[idx].pagerank << ")\n     "
                      << hits[idx].url << "\n     " << hits[idx].snippet << "\n";
        }
        return 0;
    }

    std::unique_ptr<mouse::MouseNode> peer_beta;
    std::unique_ptr<mouse::MouseNode> peer_gamma;

    if (cluster_mode) {
        uint16_t beta_port = static_cast<uint16_t>(port + 1001);
        uint16_t gamma_port = static_cast<uint16_t>(port + 1002);

        peer_gamma = std::make_unique<mouse::MouseNode>(
            "mouse-gamma", "Neural & Sparse IR Papers", data_dir + "/mouse-gamma");
        peer_gamma->load_or_seed(mouse::SeedCorpus::gamma_docs());
        peer_gamma->start_http("127.0.0.1", gamma_port);

        peer_beta = std::make_unique<mouse::MouseNode>(
            "mouse-beta", "C++20 Systems, SIMD & mmap", data_dir + "/mouse-beta");
        peer_beta->load_or_seed(mouse::SeedCorpus::beta_docs());
        // Connect beta -> gamma so alpha discovers gamma automatically via Gossip Peer Exchange!
        peer_beta->p2p().add_peer("127.0.0.1", gamma_port, "mouse-gamma");
        peer_beta->p2p().sync_manifests();
        peer_beta->start_http("127.0.0.1", beta_port);

        extra_peers.push_back({"127.0.0.1", beta_port});
    }

    mouse::MouseNode main_node(peer_id, "Decentralized Web & Intranet", data_dir + "/" + peer_id);
    main_node.load_or_seed(mouse::SeedCorpus::alpha_docs());
    main_node.p2p().set_intranet_only(intranet_only);
    if (!admin_token.empty()) main_node.set_admin_token(admin_token);
    if (!vectordb_url.empty() || !llm_endpoint.empty()) {
        auto cfg = main_node.ai_engine().get_config();
        if (!vectordb_url.empty()) cfg.vectordb_url = vectordb_url;
        if (!llm_endpoint.empty()) cfg.llm_endpoint = llm_endpoint;
        main_node.ai_engine().set_config(cfg);
    }

    for (const auto& [url, anchor, rel, depth] : mouse::SeedCorpus::initial_frontier_urls()) {
        main_node.frontier().push_candidate(url, anchor, rel, depth);
    }

    if (!main_node.start_http(bind_ip, port)) {
        std::cerr << "[Mouse] Failed to bind HTTP server on " << bind_ip << ":" << port << "\n";
        return 1;
    }

    if (proxy_port > 0) {
        main_node.start_proxy("127.0.0.1", proxy_port);
    }

    for (const auto& [phost, pport] : extra_peers) {
        main_node.p2p().add_peer(phost, pport);
    }
    main_node.p2p().sync_manifests();

    std::cout << "================================================================\n"
              << "  Mouse AI & Web Search Engine v1.0 (C++20) — LIVE\n"
              << "  Google-Style UI  : http://" << bind_ip << ":" << port << "\n"
              << "  Startup AI API   : POST /v1/search | /v1/answer | /v1/extract\n"
              << "  MCP Agent Server : POST http://localhost:" << port << "/mcp\n"
              << "  OpenSearch XML   : http://localhost:" << port << "/opensearch.xml\n"
              << "  Local Peer ID    : " << peer_id << " (" << main_node.index().doc_count()
              << " docs, " << main_node.index().image_count() << " images)\n"
              << "  Gossip Peers     : " << main_node.p2p().peers_snapshot().size() << " discovered\n"
              << "  Process RSS RAM  : " << mouse::MouseNode::read_process_rss_mb() << " MB (vs YaCy ~600 MB)\n"
              << "================================================================\n"
              << std::flush;

    while (!g_shutdown.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    main_node.stop_http();
    if (peer_beta) peer_beta->stop_http();
    if (peer_gamma) peer_gamma->stop_http();
    return 0;
}
