#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mouse {

// ============================================================================
// Pure Zero-Dependency C++20 RFC 1951 DEFLATE + RFC 1950 Zlib + PKZIP Reader
// Enables real-world compressed PDF (/FlateDecode) and Office (.docx/.xlsx/.pptx/.odt/.epub)
// text extraction on Linux & Windows with zero external libraries (no zlib/libzip needed).
// ============================================================================
class DeflateZip {
public:
    static constexpr size_t MAX_INFLATE_BYTES = 8 * 1024 * 1024; // 8 MB zip-bomb safety cap

    struct HuffTable {
        static constexpr int MAX_BITS = 15;
        std::array<int, MAX_BITS + 1> count{};
        std::vector<int> symbols;

        bool build(const int* lengths, int num_syms) {
            count.fill(0);
            for (int i = 0; i < num_syms; ++i) {
                if (lengths[i] < 0 || lengths[i] > MAX_BITS) return false;
                ++count[lengths[i]];
            }
            if (count[0] == num_syms) {
                symbols.clear();
                return true;
            }
            int left = 1;
            for (int len = 1; len <= MAX_BITS; ++len) {
                left <<= 1;
                left -= count[len];
                if (left < 0) return false; // Over-subscribed tree
            }
            std::array<int, MAX_BITS + 1> offs{};
            offs[1] = 0;
            for (int len = 1; len < MAX_BITS; ++len) {
                offs[len + 1] = offs[len] + count[len];
            }
            symbols.assign(static_cast<size_t>(num_syms), 0);
            for (int sym = 0; sym < num_syms; ++sym) {
                if (lengths[sym] != 0) {
                    symbols[static_cast<size_t>(offs[lengths[sym]]++)] = sym;
                }
            }
            return true;
        }
    };

    class BitStream {
    public:
        explicit BitStream(std::string_view src)
            : data_(reinterpret_cast<const uint8_t*>(src.data())), size_(src.size()) {}

        bool read_bits(int n, uint32_t& out) {
            while (bit_cnt_ < n) {
                if (pos_ >= size_) return false;
                bit_buf_ |= static_cast<uint32_t>(data_[pos_++]) << bit_cnt_;
                bit_cnt_ += 8;
            }
            out = bit_buf_ & ((1U << n) - 1U);
            bit_buf_ >>= n;
            bit_cnt_ -= n;
            return true;
        }

        void align_byte() {
            bit_buf_ = 0;
            bit_cnt_ = 0;
        }

        bool read_bytes(uint8_t* dst, size_t len) {
            align_byte();
            if (pos_ + len > size_) return false;
            if (len > 0) std::memcpy(dst, data_ + pos_, len);
            pos_ += len;
            return true;
        }

        int decode_huff(const HuffTable& h) {
            if (h.symbols.empty()) return -1;
            int code = 0;
            int first = 0;
            int index = 0;
            for (int len = 1; len <= HuffTable::MAX_BITS; ++len) {
                uint32_t bit = 0;
                if (!read_bits(1, bit)) return -1;
                code |= static_cast<int>(bit);
                int cnt = h.count[static_cast<size_t>(len)];
                if (code - cnt < first) {
                    return h.symbols[static_cast<size_t>(index + (code - first))];
                }
                index += cnt;
                first += cnt;
                first <<= 1;
                code <<= 1;
            }
            return -1;
        }

    private:
        const uint8_t* data_ = nullptr;
        size_t size_ = 0;
        size_t pos_ = 0;
        uint32_t bit_buf_ = 0;
        int bit_cnt_ = 0;
    };

