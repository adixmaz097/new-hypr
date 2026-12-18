#pragma once

#include "mouse/platform_net.hpp"
#include "mouse/tokenizer.hpp"
#include "mouse/types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <numeric>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mouse {

// ============================================================================
// Paper #8: TRES (arXiv:2112.07620v4) — Online Tree-Frontier Focused Crawler
// Discretizes large crawl frontier via variance-reduction binary tree splits
// and exposes the MAX per-leaf sampling knob for Harvest vs Domain Diversity.
// ============================================================================
struct FrontierCandidate {
    std::string url;
    std::string host;
    std::string anchor_text;
    uint32_t depth = 0;
    std::array<float, 5> features{}; // [parent_rel, anchor_kw, url_kw, depth_score, host_novelty]
    float estimated_reward = 0.5f;
};

class TresTreeFrontier {
public:
    struct TreeNode {
        bool is_leaf = true;
        int split_dim = 0;
        float split_val = 0.5f;
        std::unique_ptr<TreeNode> left;
        std::unique_ptr<TreeNode> right;
        std::vector<FrontierCandidate> items;

        float mean_reward() const {
            if (items.empty()) return 0.0f;
            float s = 0.0f;
            for (const auto& c : items) s += c.estimated_reward;
            return s / static_cast<float>(items.size());
        }
    };

    struct LeafSummary {
        uint32_t leaf_id = 0;
        uint32_t url_count = 0;
        float mean_reward = 0.0f;
        std::string sample_url;
        std::string sample_host;
    };

    TresTreeFrontier() : root_(std::make_unique<TreeNode>()) {}

    void set_focus_keywords(const std::vector<std::string>& kws) {
        std::lock_guard<std::mutex> lk(mu_);
        focus_keywords_.clear();
        for (const auto& k : kws) {
            auto t = TextProcessor::tokenize(k, true, true);
            for (auto& tok : t) focus_keywords_.insert(std::move(tok));
        }
    }

    bool push_candidate(std::string url, std::string anchor_text, float parent_rel, uint32_t depth) {
        std::lock_guard<std::mutex> lk(mu_);
        if (url.empty() || seen_urls_.count(url)) return false;
        seen_urls_.insert(url);

        FrontierCandidate c;
        c.url = std::move(url);
        c.host = TextProcessor::extract_host(c.url);
        c.anchor_text = std::move(anchor_text);
        c.depth = depth;

        float anchor_kw = keyword_overlap(c.anchor_text);
        float url_kw = keyword_overlap(c.url);
        float depth_score = 1.0f / (1.0f + 0.35f * static_cast<float>(depth));
        uint32_t hc = ++host_counts_[c.host];
        float host_novelty = 1.0f / std::sqrt(static_cast<float>(hc));

        c.features = {std::clamp(parent_rel, 0.0f, 1.0f), anchor_kw, url_kw, depth_score, host_novelty};
        c.estimated_reward = 0.30f * c.features[0] +
                             0.28f * c.features[1] +
                             0.22f * c.features[2] +
                             0.10f * c.features[3] +
                             0.10f * c.features[4];

        insert_into(root_.get(), std::move(c), 0);
        ++total_queued_;
        return true;
    }

    // TRES MAX knob: max_per_leaf controls efficiency (high MAX) vs domain diversity (low MAX)
    std::vector<FrontierCandidate> pop_best_batch(size_t batch_size, size_t max_per_leaf = 2) {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<TreeNode*> leaves;
        collect_leaves(root_.get(), leaves);

        std::sort(leaves.begin(), leaves.end(), [](const TreeNode* a, const TreeNode* b) {
            return a->mean_reward() > b->mean_reward();
        });

        std::vector<FrontierCandidate> chosen;
        max_per_leaf = std::max<size_t>(1, max_per_leaf);
        for (TreeNode* leaf : leaves) {
            if (chosen.size() >= batch_size) break;
            if (leaf->items.empty()) continue;

            std::sort(leaf->items.begin(), leaf->items.end(),
                      [](const FrontierCandidate& a, const FrontierCandidate& b) {
                          return a.estimated_reward > b.estimated_reward;
                      });

            size_t take = std::min({max_per_leaf, leaf->items.size(), batch_size - chosen.size()});
            for (size_t i = 0; i < take; ++i) {
                chosen.push_back(std::move(leaf->items[i]));
            }
            leaf->items.erase(leaf->items.begin(), leaf->items.begin() + static_cast<ptrdiff_t>(take));
            total_queued_ -= take;
        }
        return chosen;
    }

    std::vector<LeafSummary> inspect_leaves() const {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<TreeNode*> leaves;
        collect_leaves(root_.get(), leaves);
        std::sort(leaves.begin(), leaves.end(), [](const TreeNode* a, const TreeNode* b) {
            return a->mean_reward() > b->mean_reward();
        });

        std::vector<LeafSummary> out;
        uint32_t id = 0;
        for (const TreeNode* leaf : leaves) {
            if (leaf->items.empty()) continue;
            LeafSummary ls;
            ls.leaf_id = id++;
            ls.url_count = static_cast<uint32_t>(leaf->items.size());
            ls.mean_reward = leaf->mean_reward();
            ls.sample_url = leaf->items.front().url;
            ls.sample_host = leaf->items.front().host;
            out.push_back(std::move(ls));
        }
        return out;
    }

