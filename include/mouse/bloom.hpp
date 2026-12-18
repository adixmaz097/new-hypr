#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace mouse {

// Paper #2: Proof (IEEE WI'06) — 512-bit Bloom Filter content summary per document & per peer.
struct BloomSummary {
    static constexpr size_t NUM_WORDS = 8;
    static constexpr size_t NUM_BITS = NUM_WORDS * 64; // 512 bits
    static constexpr size_t NUM_HASHES = 4;

    std::array<uint64_t, NUM_WORDS> words{};
    uint32_t inserted_count = 0;

    static std::pair<uint64_t, uint64_t> hash_pair(std::string_view key) {
        uint64_t h1 = 14695981039346656037ULL;
        for (unsigned char c : key) {
            h1 ^= c;
            h1 *= 1099511628211ULL;
        }
        uint64_t h2 = h1 ^ (h1 >> 30);
        h2 *= 0xbf58476d1ce4e5b9ULL;
        h2 ^= (h2 >> 27);
        h2 *= 0x94d049bb133111ebULL;
        h2 ^= (h2 >> 31);
        if (h2 == 0) h2 = 0x9e3779b97f4a7c15ULL;
        return {h1, h2};
    }

    void add(std::string_view key) {
        auto [h1, h2] = hash_pair(key);
        for (size_t i = 0; i < NUM_HASHES; ++i) {
            size_t bit = static_cast<size_t>((h1 + i * h2) % NUM_BITS);
            words[bit >> 6] |= (1ULL << (bit & 63));
        }
        ++inserted_count;
    }

    bool might_contain(std::string_view key) const {
        auto [h1, h2] = hash_pair(key);
        for (size_t i = 0; i < NUM_HASHES; ++i) {
            size_t bit = static_cast<size_t>((h1 + i * h2) % NUM_BITS);
            if ((words[bit >> 6] & (1ULL << (bit & 63))) == 0ULL) {
                return false;
            }
        }
        return true;
    }

    bool might_contain_all(const std::vector<std::string>& terms) const {
        for (const auto& t : terms) {
            if (!might_contain(t)) return false;
        }
        return true;
    }

    // Proof Section IV-A(3): Bloom filter precision = 1 - false_positive_prob
    float precision() const {
        if (inserted_count == 0) return 1.0f;
        double m = static_cast<double>(NUM_BITS);
        double p = static_cast<double>(NUM_HASHES);
        double n = static_cast<double>(inserted_count);
        double fp = std::pow(1.0 - std::pow(1.0 - 1.0 / m, p * n), p);
        double pre = 1.0 - fp;
        return static_cast<float>(pre < 0.0 ? 0.0 : (pre > 1.0 ? 1.0 : pre));
    }

    uint32_t popcount() const {
        uint32_t c = 0;
        for (uint64_t w : words) c += static_cast<uint32_t>(std::popcount(w));
        return c;
    }

    void merge_or(const BloomSummary& other) {
        for (size_t i = 0; i < NUM_WORDS; ++i) {
            words[i] |= other.words[i];
        }
        inserted_count += other.inserted_count;
    }

    // Bitwise Jaccard overlap in [0, 1] — used by MINERVA overlap-aware peer selection
    float overlap_ratio(const BloomSummary& other) const {
        uint32_t inter = 0;
        uint32_t uni = 0;
        for (size_t i = 0; i < NUM_WORDS; ++i) {
            inter += static_cast<uint32_t>(std::popcount(words[i] & other.words[i]));
            uni += static_cast<uint32_t>(std::popcount(words[i] | other.words[i]));
        }
        return uni == 0 ? 0.0f : static_cast<float>(inter) / static_cast<float>(uni);
    }

    std::string to_hex() const {
        std::ostringstream os;
        os << std::hex << std::setfill('0');
        for (uint64_t w : words) {
            os << std::setw(16) << w;
        }
        return os.str();
    }

    static BloomSummary from_hex(std::string_view hex, uint32_t n = 0) {
        BloomSummary b;
        b.inserted_count = n;
        for (size_t i = 0; i < NUM_WORDS && (i + 1) * 16 <= hex.size(); ++i) {
            std::string sub(hex.substr(i * 16, 16));
            b.words[i] = std::stoull(sub, nullptr, 16);
        }
        return b;
    }
};

} // namespace mouse
