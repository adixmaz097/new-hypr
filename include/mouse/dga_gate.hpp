#pragma once

#include "mouse/tokenizer.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace mouse {

// Discrete Gate Architecture (DGA / DiffLogic) — Mishra (2026) & Petersen et al. (NeurIPS 2022)
// Differentiable 16-operator Boolean logic gate network with continuous T-norm relaxation,
// analytical softmax backpropagation, post-training 4-bit argmax discretization, and
// 64-parallel uint64_t zero-MAC hardware inference.
class DgaCircuit {
public:
    struct Layer {
        size_t in_dim = 0;
        size_t out_dim = 0;
        std::vector<uint16_t> wire_u;
        std::vector<uint16_t> wire_v;
        std::vector<std::array<float, 16>> logits;
        std::vector<std::array<float, 16>> adam_m;
        std::vector<std::array<float, 16>> adam_v;
        std::vector<uint8_t> discrete_ops; // Post-collapse 4-bit operator IDs (0..15)
    };

    static constexpr const char* op_name(uint8_t op) {
        constexpr const char* names[16] = {
            "FALSE", "AND", "A&~B", "A", "~A&B", "B", "XOR", "OR",
            "NOR", "XNOR", "~B", "B=>A", "~A", "A=>B", "NAND", "TRUE"
        };
        return names[op & 0xF];
    }

    // Section 6.1: Exact Zero-MAC 64-parallel Bitwise Execution Kernel
    static inline uint64_t evalBitwiseGate64(uint8_t op, uint64_t a, uint64_t b) {
        switch (op & 0xF) {
            case 0:  return 0ULL;
            case 1:  return a & b;
            case 2:  return a & (~b);
            case 3:  return a;
            case 4:  return (~a) & b;
            case 5:  return b;
            case 6:  return a ^ b;
            case 7:  return a | b;
            case 8:  return ~(a | b);
            case 9:  return ~(a ^ b);
            case 10: return ~b;
            case 11: return (~b) | a;
            case 12: return ~a;
            case 13: return (~a) | b;
            case 14: return ~(a & b);
            case 15: return ~0ULL;
            default: return 0ULL;
        }
    }

    // Section 3.1: Continuous T-norm relaxation & exact partial derivatives
    static inline void eval_continuous_all16(float A, float B,
                                             std::array<float, 16>& f,
                                             std::array<float, 16>& df_dA,
                                             std::array<float, 16>& df_dB) {
        float AB = A * B;
        f[0]  = 0.0f;                 df_dA[0]  = 0.0f;          df_dB[0]  = 0.0f;
        f[1]  = AB;                   df_dA[1]  = B;             df_dB[1]  = A;
        f[2]  = A - AB;               df_dA[2]  = 1.0f - B;      df_dB[2]  = -A;
        f[3]  = A;                    df_dA[3]  = 1.0f;          df_dB[3]  = 0.0f;
        f[4]  = B - AB;               df_dA[4]  = -B;            df_dB[4]  = 1.0f - A;
        f[5]  = B;                    df_dA[5]  = 0.0f;          df_dB[5]  = 1.0f;
        f[6]  = A + B - 2.0f * AB;    df_dA[6]  = 1.0f - 2.0f*B; df_dB[6]  = 1.0f - 2.0f*A;
        f[7]  = A + B - AB;           df_dA[7]  = 1.0f - B;      df_dB[7]  = 1.0f - A;
        f[8]  = 1.0f - (A + B - AB);  df_dA[8]  = B - 1.0f;      df_dB[8]  = A - 1.0f;
        f[9]  = 1.0f - (A + B - 2.0f*AB); df_dA[9] = 2.0f*B - 1.0f; df_dB[9] = 2.0f*A - 1.0f;
        f[10] = 1.0f - B;             df_dA[10] = 0.0f;          df_dB[10] = -1.0f;
        f[11] = 1.0f - B + AB;        df_dA[11] = B;             df_dB[11] = A - 1.0f;
        f[12] = 1.0f - A;             df_dA[12] = -1.0f;         df_dB[12] = 0.0f;
        f[13] = 1.0f - A + AB;        df_dA[13] = B - 1.0f;      df_dB[13] = A;
        f[14] = 1.0f - AB;            df_dA[14] = -B;            df_dB[14] = -A;
        f[15] = 1.0f;                 df_dA[15] = 0.0f;          df_dB[15] = 0.0f;
    }