    // RFC 1951 raw DEFLATE stream -> uncompressed string
    static bool inflate_raw(std::string_view src, std::string& out, size_t max_out = MAX_INFLATE_BYTES) {
        out.clear();
        BitStream bs(src);

        constexpr std::array<int, 29> len_base = {
            3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
            35,43,51,59,67,83,99,115,131,163,195,227,258
        };
        constexpr std::array<int, 29> len_ext = {
            0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
            3,3,3,3,4,4,4,4,5,5,5,5,0
        };
        constexpr std::array<int, 30> dist_base = {
            1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
            257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
        };
        constexpr std::array<int, 30> dist_ext = {
            0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
            7,7,8,8,9,9,10,10,11,11,12,12,13,13
        };
        constexpr std::array<int, 19> cl_order = {
            16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
        };

        uint32_t bfinal = 0;
        do {
            uint32_t btype = 0;
            if (!bs.read_bits(1, bfinal) || !bs.read_bits(2, btype)) return false;
            if (btype == 3) return false;

            if (btype == 0) {
                uint8_t hdr[4]{};
                if (!bs.read_bytes(hdr, 4)) return false;
                uint16_t len = static_cast<uint16_t>(hdr[0] | (hdr[1] << 8));
                uint16_t nlen = static_cast<uint16_t>(hdr[2] | (hdr[3] << 8));
                if (static_cast<uint16_t>(len ^ 0xFFFFU) != nlen) return false;
                if (out.size() + len > max_out) return false;
                size_t old_sz = out.size();
                out.resize(old_sz + len);
                if (!bs.read_bytes(reinterpret_cast<uint8_t*>(out.data() + old_sz), len)) return false;
                continue;
            }

            HuffTable lit_tree, dist_tree;
            if (btype == 1) {
                std::array<int, 288> ll{};
                for (int i = 0; i <= 143; ++i) ll[static_cast<size_t>(i)] = 8;
                for (int i = 144; i <= 255; ++i) ll[static_cast<size_t>(i)] = 9;
                for (int i = 256; i <= 279; ++i) ll[static_cast<size_t>(i)] = 7;
                for (int i = 280; i <= 287; ++i) ll[static_cast<size_t>(i)] = 8;
                std::array<int, 32> dl{};
                dl.fill(5);
                if (!lit_tree.build(ll.data(), 288) || !dist_tree.build(dl.data(), 32)) return false;
            } else {
                uint32_t hlit_b = 0, hdist_b = 0, hclen_b = 0;
                if (!bs.read_bits(5, hlit_b) || !bs.read_bits(5, hdist_b) || !bs.read_bits(4, hclen_b)) {
                    return false;
                }
                int nlen_codes = static_cast<int>(hlit_b) + 257;
                int ndist_codes = static_cast<int>(hdist_b) + 1;
                int ncl_codes = static_cast<int>(hclen_b) + 4;
                if (nlen_codes > 286 || ndist_codes > 30) return false;

                std::array<int, 19> cl_lens{};
                for (int i = 0; i < ncl_codes; ++i) {
                    uint32_t v = 0;
                    if (!bs.read_bits(3, v)) return false;
                    cl_lens[static_cast<size_t>(cl_order[static_cast<size_t>(i)])] = static_cast<int>(v);
                }
                HuffTable cl_tree;
                if (!cl_tree.build(cl_lens.data(), 19)) return false;

                std::vector<int> lengths(static_cast<size_t>(nlen_codes + ndist_codes), 0);
                int idx = 0;
                while (idx < nlen_codes + ndist_codes) {
                    int sym = bs.decode_huff(cl_tree);
                    if (sym < 0) return false;
                    if (sym < 16) {
                        lengths[static_cast<size_t>(idx++)] = sym;
                    } else {
                        int rep_val = 0;
                        uint32_t rep_cnt = 0;
                        if (sym == 16) {
                            if (idx == 0 || !bs.read_bits(2, rep_cnt)) return false;
                            rep_val = lengths[static_cast<size_t>(idx - 1)];
                            rep_cnt += 3;
                        } else if (sym == 17) {
                            if (!bs.read_bits(3, rep_cnt)) return false;
                            rep_cnt += 3;
                        } else {
                            if (!bs.read_bits(7, rep_cnt)) return false;
                            rep_cnt += 11;
                        }
                        if (idx + static_cast<int>(rep_cnt) > nlen_codes + ndist_codes) return false;
                        while (rep_cnt-- > 0) lengths[static_cast<size_t>(idx++)] = rep_val;
                    }
                }
                if (!lit_tree.build(lengths.data(), nlen_codes) ||
                    !dist_tree.build(lengths.data() + nlen_codes, ndist_codes)) {
                    return false;
                }
            }

            // Decode LZ77 tokens until EOB (256)
            while (true) {
                int sym = bs.decode_huff(lit_tree);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (out.size() + 1 > max_out) return false;
                    out.push_back(static_cast<char>(sym));
                } else if (sym == 256) {
                    break;
                } else {
                    sym -= 257;
                    if (sym >= 29) return false;
                    uint32_t eb = 0;
                    if (!bs.read_bits(len_ext[static_cast<size_t>(sym)], eb)) return false;
                    size_t copy_len = static_cast<size_t>(len_base[static_cast<size_t>(sym)] + static_cast<int>(eb));

                    int dsym = bs.decode_huff(dist_tree);
                    if (dsym < 0 || dsym >= 30) return false;
                    uint32_t deb = 0;
                    if (!bs.read_bits(dist_ext[static_cast<size_t>(dsym)], deb)) return false;
                    size_t copy_dist = static_cast<size_t>(dist_base[static_cast<size_t>(dsym)] + static_cast<int>(deb));

                    if (copy_dist > out.size() || out.size() + copy_len > max_out) return false;
                    for (size_t k = 0; k < copy_len; ++k) {
                        char c = out[out.size() - copy_dist];
                        out.push_back(c);
                    }
                }
            }
        } while (bfinal == 0);

