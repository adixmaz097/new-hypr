#pragma once

#include "mouse/tokenizer.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mouse {

// Papers #6 & #7: Matryoshka Representation Learning (NeurIPS'22) + QAMA (CIKM'25)
// Nested 128-dim semantic embeddings (valid at prefixes m = 32, 64, 128),
// quantized to 2-bit codes via EMA-adapted quartile thresholds and searched
// with QAMA's Codebook_{2->3} thermometer bit-packing + hardware XOR+POPCOUNT.
struct QamaCode {
    std::array<uint64_t, 4> packed_2bit{};  // 128 * 2 bits = 256 bits (32 bytes storage!)
    std::array<uint64_t, 6> expanded_3bit{}; // 128 * 3 bits = 384 bits for 1-cycle XOR+POPCOUNT L1 distance
};

class QamaMrlEmbedder {
public:
    static constexpr size_t FULL_DIM = 128;

    QamaMrlEmbedder() {
        // Initialize balanced Gaussian quartile thresholds for unit-variance slice normalized vectors
        for (size_t j = 0; j < FULL_DIM; ++j) {
            theta_[j] = {-0.6745f, 0.0f, 0.6745f};
        }
    }

    // Generate nested 128-dim continuous vector where early dimensions [0..32) hold coarse
    // high-density concept semantics, [32..64) hold phrase/stem semantics, and [64..128) hold
    // fine character 4-gram morphology. Each nested slice is independently unit-variance normalized.
    std::array<float, FULL_DIM> embed_continuous(std::string_view text) const {
        std::array<float, FULL_DIM> z{};
        auto raw_tokens = TextProcessor::tokenize(text, true, true);
        if (raw_tokens.empty()) return z;

        // Also map synonyms/concepts via SPLATE-style adapter so semantically related texts align
        // even with zero lexical overlap (e.g., "fast memory" <-> "low latency ram lightweight").
        auto expanded = TextProcessor::expand_sparse_query(raw_tokens);

        // Slice 0 [0..32): High-density semantic concept & expanded token projections (coarse MRL prefix)
        for (const auto& [term, weight] : expanded) {
            uint64_t h = splitmix64(fnv1a(term) ^ 0xA5A55A5AF0F00F0FULL);
            for (size_t d = 0; d < 32; ++d) {
                uint64_t hd = splitmix64(h + d * 0x9E3779B97F4A7C15ULL);
                float sign = (hd & 1ULL) ? 1.0f : -1.0f;
                float scale = 0.5f + 0.5f * static_cast<float>((hd >> 8) & 0xFF) / 255.0f;
                z[d] += sign * weight * scale;
            }
        }
        normalize_slice(z, 0, 32);

        // Slice 1 [32..64): Stem + expanded concept + adjacent token-bigram projections (medium MRL slice)
        for (const auto& [term, weight] : expanded) {
            project_hash_into(z, 32, 64, fnv1a(term), weight);
        }
        for (size_t i = 0; i + 1 < raw_tokens.size(); ++i) {
            uint64_t h_bi = splitmix64(fnv1a(raw_tokens[i]) ^ (fnv1a(raw_tokens[i + 1]) * 0x100000001b3ULL));
            project_hash_into(z, 32, 64, h_bi, 0.75f);
        }
        normalize_slice(z, 32, 64);

        // Slice 2 [64..128): Fine character 4-gram + stem projections for subword & typo resilience
        for (const auto& [term, weight] : expanded) {
            std::string padded = "<" + term + ">";
            for (size_t k = 0; k + 3 <= padded.size(); ++k) {
                uint64_t hg = fnv1a(std::string_view(padded).substr(k, std::min<size_t>(4, padded.size() - k)));
                project_hash_into(z, 64, 128, hg, 0.6f * weight);
            }
        }
        normalize_slice(z, 64, 128);

        return z;
    }

    // QAMA Section 3.1: EMA threshold adaptation from corpus batch quantiles
    void adapt_thresholds(const std::vector<std::array<float, FULL_DIM>>& corpus_vecs, float momentum = 0.75f) {
        if (corpus_vecs.size() < 8) return;
        std::vector<float> col(corpus_vecs.size());
        for (size_t j = 0; j < FULL_DIM; ++j) {
            for (size_t i = 0; i < corpus_vecs.size(); ++i) {
                col[i] = corpus_vecs[i][j];
            }
            std::sort(col.begin(), col.end());
            float q25 = col[col.size() / 4];
            float q50 = col[col.size() / 2];
            float q75 = col[(col.size() * 3) / 4];
            theta_[j][0] = momentum * theta_[j][0] + (1.0f - momentum) * q25;
            theta_[j][1] = momentum * theta_[j][1] + (1.0f - momentum) * q50;
            theta_[j][2] = momentum * theta_[j][2] + (1.0f - momentum) * q75;
        }
    }