    bool mark_seen(const std::string& url) {
        std::lock_guard<std::mutex> lk(mu_);
        if (url.empty() || seen_urls_.count(url)) return false;
        seen_urls_.insert(url);
        return true;
    }

    // Pop up to `max_items` URLs matching a specific host (used by Captain to refill its 3 Mini-Spiders!)
    std::vector<FrontierCandidate> pop_for_host(const std::string& target_host, size_t max_items) {
        std::lock_guard<std::mutex> lk(mu_);
        std::vector<FrontierCandidate> out;
        if (target_host.empty() || max_items == 0 || total_queued_ == 0) return out;

        std::vector<TreeNode*> leaves;
        collect_leaves(root_.get(), leaves);
        std::sort(leaves.begin(), leaves.end(), [](const TreeNode* a, const TreeNode* b) {
            return a->mean_reward() > b->mean_reward();
        });

        for (TreeNode* leaf : leaves) {
            if (out.size() >= max_items) break;
            auto it = leaf->items.begin();
            while (it != leaf->items.end() && out.size() < max_items) {
                if (it->host == target_host) {
                    out.push_back(std::move(*it));
                    it = leaf->items.erase(it);
                    --total_queued_;
                } else {
                    ++it;
                }
            }
        }
        return out;
    }

    // Claim the highest-reward host NOT in `busy_hosts` and pop up to `max_items` for that Captain Squad!
    std::vector<FrontierCandidate> pop_unclaimed_host(const std::unordered_set<std::string>& busy_hosts,
                                                      size_t max_items,
                                                      std::string& claimed_host_out) {
        std::lock_guard<std::mutex> lk(mu_);
        claimed_host_out.clear();
        std::vector<FrontierCandidate> out;
        if (max_items == 0 || total_queued_ == 0) return out;

        std::vector<TreeNode*> leaves;
        collect_leaves(root_.get(), leaves);
        std::sort(leaves.begin(), leaves.end(), [](const TreeNode* a, const TreeNode* b) {
            return a->mean_reward() > b->mean_reward();
        });

        for (TreeNode* leaf : leaves) {
            for (const auto& item : leaf->items) {
                if (!item.host.empty() && !busy_hosts.count(item.host)) {
                    claimed_host_out = item.host;
                    break;
                }
            }
            if (!claimed_host_out.empty()) break;
        }
        if (claimed_host_out.empty()) return out;

        for (TreeNode* leaf : leaves) {
            if (out.size() >= max_items) break;
            auto it = leaf->items.begin();
            while (it != leaf->items.end() && out.size() < max_items) {
                if (it->host == claimed_host_out) {
                    out.push_back(std::move(*it));
                    it = leaf->items.erase(it);
                    --total_queued_;
                } else {
                    ++it;
                }
            }
        }
        return out;
    }

    size_t queued_count() const {
        std::lock_guard<std::mutex> lk(mu_);
        return total_queued_;
    }