    void build(const std::vector<size_t>& dims, uint32_t seed = 42) {
        layers_.clear();
        std::mt19937 rng(seed);
        std::normal_distribution<float> wdist(0.0f, 0.25f);

        for (size_t l = 0; l + 1 < dims.size(); ++l) {
            Layer layer;
            layer.in_dim = dims[l];
            layer.out_dim = dims[l + 1];
            layer.wire_u.resize(layer.out_dim);
            layer.wire_v.resize(layer.out_dim);
            layer.logits.resize(layer.out_dim);
            layer.adam_m.assign(layer.out_dim, std::array<float, 16>{});
            layer.adam_v.assign(layer.out_dim, std::array<float, 16>{});
            layer.discrete_ops.assign(layer.out_dim, 3);

            for (size_t j = 0; j < layer.out_dim; ++j) {
                layer.wire_u[j] = static_cast<uint16_t>((j * 3 + l) % layer.in_dim);
                uint16_t v = static_cast<uint16_t>((rng() % layer.in_dim));
                if (v == layer.wire_u[j] && layer.in_dim > 1) {
                    v = static_cast<uint16_t>((v + 1) % layer.in_dim);
                }
                layer.wire_v[j] = v;
                for (int k = 0; k < 16; ++k) {
                    layer.logits[j][k] = wdist(rng);
                }
                // Slight pass-through bias as recommended by Petersen et al. for deep gradient flow
                layer.logits[j][3] += 0.6f;
            }
            layers_.push_back(std::move(layer));
        }
        discretize();
    }