    // QAMA Section 3.1 + 3.5: 2-bit discretization + Codebook_{2->3} bit-packing
    // Codebook_{2->3}: 0 -> 000, 1 -> 001, 2 -> 011, 3 -> 111
    QamaCode quantize(const std::array<float, FULL_DIM>& z) const {
        QamaCode out{};
        static constexpr uint64_t codebook_2to3[4] = {0b000ULL, 0b001ULL, 0b011ULL, 0b111ULL};

        for (size_t j = 0; j < FULL_DIM; ++j) {
            uint64_t q = 0;
            if (z[j] > theta_[j][0]) ++q;
            if (z[j] > theta_[j][1]) ++q;
            if (z[j] > theta_[j][2]) ++q;

            // Pack 2-bit representation (32 dims per uint64_t)
            size_t word2 = j / 32;
            size_t shift2 = (j % 32) * 2;
            out.packed_2bit[word2] |= (q << shift2);

            // Pack 3-bit thermometer representation (384 bits across 6 uint64_t words)
            uint64_t c3 = codebook_2to3[q];
            size_t bit_pos = j * 3;
            for (size_t b = 0; b < 3; ++b) {
                if (c3 & (1ULL << b)) {
                    size_t bp = bit_pos + b;
                    out.expanded_3bit[bp >> 6] |= (1ULL << (bp & 63));
                }
            }
        }
        return out;
    }

    QamaCode encode_text(std::string_view text) const {
        return quantize(embed_continuous(text));
    }

    // Pure bitwise XOR + POPCOUNT similarity at nested Matryoshka dimension m in {32, 64, 128}
    // Zero floating-point multiplications in the inner loop!
    static float similarity(const QamaCode& a, const QamaCode& b, uint32_t mrl_dims = 128) {
        uint32_t dims = (mrl_dims <= 32) ? 32 : (mrl_dims <= 64 ? 64 : 128);
        uint32_t total_bits = dims * 3;
        uint32_t full_words = total_bits / 64;
        uint32_t rem_bits = total_bits % 64;

        uint32_t hamming = 0;
        for (uint32_t w = 0; w < full_words; ++w) {
            hamming += static_cast<uint32_t>(std::popcount(a.expanded_3bit[w] ^ b.expanded_3bit[w]));
        }
        if (rem_bits > 0) {
            uint64_t mask = (1ULL << rem_bits) - 1ULL;
            hamming += static_cast<uint32_t>(std::popcount((a.expanded_3bit[full_words] ^ b.expanded_3bit[full_words]) & mask));
        }

        // Exact random expectation for uniform 2-bit thermometer codes is E[|qa - qb|]/3 = 1.25/3 = 5/12,
        // so 1 - hamming/total_bits has random baseline 7/12 = 0.583333f.
        float raw = 1.0f - static_cast<float>(hamming) / static_cast<float>(total_bits);
        return std::clamp((raw - 0.583333f) / 0.416667f, 0.0f, 1.0f);
    }

private:
    std::array<std::array<float, 3>, FULL_DIM> theta_{};

    static uint64_t fnv1a(std::string_view sv) {
        uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : sv) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

    static uint64_t splitmix64(uint64_t x) {
        x += 0x9e3779b97f4a7c15ULL;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    }

    static void project_hash_into(std::array<float, FULL_DIM>& z, size_t lo, size_t hi, uint64_t seed, float w) {
        size_t span = hi - lo;
        for (int k = 0; k < 4; ++k) {
            uint64_t h = splitmix64(seed + static_cast<uint64_t>(k) * 0x517cc1b727220a95ULL);
            size_t idx = lo + static_cast<size_t>(h % span);
            float sign = (h & (1ULL << 16)) ? 1.0f : -1.0f;
            z[idx] += sign * w;
        }
    }

    static void normalize_slice(std::array<float, FULL_DIM>& z, size_t lo, size_t hi) {
        float mean = 0.0f;
        for (size_t i = lo; i < hi; ++i) mean += z[i];
        mean /= static_cast<float>(hi - lo);

        float var = 0.0f;
        for (size_t i = lo; i < hi; ++i) {
            float d = z[i] - mean;
            var += d * d;
        }
        var /= static_cast<float>(hi - lo);
        float inv_std = 1.0f / std::sqrt(var + 1e-6f);
        for (size_t i = lo; i < hi; ++i) {
            z[i] = (z[i] - mean) * inv_std;
        }
    }
};

} // namespace mouse