    // Atomic Persistent Frontier Snapshot (`frontier.mouse`): preserves waiting URLs & seen set across restarts!
    bool save_snapshot(const std::string& path) const {
        std::lock_guard<std::mutex> lk(mu_);
        auto parent = std::filesystem::path(path).parent_path();
        if (!parent.empty()) {
            std::error_code dec;
            std::filesystem::create_directories(parent, dec);
        }
        std::string tmp_path = path + ".tmp";
        {
            std::ofstream os(tmp_path, std::ios::binary | std::ios::trunc);
            if (!os) return false;

            const char magic[8] = {'F', 'R', 'O', 'N', 'T', '1', '0', '\0'};
            os.write(magic, 8);

            auto write_str = [&](const std::string& s) {
                uint32_t len = static_cast<uint32_t>(s.size());
                os.write(reinterpret_cast<const char*>(&len), sizeof(len));
                if (len > 0) os.write(s.data(), len);
            };

            uint32_t n_seen = static_cast<uint32_t>(seen_urls_.size());
            os.write(reinterpret_cast<const char*>(&n_seen), sizeof(n_seen));
            for (const auto& u : seen_urls_) write_str(u);

            std::vector<TreeNode*> leaves;
            collect_leaves(root_.get(), leaves);
            std::vector<const FrontierCandidate*> all_items;
            all_items.reserve(total_queued_);
            for (TreeNode* lf : leaves) {
                for (const auto& it : lf->items) all_items.push_back(&it);
            }

            uint32_t n_items = static_cast<uint32_t>(all_items.size());
            os.write(reinterpret_cast<const char*>(&n_items), sizeof(n_items));
            for (const FrontierCandidate* c : all_items) {
                write_str(c->url);
                write_str(c->host);
                write_str(c->anchor_text);
                os.write(reinterpret_cast<const char*>(&c->depth), sizeof(c->depth));
                os.write(reinterpret_cast<const char*>(c->features.data()), sizeof(float) * 5);
                os.write(reinterpret_cast<const char*>(&c->estimated_reward), sizeof(c->estimated_reward));
            }
            os.flush();
            if (!os) return false;
        }
#ifdef _WIN32
        if (!::MoveFileExA(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::error_code ec;
            std::filesystem::copy_file(tmp_path, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_path, ec);
            return !ec;
        }
        return true;
#else
        std::error_code ec;
        std::filesystem::rename(tmp_path, path, ec);
        return !ec;
#endif
    }

    bool load_snapshot(const std::string& path) {
        std::ifstream is(path, std::ios::binary);
        if (!is) return false;
        char magic[8]{};
        if (!is.read(magic, 8) || std::memcmp(magic, "FRONT10\0", 8) != 0) return false;

        auto read_str = [&](std::string& out) -> bool {
            uint32_t len = 0;
            if (!is.read(reinterpret_cast<char*>(&len), sizeof(len)) || len > 65536) return false;
            out.resize(len);
            if (len > 0 && !is.read(out.data(), len)) return false;
            return true;
        };

        uint32_t n_seen = 0;
        if (!is.read(reinterpret_cast<char*>(&n_seen), sizeof(n_seen)) || n_seen > 2000000) return false;
        std::unordered_set<std::string> loaded_seen;
        loaded_seen.reserve(std::min<uint32_t>(n_seen, 65536));
        for (uint32_t i = 0; i < n_seen; ++i) {
            std::string u;
            if (!read_str(u)) return false;
            loaded_seen.insert(std::move(u));
        }

        uint32_t n_items = 0;
        if (!is.read(reinterpret_cast<char*>(&n_items), sizeof(n_items)) || n_items > 2000000) return false;
        std::vector<FrontierCandidate> loaded_items;
        loaded_items.reserve(std::min<uint32_t>(n_items, 65536));
        for (uint32_t i = 0; i < n_items; ++i) {
            FrontierCandidate c;
            if (!read_str(c.url) || !read_str(c.host) || !read_str(c.anchor_text)) return false;
            if (!is.read(reinterpret_cast<char*>(&c.depth), sizeof(c.depth))) return false;
            if (!is.read(reinterpret_cast<char*>(c.features.data()), sizeof(float) * 5)) return false;
            if (!is.read(reinterpret_cast<char*>(&c.estimated_reward), sizeof(c.estimated_reward))) return false;
            loaded_items.push_back(std::move(c));
        }

        std::lock_guard<std::mutex> lk(mu_);
        root_ = std::make_unique<TreeNode>();
        seen_urls_ = std::move(loaded_seen);
        host_counts_.clear();
        total_queued_ = 0;
        for (auto& c : loaded_items) {
            ++host_counts_[c.host];
            seen_urls_.insert(c.url);
            insert_into(root_.get(), std::move(c), 0);
            ++total_queued_;
        }
        return true;
    }

private:
    static constexpr size_t LEAF_SPLIT_CAPACITY = 4;
    static constexpr int MAX_TREE_DEPTH = 8;

    mutable std::mutex mu_;
    std::unique_ptr<TreeNode> root_;
    std::unordered_set<std::string> seen_urls_;
    std::unordered_set<std::string> focus_keywords_;
    std::unordered_map<std::string, uint32_t> host_counts_;
    size_t total_queued_ = 0;

    float keyword_overlap(std::string_view text) const {
        if (focus_keywords_.empty()) return 0.5f;
        auto toks = TextProcessor::tokenize(text, true, true);
        if (toks.empty()) return 0.1f;
        size_t hits = 0;
        for (const auto& t : toks) {
            if (focus_keywords_.count(t)) ++hits;
        }
        return std::clamp(static_cast<float>(hits) / static_cast<float>(std::min<size_t>(toks.size(), 4)), 0.0f, 1.0f);
    }

    static float reward_variance(const std::vector<FrontierCandidate>& v) {
        if (v.size() <= 1) return 0.0f;
        float mean = 0.0f;
        for (const auto& c : v) mean += c.estimated_reward;
        mean /= static_cast<float>(v.size());
        float var = 0.0f;
        for (const auto& c : v) {
            float d = c.estimated_reward - mean;
            var += d * d;
        }
        return var / static_cast<float>(v.size());
    }

    void insert_into(TreeNode* node, FrontierCandidate c, int depth) {
        if (!node->is_leaf) {
            if (c.features[node->split_dim] <= node->split_val) {
                insert_into(node->left.get(), std::move(c), depth + 1);
            } else {
                insert_into(node->right.get(), std::move(c), depth + 1);
            }
            return;
        }

        node->items.push_back(std::move(c));
        if (node->items.size() > LEAF_SPLIT_CAPACITY && depth < MAX_TREE_DEPTH) {
            try_split_leaf(node);
        }
    }

    // Online binary split maximizing reward-variance reduction (TRES Section 3.2)
    void try_split_leaf(TreeNode* node) {
        float base_var = reward_variance(node->items);
        int best_dim = -1;
        float best_thr = 0.0f;
        float best_gain = -1.0f;

        for (int d = 0; d < 5; ++d) {
            float mn = 1e9f, mx = -1e9f;
            for (const auto& it : node->items) {
                mn = std::min(mn, it.features[d]);
                mx = std::max(mx, it.features[d]);
            }
            if (mx - mn < 1e-4f) continue;
            float thr = 0.5f * (mn + mx);

            std::vector<FrontierCandidate> L, R;
            for (const auto& it : node->items) {
                if (it.features[d] <= thr) L.push_back(it);
                else R.push_back(it);
            }
            if (L.empty() || R.empty()) continue;

            float n = static_cast<float>(node->items.size());
            float weighted = (static_cast<float>(L.size()) / n) * reward_variance(L) +
                             (static_cast<float>(R.size()) / n) * reward_variance(R);
            float gain = base_var - weighted;
            if (gain > best_gain) {
                best_gain = gain;
                best_dim = d;
                best_thr = thr;
            }
        }

        if (best_dim < 0) return;
        node->is_leaf = false;
        node->split_dim = best_dim;
        node->split_val = best_thr;
        node->left = std::make_unique<TreeNode>();
        node->right = std::make_unique<TreeNode>();

        for (auto& it : node->items) {
            if (it.features[best_dim] <= best_thr) node->left->items.push_back(std::move(it));
            else node->right->items.push_back(std::move(it));
        }
        node->items.clear();
    }

    static void collect_leaves(TreeNode* n, std::vector<TreeNode*>& out) {
        if (!n) return;
        if (n->is_leaf) {
            out.push_back(n);
        } else {
            collect_leaves(n->left.get(), out);
            collect_leaves(n->right.get(), out);
        }
    }
};

// ============================================================================
// Paper #9: PoliteBinaryLambdaCrawl (Kolobov et al., SIGIR 2019, MSR + Bing)
// First provably optimal freshness crawl scheduler under per-host politeness R_h
// and global crawler budget R.
// ============================================================================
struct PoliteCrawlScheduleResult {
    std::vector<float> optimal_rates;   // rho_i* (crawls/day) per document
    uint32_t iterations = 0;
    uint32_t saturated_hosts = 0;
    double optimal_freshness = 0.0;     // F(rho*) = sum_i mu_i * rho_i* / (rho_i* + Delta_i)
    double uniform_freshness = 0.0;     // Baseline polite uniform policy
    double total_allocated_rate = 0.0;
};

class PoliteLambdaScheduler {
public:
    static PoliteCrawlScheduleResult solve(
        const std::vector<Document>& docs,
        double global_budget_R,
        double default_host_cap_Rh = 2.5,
        const std::unordered_map<std::string, double>& custom_host_caps = {}) {

        PoliteCrawlScheduleResult res;
        size_t n = docs.size();
        res.optimal_rates.assign(n, 0.0f);
        if (n == 0 || global_budget_R <= 0.0) return res;

        // Partition pages by host: W = U_h S_h
        std::unordered_map<std::string, std::vector<size_t>> host_pages;
        for (size_t i = 0; i < n; ++i) {
            host_pages[docs[i].host].push_back(i);
        }

        std::unordered_map<std::string, double> host_cap;
        double sum_caps = 0.0;
        for (const auto& [h, idxs] : host_pages) {
            auto it = custom_host_caps.find(h);
            double cap = (it != custom_host_caps.end()) ? it->second : default_host_cap_Rh;
            host_cap[h] = std::max(0.05, cap);
            sum_caps += host_cap[h];
        }

        double effective_R = std::min(global_budget_R, sum_caps);
        std::vector<double> rho(n, 0.0);

        if (sum_caps <= global_budget_R + 1e-9) {
            // Every host politeness cap is saturated simultaneously
            res.iterations = 1;
            for (const auto& [h, idxs] : host_pages) {
                binary_lambda_subroutine(docs, idxs, host_cap[h], rho);
                ++res.saturated_hosts;
            }
        } else {
            // Iterative PoliteBinaryLambdaCrawl (Algorithm 2 in SIGIR'19)
            std::unordered_set<std::string> frozen_hosts;
            double rem_R = effective_R;

            while (true) {
                ++res.iterations;
                std::vector<size_t> active_pages;
                for (const auto& [h, idxs] : host_pages) {
                    if (!frozen_hosts.count(h)) {
                        active_pages.insert(active_pages.end(), idxs.begin(), idxs.end());
                    }
                }
                if (active_pages.empty() || rem_R <= 1e-9) break;

                // Step 1: Solve unconstrained BinaryLambdaCrawl on remaining pages & budget
                binary_lambda_subroutine(docs, active_pages, rem_R, rho);

                // Step 2: Identify hosts whose politeness constraint R_h is violated
                std::vector<std::string> violated;
                for (const auto& [h, idxs] : host_pages) {
                    if (frozen_hosts.count(h)) continue;
                    double sum_h = 0.0;
                    for (size_t idx : idxs) sum_h += rho[idx];
                    if (sum_h > host_cap[h] + 1e-6) {
                        violated.push_back(h);
                    }
                }

                if (violated.empty()) {
                    break; // Optimal constrained policy reached!
                }

                // Clamp each violated host to equality R_h via BinaryLambdaCrawl(S_h, R_h)
                for (const auto& h : violated) {
                    binary_lambda_subroutine(docs, host_pages[h], host_cap[h], rho);
                    frozen_hosts.insert(h);
                    rem_R = std::max(0.0, rem_R - host_cap[h]);
                    ++res.saturated_hosts;
                }

                if (res.iterations > host_pages.size() + 2) break;
            }
        }

        // Compute optimal freshness objective vs naive polite uniform baseline
        for (size_t i = 0; i < n; ++i) {
            res.optimal_rates[i] = static_cast<float>(rho[i]);
            res.total_allocated_rate += rho[i];
            double mu = std::max(0.01, static_cast<double>(docs[i].importance));
            double delta = std::max(0.01, static_cast<double>(docs[i].change_rate));
            res.optimal_freshness += (mu * rho[i]) / (rho[i] + delta);
        }

        // Baseline: uniform rate per page capped by host politeness
        std::vector<double> u_rho(n, effective_R / static_cast<double>(n));
        for (const auto& [h, idxs] : host_pages) {
            double sh = 0.0;
            for (size_t i : idxs) sh += u_rho[i];
            if (sh > host_cap[h]) {
                double scale = host_cap[h] / sh;
                for (size_t i : idxs) u_rho[i] *= scale;
            }
        }
        for (size_t i = 0; i < n; ++i) {
            double mu = std::max(0.01, static_cast<double>(docs[i].importance));
            double delta = std::max(0.01, static_cast<double>(docs[i].change_rate));
            res.uniform_freshness += (mu * u_rho[i]) / (u_rho[i] + delta);
        }

        return res;
    }

private:
    static void binary_lambda_subroutine(const std::vector<Document>& docs,
                                         const std::vector<size_t>& indices,
                                         double budget,
                                         std::vector<double>& rho_out) {
        if (indices.empty()) return;
        if (budget <= 0.0) {
            for (size_t i : indices) rho_out[i] = 0.0;
            return;
        }

        double max_ratio = 0.0;
        for (size_t i : indices) {
            double mu = std::max(0.01, static_cast<double>(docs[i].importance));
            double delta = std::max(0.01, static_cast<double>(docs[i].change_rate));
            max_ratio = std::max(max_ratio, mu / delta);
        }

        double lo = 1e-14;
        double hi = std::max(1.0, max_ratio * 2.0);

        // Ensure lo yields sum >= budget
        auto eval_sum = [&](double lambda) {
            double s = 0.0;
            for (size_t i : indices) {
                double mu = std::max(0.01, static_cast<double>(docs[i].importance));
                double delta = std::max(0.01, static_cast<double>(docs[i].change_rate));
                double r = std::sqrt((mu * delta) / lambda) - delta;
                if (r > 0.0) s += r;
            }
            return s;
        };

        while (eval_sum(lo) < budget && lo > 1e-24) {
            lo *= 0.01;
        }

        for (int iter = 0; iter < 64; ++iter) {
            double mid = 0.5 * (lo + hi);
            if (eval_sum(mid) > budget) lo = mid;
            else hi = mid;
        }

        double star = 0.5 * (lo + hi);
        for (size_t i : indices) {
            double mu = std::max(0.01, static_cast<double>(docs[i].importance));
            double delta = std::max(0.01, static_cast<double>(docs[i].change_rate));
            double r = std::sqrt((mu * delta) / star) - delta;
            rho_out[i] = std::max(0.0, r);
        }
    }
};

// ============================================================================
// Web HTML Extractor, RSS/Atom XML Importer & Safe HTTP Fetcher
// ============================================================================
class WebExtractor {
public:
    struct ParsedPage {
        std::string title;
        std::string clean_text;
        std::vector<std::pair<std::string, std::string>> outlinks; // (url, anchor_text)
        std::vector<std::pair<std::string, std::string>> images;   // (img_url, alt_text)
    };