    // Train binary classifier (group-sum average of final layer gates -> target in {0, 1})
    float train_binary(const std::vector<std::vector<float>>& X,
                       const std::vector<float>& y,
                       size_t epochs = 90,
                       float lr = 0.08f) {
        if (layers_.empty() || X.empty()) return 0.0f;

        for (size_t ep = 1; ep <= epochs; ++ep) {
            std::vector<std::vector<std::array<float, 16>>> grad_w(layers_.size());
            for (size_t l = 0; l < layers_.size(); ++l) {
                grad_w[l].assign(layers_[l].out_dim, std::array<float, 16>{});
            }

            for (size_t s = 0; s < X.size(); ++s) {
                // Forward pass storing layer activations
                std::vector<std::vector<float>> acts(layers_.size() + 1);
                acts[0] = X[s];

                std::vector<std::vector<std::array<float, 16>>> probs(layers_.size());
                for (size_t l = 0; l < layers_.size(); ++l) {
                    const auto& L = layers_[l];
                    acts[l + 1].resize(L.out_dim);
                    probs[l].resize(L.out_dim);
                    for (size_t j = 0; j < L.out_dim; ++j) {
                        float max_w = *std::max_element(L.logits[j].begin(), L.logits[j].end());
                        float sum_exp = 0.0f;
                        for (int k = 0; k < 16; ++k) {
                            probs[l][j][k] = std::exp(L.logits[j][k] - max_w);
                            sum_exp += probs[l][j][k];
                        }
                        for (int k = 0; k < 16; ++k) probs[l][j][k] /= sum_exp;

                        float A = acts[l][L.wire_u[j]];
                        float B = acts[l][L.wire_v[j]];
                        std::array<float, 16> fk{}, dA{}, dB{};
                        eval_continuous_all16(A, B, fk, dA, dB);

                        float yj = 0.0f;
                        for (int k = 0; k < 16; ++k) yj += probs[l][j][k] * fk[k];
                        acts[l + 1][j] = yj;
                    }
                }

                // Group-sum prediction = mean of final gate outputs in [0, 1]
                const auto& out_vec = acts.back();
                float pred = 0.0f;
                for (float v : out_vec) pred += v;
                pred /= static_cast<float>(out_vec.size());

                // MSE gradient dL/dy_last
                float d_pred = 2.0f * (pred - y[s]) / static_cast<float>(out_vec.size() * X.size());
                std::vector<float> delta(out_vec.size(), d_pred);

                // Analytical backward pass (Section 4.2)
                for (int l = static_cast<int>(layers_.size()) - 1; l >= 0; --l) {
                    const auto& L = layers_[l];
                    std::vector<float> prev_delta(L.in_dim, 0.0f);

                    for (size_t j = 0; j < L.out_dim; ++j) {
                        float dj = delta[j];
                        float A = acts[l][L.wire_u[j]];
                        float B = acts[l][L.wire_v[j]];
                        float yj = acts[l + 1][j];
                        std::array<float, 16> fk{}, dA{}, dB{};
                        eval_continuous_all16(A, B, fk, dA, dB);

                        float gA = 0.0f, gB = 0.0f;
                        for (int k = 0; k < 16; ++k) {
                            float pk = probs[l][j][k];
                            grad_w[l][j][k] += dj * pk * (fk[k] - yj);
                            gA += pk * dA[k];
                            gB += pk * dB[k];
                        }
                        prev_delta[L.wire_u[j]] += dj * gA;
                        prev_delta[L.wire_v[j]] += dj * gB;
                    }
                    delta = std::move(prev_delta);
                }
            }

            // Adam parameter update
            float beta1 = 0.9f, beta2 = 0.999f, eps = 1e-8f;
            float bc1 = 1.0f - std::pow(beta1, static_cast<float>(ep));
            float bc2 = 1.0f - std::pow(beta2, static_cast<float>(ep));

            for (size_t l = 0; l < layers_.size(); ++l) {
                auto& L = layers_[l];
                for (size_t j = 0; j < L.out_dim; ++j) {
                    for (int k = 0; k < 16; ++k) {
                        float g = grad_w[l][j][k];
                        L.adam_m[j][k] = beta1 * L.adam_m[j][k] + (1.0f - beta1) * g;
                        L.adam_v[j][k] = beta2 * L.adam_v[j][k] + (1.0f - beta2) * g * g;
                        float m_hat = L.adam_m[j][k] / bc1;
                        float v_hat = L.adam_v[j][k] / bc2;
                        L.logits[j][k] -= lr * m_hat / (std::sqrt(v_hat) + eps);
                    }
                }
            }
        }

        discretize();

        // Evaluate post-collapse discrete Boolean accuracy!
        size_t correct = 0;
        for (size_t s = 0; s < X.size(); ++s) {
            uint64_t in_mask = 0;
            for (size_t i = 0; i < X[s].size() && i < 64; ++i) {
                if (X[s][i] >= 0.5f) in_mask |= (1ULL << i);
            }
            float score = infer_single_discrete(in_mask);
            bool pred_label = (score >= 0.5f);
            bool true_label = (y[s] >= 0.5f);
            if (pred_label == true_label) ++correct;
        }
        last_discrete_accuracy_ = static_cast<float>(correct) / static_cast<float>(X.size());
        return last_discrete_accuracy_;
    }

    // Section 5: Quantum Collapse — collapse 16 float logits into 4-bit operator ID (128x compression)
    void discretize() {
        op_histogram_.fill(0);
        total_gates_ = 0;
        for (auto& L : layers_) {
            for (size_t j = 0; j < L.out_dim; ++j) {
                auto it = std::max_element(L.logits[j].begin(), L.logits[j].end());
                uint8_t best_op = static_cast<uint8_t>(std::distance(L.logits[j].begin(), it));
                L.discrete_ops[j] = best_op;
                ++op_histogram_[best_op];
                ++total_gates_;
            }
        }
    }

    // Evaluate up to 64 independent samples in parallel using 64-bit integer registers (Zero FLOPs!)
    // batch_inputs[feature_idx] holds 1 bit per sample s in {0..batch_size-1}.
    std::array<float, 64> infer_batch64(const std::vector<uint64_t>& batch_inputs, size_t batch_size) const {
        std::array<float, 64> scores{};
        if (layers_.empty()) return scores;

        std::vector<uint64_t> cur = batch_inputs;
        for (const auto& L : layers_) {
            std::vector<uint64_t> next(L.out_dim);
            for (size_t j = 0; j < L.out_dim; ++j) {
                next[j] = evalBitwiseGate64(L.discrete_ops[j], cur[L.wire_u[j]], cur[L.wire_v[j]]);
            }
            cur = std::move(next);
        }

        float inv_out = 1.0f / static_cast<float>(cur.size());
        for (size_t s = 0; s < batch_size && s < 64; ++s) {
            uint32_t ones = 0;
            uint64_t bit = (1ULL << s);
            for (uint64_t w : cur) {
                if (w & bit) ++ones;
            }
            scores[s] = static_cast<float>(ones) * inv_out;
        }
        return scores;
    }