        return true;
    }

    // RFC 1950 Zlib stream (used in PDF /FlateDecode) -> uncompressed string
    static bool inflate_zlib(std::string_view src, std::string& out, size_t max_out = MAX_INFLATE_BYTES) {
        // Trim leading CR/LF that immediately follow PDF `stream` keyword
        while (!src.empty() && (src.front() == '\r' || src.front() == '\n')) src.remove_prefix(1);
        if (src.size() < 6) return false;

        uint8_t cmf = static_cast<uint8_t>(src[0]);
        uint8_t flg = static_cast<uint8_t>(src[1]);
        if ((cmf & 0x0FU) != 8U || ((static_cast<uint32_t>(cmf) * 256U + flg) % 31U) != 0U) {
            // Some PDF generators emit raw headless DEFLATE inside /FlateDecode
            return inflate_raw(src, out, max_out);
        }
        size_t hdr_len = (flg & 0x20U) ? 6 : 2;
        if (src.size() <= hdr_len) return false;
        return inflate_raw(src.substr(hdr_len), out, max_out);
    }

    // PKZIP Central-Directory reader (handles .docx, .xlsx, .pptx, .odt, .epub, including bit-3 streaming headers!)
    static bool extract_zip_entries(std::string_view zip_bytes,
                                    std::unordered_map<std::string, std::string>& entries_out,
                                    size_t max_total_bytes = MAX_INFLATE_BYTES) {
        entries_out.clear();
        if (zip_bytes.size() < 22) return false;

        auto rd16 = [&](size_t off) -> uint16_t {
            return static_cast<uint16_t>(static_cast<uint8_t>(zip_bytes[off]) |
                                         (static_cast<uint16_t>(static_cast<uint8_t>(zip_bytes[off + 1])) << 8));
        };
        auto rd32 = [&](size_t off) -> uint32_t {
            return static_cast<uint32_t>(static_cast<uint8_t>(zip_bytes[off])) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(zip_bytes[off + 1])) << 8) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(zip_bytes[off + 2])) << 16) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(zip_bytes[off + 3])) << 24);
        };

        // Locate End of Central Directory (0x06054b50) near end of archive
        size_t min_pos = (zip_bytes.size() > 65557) ? (zip_bytes.size() - 65557) : 0;
        size_t eocd = std::string_view::npos;
        for (size_t pos = zip_bytes.size() - 22; ; --pos) {
            if (rd32(pos) == 0x06054b50U) {
                eocd = pos;
                break;
            }
            if (pos == min_pos) break;
        }
        if (eocd == std::string_view::npos) return false;

        uint16_t cd_entries = rd16(eocd + 10);
        uint32_t cd_offset = rd32(eocd + 16);
        if (cd_offset >= zip_bytes.size()) return false;

        size_t cur = cd_offset;
        size_t total_unpacked = 0;

        for (uint16_t i = 0; i < cd_entries && cur + 46 <= zip_bytes.size(); ++i) {
            if (rd32(cur) != 0x02014b50U) break;
            uint16_t method = rd16(cur + 10);
            uint32_t comp_sz = rd32(cur + 20);
            uint32_t uncomp_sz = rd32(cur + 24);
            uint16_t name_len = rd16(cur + 28);
            uint16_t extra_len = rd16(cur + 30);
            uint16_t comment_len = rd16(cur + 32);
            uint32_t lfh_off = rd32(cur + 42);

            if (cur + 46 + name_len > zip_bytes.size()) break;
            std::string entry_name(zip_bytes.substr(cur + 46, name_len));
            cur += 46 + name_len + extra_len + comment_len;

            // Only unpack XML/HTML/text entries needed for document indexing
            bool relevant =
                entry_name.ends_with(".xml") || entry_name.ends_with(".xhtml") ||
                entry_name.ends_with(".html") || entry_name.ends_with(".htm") ||
                entry_name.ends_with(".opf") || entry_name.ends_with(".txt") ||
                entry_name.ends_with(".md");
            if (!relevant || uncomp_sz == 0 || total_unpacked + uncomp_sz > max_total_bytes) continue;

            if (lfh_off + 30 > zip_bytes.size() || rd32(lfh_off) != 0x04034b50U) continue;
            uint16_t l_name = rd16(lfh_off + 26);
            uint16_t l_extra = rd16(lfh_off + 28);
            size_t data_off = lfh_off + 30 + l_name + l_extra;
            if (data_off + comp_sz > zip_bytes.size()) continue;

            std::string_view payload = zip_bytes.substr(data_off, comp_sz);
            if (method == 0) {
                entries_out[entry_name] = std::string(payload);
                total_unpacked += payload.size();
            } else if (method == 8) {
                std::string unpacked;
                if (inflate_raw(payload, unpacked, max_total_bytes - total_unpacked)) {
                    total_unpacked += unpacked.size();
                    entries_out[entry_name] = std::move(unpacked);
                }
            }
        }
        return !entries_out.empty();
    }

    // Minimal Fixed-Huffman DEFLATE + Zlib + PKZIP encoder (for testing & lightweight archive export)
    static std::string deflate_fixed(std::string_view raw) {
        std::vector<uint8_t> out;
        uint32_t bit_buf = 0;
        int bit_cnt = 0;
        auto put_bits = [&](uint32_t val, int n) {
            bit_buf |= (val << bit_cnt);
            bit_cnt += n;
            while (bit_cnt >= 8) {
                out.push_back(static_cast<uint8_t>(bit_buf & 0xFFU));
                bit_buf >>= 8;
                bit_cnt -= 8;
            }
        };
        // Canonical fixed Huffman codes must be emitted MSB-first into the LSB bitstream
        auto put_huff = [&](uint32_t code, int len) {
            for (int b = len - 1; b >= 0; --b) {
                put_bits((code >> b) & 1U, 1);
            }
        };

        put_bits(1U, 1); // BFINAL = 1
        put_bits(1U, 2); // BTYPE = 01 (Fixed Huffman)
        for (unsigned char c : raw) {
            if (c <= 143) put_huff(0x30U + c, 8);
            else put_huff(0x190U + (c - 144), 9);
        }
        put_huff(0U, 7); // EOB symbol 256 (0000000)
        if (bit_cnt > 0) out.push_back(static_cast<uint8_t>(bit_buf & 0xFFU));
        return std::string(reinterpret_cast<const char*>(out.data()), out.size());
    }

    static std::string compress_zlib(std::string_view raw) {
        std::string def = deflate_fixed(raw);
        // Compute Adler-32 checksum per RFC 1950
        uint32_t s1 = 1, s2 = 0;
        for (unsigned char b : raw) {
            s1 = (s1 + b) % 65521U;
            s2 = (s2 + s1) % 65521U;
        }
        uint32_t adler = (s2 << 16) | s1;

        std::string res;
        res.reserve(def.size() + 6);
        res.push_back('\x78');
        res.push_back('\x9C'); // 0x789C = 30876 = 996 * 31
        res.append(def);
        res.push_back(static_cast<char>((adler >> 24) & 0xFFU));
        res.push_back(static_cast<char>((adler >> 16) & 0xFFU));
        res.push_back(static_cast<char>((adler >> 8) & 0xFFU));
        res.push_back(static_cast<char>(adler & 0xFFU));
        return res;
    }

    static std::string build_zip_archive(const std::vector<std::pair<std::string, std::string>>& files) {
        std::string zip;
        struct CdRec {
            std::string name;
            uint32_t crc;
            uint32_t comp_sz;
            uint32_t uncomp_sz;
            uint32_t lfh_off;
        };
        std::vector<CdRec> cds;

        auto wr16 = [&](std::string& dst, uint16_t v) {
            dst.push_back(static_cast<char>(v & 0xFFU));
            dst.push_back(static_cast<char>((v >> 8) & 0xFFU));
        };
        auto wr32 = [&](std::string& dst, uint32_t v) {
            dst.push_back(static_cast<char>(v & 0xFFU));
            dst.push_back(static_cast<char>((v >> 8) & 0xFFU));
            dst.push_back(static_cast<char>((v >> 16) & 0xFFU));
            dst.push_back(static_cast<char>((v >> 24) & 0xFFU));
        };
        auto crc32_calc = [](std::string_view data) -> uint32_t {
            uint32_t c = 0xFFFFFFFFU;
            for (unsigned char b : data) {
                c ^= b;
                for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320U & (0U - (c & 1U)));
            }
            return ~c;
        };

        for (const auto& [name, content] : files) {
            std::string comp = deflate_fixed(content);
            uint32_t crc = crc32_calc(content);
            uint32_t lfh_off = static_cast<uint32_t>(zip.size());

            wr32(zip, 0x04034b50U);
            wr16(zip, 20);
            wr16(zip, 0);
            wr16(zip, 8); // DEFLATE
            wr16(zip, 0);
            wr16(zip, 0);
            wr32(zip, crc);
            wr32(zip, static_cast<uint32_t>(comp.size()));
            wr32(zip, static_cast<uint32_t>(content.size()));
            wr16(zip, static_cast<uint16_t>(name.size()));
            wr16(zip, 0);
            zip.append(name);
            zip.append(comp);

            cds.push_back({name, crc, static_cast<uint32_t>(comp.size()),
                           static_cast<uint32_t>(content.size()), lfh_off});
        }

        uint32_t cd_start = static_cast<uint32_t>(zip.size());
        for (const auto& r : cds) {
            wr32(zip, 0x02014b50U);
            wr16(zip, 20);
            wr16(zip, 20);
            wr16(zip, 0);
            wr16(zip, 8);
            wr16(zip, 0);
            wr16(zip, 0);
            wr32(zip, r.crc);
            wr32(zip, r.comp_sz);
            wr32(zip, r.uncomp_sz);
            wr16(zip, static_cast<uint16_t>(r.name.size()));
            wr16(zip, 0);
            wr16(zip, 0);
            wr16(zip, 0);
            wr16(zip, 0);
            wr32(zip, 0);
            wr32(zip, r.lfh_off);
            zip.append(r.name);
        }
        uint32_t cd_sz = static_cast<uint32_t>(zip.size()) - cd_start;

        wr32(zip, 0x06054b50U);
        wr16(zip, 0);
        wr16(zip, 0);
        wr16(zip, static_cast<uint16_t>(cds.size()));
        wr16(zip, static_cast<uint16_t>(cds.size()));
        wr32(zip, cd_sz);
        wr32(zip, cd_start);
        wr16(zip, 0);
        return zip;
    }
};

} // namespace mouse