    static ParsedPage parse_html(std::string_view html, std::string_view base_url = "") {
        ParsedPage out;
        out.title = extract_tag_text(html, "title");

        size_t pos = 0;
        std::string lower(html.size(), '\0');
        std::transform(html.begin(), html.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        auto extract_attr = [&](size_t tstart, size_t tend, std::string_view attr_eq) -> std::string {
            size_t ap = lower.find(attr_eq, tstart);
            if (ap == std::string::npos || ap >= tend) return "";
            size_t vs = ap + attr_eq.size();
            if (vs >= tend) return "";
            char q = html[vs];
            if (q == '"' || q == '\'') {
                ++vs;
                size_t ve = html.find(q, vs);
                if (ve != std::string_view::npos && ve < tend) {
                    return std::string(html.substr(vs, ve - vs));
                }
            }
            return "";
        };

        // Extract <a href="...">anchor</a> links
        while ((pos = lower.find("<a ", pos)) != std::string::npos) {
            size_t tag_end = lower.find('>', pos);
            if (tag_end == std::string::npos) break;
            std::string href = extract_attr(pos, tag_end, "href=");
            if (!href.empty()) {
                size_t close_a = lower.find("</a>", tag_end);
                std::string anchor;
                if (close_a != std::string::npos && close_a > tag_end + 1) {
                    anchor = strip_tags(html.substr(tag_end + 1, std::min<size_t>(120, close_a - tag_end - 1)));
                }
                std::string resolved = resolve_url(base_url, href);
                if (!resolved.empty()) {
                    out.outlinks.push_back({std::move(resolved), std::move(anchor)});
                }
            }
            pos = tag_end + 1;
        }

        // Extract <img src="..." alt="..."> for Image Search
        pos = 0;
        while ((pos = lower.find("<img", pos)) != std::string::npos) {
            size_t tag_end = lower.find('>', pos);
            if (tag_end == std::string::npos) break;
            std::string src = extract_attr(pos, tag_end, "src=");
            std::string alt = extract_attr(pos, tag_end, "alt=");
            std::string resolved = (src.rfind("data:image/", 0) == 0)
                ? src
                : resolve_url(base_url, src);
            if (!resolved.empty()) {
                out.images.push_back({std::move(resolved), std::move(alt)});
            }
            pos = tag_end + 1;
        }

        // Remove <script> and <style> blocks before stripping tags
        std::string cleaned(html);
        erase_block_ci(cleaned, "<script", "</script>");
        erase_block_ci(cleaned, "<style", "</style>");
        out.clean_text = strip_tags(cleaned);
        if (out.title.empty() && !out.clean_text.empty()) {
            out.title = out.clean_text.substr(0, std::min<size_t>(72, out.clean_text.size()));
        }
        return out;
    }

    // Standard sitemap.xml / sitemapindex parser (<loc>...</loc>)
    static std::vector<std::string> parse_sitemap_xml(std::string_view xml) {
        std::vector<std::string> urls;
        size_t pos = 0;
        while ((pos = xml.find("<loc>", pos)) != std::string_view::npos) {
            size_t end_l = xml.find("</loc>", pos + 5);
            if (end_l == std::string_view::npos) break;
            std::string u = strip_tags(xml.substr(pos + 5, end_l - (pos + 5)));
            if (u.rfind("http://", 0) == 0 || u.rfind("https://", 0) == 0) {
                urls.push_back(std::move(u));
            }
            pos = end_l + 6;
        }
        return urls;
    }

    // YaCy-parity open standard: RSS 2.0 & Atom XML feed importer (zero external XML deps)
    static std::vector<Document> parse_rss_or_atom(std::string_view xml, std::string_view feed_url = "") {
        std::vector<Document> items;
        std::string lower(xml.size(), '\0');
        std::transform(xml.begin(), xml.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        std::string item_open = (lower.find("<item") != std::string::npos) ? "<item" : "<entry";
        std::string item_close = (item_open == "<item") ? "</item>" : "</entry>";

        size_t pos = 0;
        while ((pos = lower.find(item_open, pos)) != std::string::npos) {
            size_t end_pos = lower.find(item_close, pos);
            if (end_pos == std::string::npos) break;
            std::string_view block = xml.substr(pos, end_pos - pos + item_close.size());

            Document d;
            d.title = strip_tags(extract_tag_text(block, "title"));
            d.url = strip_tags(extract_tag_text(block, "link"));
            if (d.url.empty()) {
                // Atom <link href="..."/>
                size_t lp = block.find("href=");
                if (lp != std::string_view::npos && lp + 6 < block.size()) {
                    char q = block[lp + 5];
                    if (q == '"' || q == '\'') {
                        size_t qe = block.find(q, lp + 6);
                        if (qe != std::string_view::npos) {
                            d.url.assign(block.substr(lp + 6, qe - (lp + 6)));
                        }
                    }
                }
            }
            std::string desc = extract_tag_text(block, "description");
            if (desc.empty()) desc = extract_tag_text(block, "summary");
            if (desc.empty()) desc = extract_tag_text(block, "content");
            d.body = strip_tags(desc);
            if (d.url.empty()) {
                d.url = std::string(feed_url) + "#item-" + std::to_string(items.size() + 1);
            }
            d.host = TextProcessor::extract_host(d.url);
            d.filetype = "rss";
            d.importance = 1.2f;
            d.change_rate = 0.5f;
            if (!d.title.empty() || !d.body.empty()) {
                items.push_back(std::move(d));
            }
            pos = end_pos + item_close.size();
        }
        return items;
    }

    // Safe HTTP/HTTPS fetcher (native POSIX socket for http://, sanitized curl fallback for https://)
    static bool fetch_url(const std::string& url, std::string& body_out, std::string& err_out) {
        if (!is_safe_url(url)) {
            err_out = "Rejected unsafe URL characters";
            return false;
        }

        if (url.rfind("http://", 0) == 0) {
            return fetch_plain_http(url, body_out, err_out);
        }
        if (url.rfind("https://", 0) == 0) {
            const std::string ua = "Mozilla/5.0 (compatible; MouseSearch/0.3; +P2P-C++20)";
#ifdef _WIN32
            std::string cmd = "curl.exe -fsSL -A \"" + ua + "\" --max-time 10 --max-filesize 4194304 \"" + url + "\" 2>NUL";
            FILE* pipe = ::_popen(cmd.c_str(), "rb");
#else
            std::string cmd = "curl -fsSL -A '" + ua + "' --max-time 10 --max-filesize 4194304 '" + url + "' 2>/dev/null";
            FILE* pipe = ::popen(cmd.c_str(), "r");
#endif
            if (!pipe) {
                err_out = "Failed to invoke HTTPS transport";
                return false;
            }
            char buf[4096];
            body_out.clear();
            while (size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
                if (body_out.size() < 2 * 1024 * 1024) {
                    body_out.append(buf, n);
                }
            }
#ifdef _WIN32
            int rc = ::_pclose(pipe);
#else
            int rc = ::pclose(pipe);
#endif
            if (body_out.empty() && rc != 0) {
                err_out = "HTTPS fetch failed or host unreachable";
                return false;
            }
            return !body_out.empty();
        }
        err_out = "URL must start with http:// or https://";
        return false;
    }

private:
    static bool is_safe_url(std::string_view url) {
        if (url.empty() || url.size() > 1024) return false;
        for (unsigned char c : url) {
            if (std::isalnum(c)) continue;
            switch (c) {
                case ':': case '/': case '.': case '-': case '_': case '~':
                case '?': case '&': case '=': case '%': case '#': case '+': case '@':
                case '(': case ')': case ',': case ';':
                    break;
                default:
                    return false;
            }
        }
        return true;
    }

    static bool fetch_plain_http(const std::string& url, std::string& out, std::string& err) {
        net::ensure_init();
        std::string_view sv(url);
        sv.remove_prefix(7); // "http://"
        size_t slash = sv.find('/');
        std::string host_port(slash == std::string_view::npos ? sv : sv.substr(0, slash));
        std::string path(slash == std::string_view::npos ? "/" : sv.substr(slash));

        std::string host = host_port;
        std::string port = "80";
        size_t colon = host_port.find(':');
        if (colon != std::string::npos) {
            host = host_port.substr(0, colon);
            port = host_port.substr(colon + 1);
        }

        addrinfo hints{}, *res = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (::getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
            err = "DNS lookup failed for " + host;
            return false;
        }

        net::SocketHandle sock = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (sock == net::INVALID_SOCK) {
            ::freeaddrinfo(res);
            err = "Socket creation failed";
            return false;
        }

        net::set_timeouts(sock, 5);

        if (::connect(sock, res->ai_addr, static_cast<int>(res->ai_addrlen)) != 0) {
            net::close_socket(sock);
            ::freeaddrinfo(res);
            err = "TCP connect failed to " + host + ":" + port;
            return false;
        }
        ::freeaddrinfo(res);

        std::string req = "GET " + path + " HTTP/1.1\r\nHost: " + host_port +
                          "\r\nUser-Agent: MouseSearch/0.1 (+P2P-C++20)\r\nConnection: close\r\n\r\n";
        (void)::send(sock, req.data(), static_cast<int>(req.size()), net::SEND_FLAGS);

        std::string raw;
        char buf[4096];
        while (true) {
            auto n = ::recv(sock, buf, static_cast<int>(sizeof(buf)), 0);
            if (n <= 0) break;
            raw.append(buf, static_cast<size_t>(n));
            if (raw.size() > 512 * 1024) break;
        }
        net::close_socket(sock);

        size_t hdr_end = raw.find("\r\n\r\n");
        if (hdr_end == std::string::npos) {
            err = "Invalid HTTP response";
            return false;
        }
        out = raw.substr(hdr_end + 4);
        return true;
    }

    static std::string extract_tag_text(std::string_view src, std::string_view tag) {
        std::string lower(src.size(), '\0');
        std::transform(src.begin(), src.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::string open = "<" + std::string(tag);
        std::string close = "</" + std::string(tag) + ">";
        size_t p = lower.find(open);
        if (p == std::string::npos) return "";
        size_t gt = lower.find('>', p);
        if (gt == std::string::npos) return "";
        size_t e = lower.find(close, gt + 1);
        if (e == std::string::npos) return "";
        std::string val(src.substr(gt + 1, e - gt - 1));
        // Unwrap CDATA if present
        if (val.rfind("<![CDATA[", 0) == 0 && val.size() >= 12 && val.substr(val.size() - 3) == "]]>") {
            val = val.substr(9, val.size() - 12);
        }
        return val;
    }

    static void erase_block_ci(std::string& s, std::string_view open_pat, std::string_view close_pat) {
        while (true) {
            std::string lower(s.size(), '\0');
            std::transform(s.begin(), s.end(), lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            size_t a = lower.find(open_pat);
            if (a == std::string::npos) break;
            size_t b = lower.find(close_pat, a);
            if (b == std::string::npos) {
                s.erase(a);
                break;
            }
            s.erase(a, (b + close_pat.size()) - a);
        }
    }

    static std::string strip_tags(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        bool in_tag = false;
        bool last_space = true;
        for (size_t i = 0; i < s.size(); ++i) {
            char c = s[i];
            if (c == '<') { in_tag = true; continue; }
            if (c == '>') {
                in_tag = false;
                if (!last_space) { out.push_back(' '); last_space = true; }
                continue;
            }
            if (!in_tag) {
                if (c == '&') {
                    std::string_view rem = s.substr(i);
                    if (rem.rfind("&amp;", 0) == 0) { out.push_back('&'); i += 4; last_space = false; continue; }
                    if (rem.rfind("&lt;", 0) == 0)  { out.push_back('<'); i += 3; last_space = false; continue; }
                    if (rem.rfind("&gt;", 0) == 0)  { out.push_back('>'); i += 3; last_space = false; continue; }
                    if (rem.rfind("&quot;", 0) == 0){ out.push_back('"'); i += 5; last_space = false; continue; }
                }
                if (std::isspace(static_cast<unsigned char>(c))) {
                    if (!last_space) { out.push_back(' '); last_space = true; }
                } else {
                    out.push_back(c);
                    last_space = false;
                }
            }
        }
        if (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    static std::string resolve_url(std::string_view base_url, std::string_view href) {
        if (href.empty() || href[0] == '#' || href.rfind("javascript:", 0) == 0 || href.rfind("mailto:", 0) == 0) {
            return "";
        }
        if (href.rfind("http://", 0) == 0 || href.rfind("https://", 0) == 0) {
            return std::string(href);
        }
        if (base_url.empty()) return "";
        size_t scheme = base_url.find("://");
        if (scheme == std::string_view::npos) return "";
        size_t slash = base_url.find('/', scheme + 3);
        std::string origin(slash == std::string_view::npos ? base_url : base_url.substr(0, slash));
        if (href[0] == '/') return origin + std::string(href);
        return origin + "/" + std::string(href);
    }
};

// RFC 9309 robots.txt parser & per-host politeness / disallow rule cache
struct RobotsTxtPolicy {
    std::vector<std::string> allow_prefixes;
    std::vector<std::string> disallow_prefixes;
    std::vector<std::string> sitemaps;
    double crawl_delay_sec = 0.25;

    static RobotsTxtPolicy parse(std::string_view txt) {
        RobotsTxtPolicy pol;
        std::istringstream iss{std::string(txt)};
        std::string line;
        bool applies = false;

        auto trim = [](std::string s) {
            size_t hash = s.find('#');
            if (hash != std::string::npos) s.erase(hash);
            size_t a = 0;
            while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
            size_t b = s.size();
            while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
            return s.substr(a, b - a);
        };

        while (std::getline(iss, line)) {
            line = trim(std::move(line));
            if (line.empty()) continue;
            size_t colon = line.find(':');
            if (colon == std::string::npos) continue;

            std::string key = trim(line.substr(0, colon));
            std::string val = trim(line.substr(colon + 1));
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            if (key == "user-agent") {
                std::string lv = val;
                std::transform(lv.begin(), lv.end(), lv.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                applies = (lv == "*" || lv.find("mousesearch") != std::string::npos || lv.find("mouse") != std::string::npos);
            } else if (key == "sitemap" && !val.empty()) {
                pol.sitemaps.push_back(val);
            } else if (applies) {
                if (key == "disallow" && !val.empty()) {
                    pol.disallow_prefixes.push_back(val);
                } else if (key == "allow" && !val.empty()) {
                    pol.allow_prefixes.push_back(val);
                } else if (key == "crawl-delay") {
                    try { pol.crawl_delay_sec = std::clamp(std::stod(val), 0.05, 10.0); } catch (...) {}
                }
            }
        }
        return pol;
    }

    static bool match_rule(std::string_view pattern, std::string_view path) {
        if (pattern.empty()) return false;
        bool end_anchor = (pattern.back() == '$');
        if (end_anchor) pattern.remove_suffix(1);

        size_t pi = 0, ti = 0;
        size_t star_p = std::string_view::npos, star_t = 0;
        while (ti < path.size()) {
            if (!end_anchor && pi == pattern.size()) return true;
            if (pi < pattern.size() && pattern[pi] == '*') {
                star_p = pi++;
                star_t = ti;
            } else if (pi < pattern.size() && pattern[pi] == path[ti]) {
                ++pi;
                ++ti;
            } else if (star_p != std::string_view::npos) {
                pi = star_p + 1;
                ti = ++star_t;
            } else {
                return false;
            }
        }
        while (pi < pattern.size() && pattern[pi] == '*') ++pi;
        return pi == pattern.size();
    }

    bool is_allowed(std::string_view url) const {
        size_t scheme = url.find("://");
        size_t path_pos = (scheme == std::string_view::npos) ? url.find('/') : url.find('/', scheme + 3);
        std::string_view path = (path_pos == std::string_view::npos) ? "/" : url.substr(path_pos);

        size_t best_allow = 0;
        for (const auto& a : allow_prefixes) {
            if (match_rule(a, path)) best_allow = std::max(best_allow, a.size());
        }
        size_t best_disallow = 0;
        for (const auto& d : disallow_prefixes) {
            if (match_rule(d, path)) best_disallow = std::max(best_disallow, d.size());
        }
        return best_allow >= best_disallow;
    }
};

class RobotsTxtCache {
public:
    bool check_url(const std::string& url, double* delay_out = nullptr) {
        size_t scheme = url.find("://");
        if (scheme == std::string::npos) return true;
        size_t slash = url.find('/', scheme + 3);
        std::string origin = (slash == std::string::npos) ? url : url.substr(0, slash);

        RobotsTxtPolicy pol;
        bool found = false;
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = policies_.find(origin);
            if (it != policies_.end()) {
                pol = it->second;
                found = true;
            }
        }
        if (!found) {
            std::string body, err;
            if (WebExtractor::fetch_url(origin + "/robots.txt", body, err)) {
                pol = RobotsTxtPolicy::parse(body);
            }
            std::lock_guard<std::mutex> lk(mu_);
            policies_[origin] = pol;
        }
        if (delay_out) *delay_out = pol.crawl_delay_sec;
        return pol.is_allowed(url);
    }

private:
    std::mutex mu_;
    std::unordered_map<std::string, RobotsTxtPolicy> policies_;
};

} // namespace mouse