    float infer_single_discrete(uint64_t feature_bits) const {
        if (layers_.empty()) return 0.0f;
        size_t in_dim = layers_[0].in_dim;
        std::vector<uint64_t> batch_in(in_dim, 0ULL);
        for (size_t i = 0; i < in_dim && i < 64; ++i) {
            if (feature_bits & (1ULL << i)) batch_in[i] = 1ULL;
        }
        return infer_batch64(batch_in, 1)[0];
    }

    size_t total_gates() const { return total_gates_; }
    size_t packed_footprint_bytes() const { return (total_gates_ + 1) / 2; } // 4 bits per gate!
    float discrete_accuracy() const { return last_discrete_accuracy_; }
    const std::array<uint32_t, 16>& op_histogram() const { return op_histogram_; }

private:
    std::vector<Layer> layers_;
    std::array<uint32_t, 16> op_histogram_{};
    size_t total_gates_ = 0;
    float last_discrete_accuracy_ = 0.0f;
};

// Search-specific DGA Engine: Web Spam Filter + Query Intent Classifier
class DgaSearchGates {
public:
    DgaSearchGates() {
        train_spam_circuit();
    }

    // Extract 16 binary web-quality/spam features into lower 16 bits of uint64_t
    static uint64_t extract_doc_features(std::string_view url, std::string_view title, std::string_view body) {
        uint64_t bits = 0ULL;
        auto set_bit = [&](int idx, bool cond) {
            if (cond) bits |= (1ULL << idx);
        };

        size_t caps = 0, alpha = 0, exclam = 0, digits_url = 0, hyphens_url = 0;
        for (unsigned char c : title) {
            if (std::isalpha(c)) { ++alpha; if (std::isupper(c)) ++caps; }
            if (c == '!') ++exclam;
        }
        for (unsigned char c : body) {
            if (std::isalpha(c)) { ++alpha; if (std::isupper(c)) ++caps; }
            if (c == '!') ++exclam;
            if (c == '$') exclam += 2;
        }
        for (unsigned char c : url) {
            if (std::isdigit(c)) ++digits_url;
            if (c == '-') ++hyphens_url;
        }

        std::string lower_all;
        lower_all.reserve(title.size() + body.size() + url.size() + 4);
        for (unsigned char c : url) lower_all.push_back(static_cast<char>(std::tolower(c)));
        lower_all.push_back(' ');
        for (unsigned char c : title) lower_all.push_back(static_cast<char>(std::tolower(c)));
        lower_all.push_back(' ');
        for (unsigned char c : body) lower_all.push_back(static_cast<char>(std::tolower(c)));

        static const std::vector<std::string> spam_words = {
            "casino", "jackpot", "free money", "100% guaranteed", "click here now",
            "buy cheap", "crypto giveaway", "double your", "instant loan", "seo backlink",
            "miracle cure", "winner", "bonus spin", "viagra"
        };
        size_t spam_kw_hits = 0;
        for (const auto& sw : spam_words) {
            if (lower_all.find(sw) != std::string::npos) ++spam_kw_hits;
        }

        auto toks = TextProcessor::tokenize(body, false, false);
        std::unordered_map<std::string, size_t> freq;
        size_t max_tf = 0;
        for (const auto& t : toks) {
            max_tf = std::max(max_tf, ++freq[t]);
        }
        float unique_ratio = toks.empty() ? 0.0f : static_cast<float>(freq.size()) / static_cast<float>(toks.size());
        float caps_ratio = alpha == 0 ? 0.0f : static_cast<float>(caps) / static_cast<float>(alpha);

        set_bit(0, spam_kw_hits >= 1);
        set_bit(1, spam_kw_hits >= 2);
        set_bit(2, spam_kw_hits >= 3);
        set_bit(3, caps_ratio > 0.24f);
        set_bit(4, exclam >= 3);
        set_bit(5, exclam >= 6);
        set_bit(6, hyphens_url >= 4);
        set_bit(7, digits_url >= 6);
        set_bit(8, toks.size() < 12);
        set_bit(9, unique_ratio < 0.42f && toks.size() >= 10);
        set_bit(10, toks.size() >= 10 && max_tf * 5 > toks.size()); // keyword stuffing
        set_bit(11, url.find(".xyz") != std::string_view::npos || url.find(".top") != std::string_view::npos ||
                    url.find("promo") != std::string_view::npos || url.find("spin") != std::string_view::npos);
        // Clean credibility signals
        set_bit(12, toks.size() >= 25 && unique_ratio >= 0.52f);
        set_bit(13, caps_ratio < 0.14f && exclam <= 1);
        set_bit(14, spam_kw_hits == 0);
        set_bit(15, url.find(".org") != std::string_view::npos || url.find(".edu") != std::string_view::npos ||
                    url.find("github.com") != std::string_view::npos || url.find("arxiv.org") != std::string_view::npos);
        return bits;
    }

    float score_spam(std::string_view url, std::string_view title, std::string_view body) const {
        uint64_t fbits = extract_doc_features(url, title, body);
        return spam_circuit_.infer_single_discrete(fbits);
    }

    // Classify query intent using fast bitwise rules + gate score
    std::string classify_query_intent(const QuerySpec& q) const {
        if (!q.filter_site.empty()) return "NAVIGATIONAL";
        static const std::unordered_set<std::string> code_terms = {
            "c++", "c++20", "rust", "simd", "popcount", "mmap", "socket", "code", "compiler", "binary"
        };
        static const std::unordered_set<std::string> research_terms = {
            "paper", "arxiv", "sigir", "neurips", "vldb", "theorem", "optimal", "matryoshka",
            "qama", "splate", "bmp", "minerva", "tres", "difflogic", "dga"
        };
        for (const auto& t : q.terms) {
            if (code_terms.count(t)) return "SYSTEMS_CODE";
            if (research_terms.count(t)) return "RESEARCH_IR";
        }
        return "GENERAL_WEB";
    }

    const DgaCircuit& spam_circuit() const { return spam_circuit_; }

private:
    DgaCircuit spam_circuit_;

    void train_spam_circuit() {
        spam_circuit_.build({16, 48, 32, 16}, 20261204U);

        std::vector<std::vector<float>> X;
        std::vector<float> y;

        // Synthesize diverse clean (label 0) and web-spam (label 1) binary feature vectors
        std::mt19937 rng(1337);
        for (int i = 0; i < 48; ++i) {
            std::vector<float> clean(16, 0.0f);
            clean[12] = (i % 4 != 0) ? 1.0f : 0.0f;
            clean[13] = (i % 5 != 0) ? 1.0f : 0.0f;
            clean[14] = 1.0f;
            clean[15] = (i % 2 == 0) ? 1.0f : 0.0f;
            if (i % 7 == 0) clean[6] = 1.0f; // occasional hyphenated clean blog URL
            if (i % 9 == 0) clean[8] = 1.0f; // occasional short clean note
            X.push_back(clean);
            y.push_back(0.0f);

            std::vector<float> spam(16, 0.0f);
            spam[0] = 1.0f;
            spam[1] = (i % 3 != 0) ? 1.0f : 0.0f;
            spam[2] = (i % 2 == 0) ? 1.0f : 0.0f;
            spam[3] = (i % 3 != 1) ? 1.0f : 0.0f;
            spam[4] = 1.0f;
            spam[5] = (i % 2 == 1) ? 1.0f : 0.0f;
            spam[6] = (i % 4 != 0) ? 1.0f : 0.0f;
            spam[9] = (i % 2 == 0) ? 1.0f : 0.0f;
            spam[10] = (i % 3 == 0) ? 1.0f : 0.0f;
            spam[11] = (i % 2 == 0) ? 1.0f : 0.0f;
            X.push_back(spam);
            y.push_back(1.0f);
        }

        spam_circuit_.train_binary(X, y, 110, 0.09f);
    }
};

} // namespace mouse
