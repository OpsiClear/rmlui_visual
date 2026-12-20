#include <rmlui_visual/image_decode.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr std::uint32_t max_image_dim = 8192;
constexpr std::uint64_t max_image_pixels = 16u * 1024u * 1024u;
constexpr std::size_t max_idat_bytes = 64u * 1024u * 1024u;

std::uint16_t read_be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

std::uint32_t read_be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
        (static_cast<std::uint32_t>(p[1]) << 16) |
        (static_cast<std::uint32_t>(p[2]) << 8) |
        static_cast<std::uint32_t>(p[3]);
}

std::uint8_t clamp_byte(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return static_cast<std::uint8_t>(v);
}

// =============================================================================
// Zlib / DEFLATE Inflate (RFC 1950 + RFC 1951)
// =============================================================================

struct DeflateHuff {
    static constexpr int max_bits = 15;
    std::array<int, max_bits + 1> counts{};
    std::vector<int> symbols;
    std::array<int, max_bits + 1> first_code{};
    std::array<int, max_bits + 1> first_index{};

    bool build(const int* lengths, int num_syms) {
        counts.fill(0);
        for (int i = 0; i < num_syms; ++i) {
            if (lengths[i] < 0 || lengths[i] > max_bits) return false;
            if (lengths[i] > 0) ++counts[lengths[i]];
        }
        int left = 1;
        for (int len = 1; len <= max_bits; ++len) {
            left <<= 1;
            left -= counts[len];
            if (left < 0) return false;
        }
        int code = 0;
        int idx = 0;
        for (int len = 1; len <= max_bits; ++len) {
            first_code[len] = code;
            first_index[len] = idx;
            code = (code + counts[len]) << 1;
            idx += counts[len];
        }
        symbols.assign(idx, 0);
        std::array<int, max_bits + 1> offs = first_index;
        for (int sym = 0; sym < num_syms; ++sym) {
            if (lengths[sym] > 0) symbols[offs[lengths[sym]]++] = sym;
        }
        return true;
    }
};

struct LsbBits {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t byte_pos = 0;
    std::uint32_t bit_buf = 0;
    int bit_count = 0;

    bool read_bits(int n, std::uint32_t& out) {
        while (bit_count < n) {
            if (byte_pos >= size) return false;
            bit_buf |= static_cast<std::uint32_t>(data[byte_pos++]) << bit_count;
            bit_count += 8;
        }
        out = bit_buf & ((1u << n) - 1u);
        bit_buf >>= n;
        bit_count -= n;
        return true;
    }

    void align_byte() {
        const int discard = bit_count & 7;
        bit_buf >>= discard;
        bit_count -= discard;
    }

    bool read_aligned_u16(std::uint16_t& out) {
        align_byte();
        // Flush already-buffered whole bytes back by computing effective stream position.
        const std::size_t buffered_bytes = static_cast<std::size_t>(bit_count / 8);
        byte_pos -= buffered_bytes;
        bit_buf = 0;
        bit_count = 0;
        if (byte_pos + 2 > size) return false;
        out = static_cast<std::uint16_t>(data[byte_pos] | (static_cast<std::uint16_t>(data[byte_pos + 1]) << 8));
        byte_pos += 2;
        return true;
    }

    bool copy_aligned_bytes(std::size_t count, std::vector<std::uint8_t>& out, std::size_t max_out) {
        if (out.size() + count > max_out || byte_pos + count > size) return false;
        out.insert(out.end(), data + byte_pos, data + byte_pos + count);
        byte_pos += count;
        return true;
    }

    bool decode_huff(const DeflateHuff& huff, int& sym_out) {
        int code = 0;
        for (int len = 1; len <= DeflateHuff::max_bits; ++len) {
            std::uint32_t b = 0;
            if (!read_bits(1, b)) return false;
            code = (code << 1) | static_cast<int>(b);
            const int cnt = huff.counts[len];
            const int fc = huff.first_code[len];
            if (code >= fc && code - fc < cnt) {
                sym_out = huff.symbols[huff.first_index[len] + (code - fc)];
                return true;
            }
        }
        return false;
    }
};

bool build_fixed_huffs(DeflateHuff& litlen, DeflateHuff& dist) {
    std::array<int, 288> ll_lens{};
    for (int i = 0; i <= 143; ++i) ll_lens[i] = 8;
    for (int i = 144; i <= 255; ++i) ll_lens[i] = 9;
    for (int i = 256; i <= 279; ++i) ll_lens[i] = 7;
    for (int i = 280; i <= 287; ++i) ll_lens[i] = 8;
    std::array<int, 32> d_lens{};
    d_lens.fill(5);
    return litlen.build(ll_lens.data(), 288) && dist.build(d_lens.data(), 32);
}

bool build_dynamic_huffs(LsbBits& bs, DeflateHuff& litlen, DeflateHuff& dist) {
    std::uint32_t hlit = 0, hdist = 0, hclen = 0;
    if (!bs.read_bits(5, hlit) || !bs.read_bits(5, hdist) || !bs.read_bits(4, hclen)) return false;
    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > 286 || hdist > 30) return false;

    static constexpr std::array<int, 19> order = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
    };
    std::array<int, 19> cl_lens{};
    for (std::uint32_t i = 0; i < hclen; ++i) {
        std::uint32_t v = 0;
        if (!bs.read_bits(3, v)) return false;
        cl_lens[order[i]] = static_cast<int>(v);
    }
    DeflateHuff cl_huff;
    if (!cl_huff.build(cl_lens.data(), 19)) return false;

    const std::size_t total = hlit + hdist;
    std::vector<int> lens(total, 0);
    std::size_t idx = 0;
    while (idx < total) {
        int sym = 0;
        if (!bs.decode_huff(cl_huff, sym)) return false;
        if (sym < 16) {
            lens[idx++] = sym;
        } else {
            std::uint32_t extra = 0;
            int rep = 0;
            int fill = 0;
            if (sym == 16) {
                if (idx == 0 || !bs.read_bits(2, extra)) return false;
                fill = lens[idx - 1];
                rep = 3 + static_cast<int>(extra);
            } else if (sym == 17) {
                if (!bs.read_bits(3, extra)) return false;
                rep = 3 + static_cast<int>(extra);
            } else if (sym == 18) {
                if (!bs.read_bits(7, extra)) return false;
                rep = 11 + static_cast<int>(extra);
            } else {
                return false;
            }
            if (idx + static_cast<std::size_t>(rep) > total) return false;
            for (int r = 0; r < rep; ++r) lens[idx++] = fill;
        }
    }
    return litlen.build(lens.data(), static_cast<int>(hlit)) &&
        dist.build(lens.data() + hlit, static_cast<int>(hdist));
}

bool inflate_zlib(const std::uint8_t* src, std::size_t src_size, std::size_t expected_size,
        std::vector<std::uint8_t>& out) {
    if (src_size < 6) return false;
    const std::uint8_t cmf = src[0];
    const std::uint8_t flg = src[1];
    if ((cmf & 0x0F) != 8 || (cmf >> 4) > 7) return false;
    if (((static_cast<std::uint16_t>(cmf) << 8) | flg) % 31 != 0) return false;
    if ((flg & 0x20) != 0) return false; // FDICT not supported in PNG zlib streams.

    out.clear();
    out.reserve(expected_size);
    LsbBits bs{src + 2, src_size - 6};

    static constexpr std::array<int, 29> len_base = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
    };
    static constexpr std::array<int, 29> len_extra = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
    };
    static constexpr std::array<int, 30> dist_base = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
    };
    static constexpr std::array<int, 30> dist_extra = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
    };

    while (true) {
        std::uint32_t bfinal = 0, btype = 0;
        if (!bs.read_bits(1, bfinal) || !bs.read_bits(2, btype)) return false;
        if (btype == 0) {
            std::uint16_t len = 0, nlen = 0;
            if (!bs.read_aligned_u16(len) || !bs.read_aligned_u16(nlen)) return false;
            if (static_cast<std::uint16_t>(len ^ 0xFFFFu) != nlen) return false;
            if (!bs.copy_aligned_bytes(len, out, expected_size)) return false;
        } else if (btype == 1 || btype == 2) {
            DeflateHuff litlen, dist;
            if (btype == 1) {
                if (!build_fixed_huffs(litlen, dist)) return false;
            } else {
                if (!build_dynamic_huffs(bs, litlen, dist)) return false;
            }
            while (true) {
                int sym = 0;
                if (!bs.decode_huff(litlen, sym)) return false;
                if (sym < 256) {
                    if (out.size() >= expected_size) return false;
                    out.push_back(static_cast<std::uint8_t>(sym));
                } else if (sym == 256) {
                    break;
                } else {
                    const int lidx = sym - 257;
                    if (lidx < 0 || lidx >= 29) return false;
                    std::uint32_t extra = 0;
                    if (len_extra[lidx] > 0 && !bs.read_bits(len_extra[lidx], extra)) return false;
                    const std::size_t copy_len = static_cast<std::size_t>(len_base[lidx] + extra);

                    int dsym = 0;
                    if (!bs.decode_huff(dist, dsym) || dsym < 0 || dsym >= 30) return false;
                    std::uint32_t dextra = 0;
                    if (dist_extra[dsym] > 0 && !bs.read_bits(dist_extra[dsym], dextra)) return false;
                    const std::size_t distance = static_cast<std::size_t>(dist_base[dsym] + dextra);
                    if (distance == 0 || distance > out.size() || out.size() + copy_len > expected_size) return false;
                    for (std::size_t k = 0; k < copy_len; ++k) {
                        out.push_back(out[out.size() - distance]);
                    }
                }
            }
        } else {
            return false;
        }
        if (bfinal) break;
    }
    return out.size() == expected_size;
}

// =============================================================================
// PNG Helper Functions
// =============================================================================

std::uint8_t paeth_predictor(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a);
    const int pb = std::abs(p - b);
    const int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return static_cast<std::uint8_t>(a);
    if (pb <= pc) return static_cast<std::uint8_t>(b);
    return static_cast<std::uint8_t>(c);
}

int png_channels(std::uint8_t color_type) {
    switch (color_type) {
    case 0: return 1;
    case 2: return 3;
    case 3: return 1;
    case 4: return 2;
    case 6: return 4;
    default: return 0;
    }
}

bool valid_png_depth(std::uint8_t color_type, std::uint8_t depth) {
    switch (color_type) {
    case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case 2:
    case 4:
    case 6: return depth == 8 || depth == 16;
    case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    default: return false;
    }
}

std::size_t png_row_bytes(std::uint32_t w, int channels, std::uint8_t bit_depth) {
    const std::size_t bits = static_cast<std::size_t>(w) * static_cast<std::size_t>(channels) *
        static_cast<std::size_t>(bit_depth);
    return (bits + 7u) / 8u;
}

std::uint16_t read_png_sample(const std::uint8_t* row, std::size_t sample_index, std::uint8_t bit_depth) {
    if (bit_depth == 8) return row[sample_index];
    if (bit_depth == 16) return read_be16(row + sample_index * 2u);
    const int per_byte = 8 / bit_depth;
    const std::uint8_t byte = row[sample_index / static_cast<std::size_t>(per_byte)];
    const int shift = 8 - bit_depth * (1 + static_cast<int>(sample_index % static_cast<std::size_t>(per_byte)));
    return static_cast<std::uint16_t>((byte >> shift) & ((1u << bit_depth) - 1u));
}

std::uint8_t scale_sample_to_u8(std::uint16_t sample, std::uint8_t bit_depth) {
    if (bit_depth == 8) return static_cast<std::uint8_t>(sample);
    if (bit_depth == 16) return static_cast<std::uint8_t>(sample >> 8);
    const unsigned max_val = (1u << bit_depth) - 1u;
    return static_cast<std::uint8_t>((static_cast<unsigned>(sample) * 255u) / max_val);
}

bool decode_png_pass(const std::uint8_t* raw, std::size_t& raw_off, std::size_t raw_size,
        std::uint32_t pw, std::uint32_t ph, std::uint8_t color_type, std::uint8_t bit_depth,
        const std::vector<std::uint8_t>& plte, const std::vector<std::uint8_t>& trns,
        std::uint32_t full_w, std::uint32_t x0, std::uint32_t dx, std::uint32_t y0, std::uint32_t dy,
        std::vector<std::uint8_t>& rgba) {
    const int ch = png_channels(color_type);
    const std::size_t rbytes = png_row_bytes(pw, ch, bit_depth);
    const std::size_t bpp = std::max<std::size_t>(1, (static_cast<std::size_t>(ch) * bit_depth + 7u) / 8u);
    if (raw_off + static_cast<std::size_t>(ph) * (1u + rbytes) > raw_size) return false;

    std::vector<std::uint8_t> prev(rbytes, 0);
    std::vector<std::uint8_t> curr(rbytes, 0);
    for (std::uint32_t py = 0; py < ph; ++py) {
        const std::uint8_t filter = raw[raw_off++];
        const std::uint8_t* scan = raw + raw_off;
        raw_off += rbytes;
        for (std::size_t i = 0; i < rbytes; ++i) {
            const std::uint8_t a = i >= bpp ? curr[i - bpp] : 0;
            const std::uint8_t b = prev[i];
            const std::uint8_t c = i >= bpp ? prev[i - bpp] : 0;
            int out_val = scan[i];
            if (filter == 1) out_val += a;
            else if (filter == 2) out_val += b;
            else if (filter == 3) out_val += (static_cast<int>(a) + static_cast<int>(b)) / 2;
            else if (filter == 4) out_val += paeth_predictor(a, b, c);
            else if (filter != 0) return false;
            curr[i] = static_cast<std::uint8_t>(out_val & 0xFF);
        }

        const std::uint32_t dst_y = y0 + py * dy;
        for (std::uint32_t px = 0; px < pw; ++px) {
            const std::uint32_t dst_x = x0 + px * dx;
            const std::size_t dst_idx = (static_cast<std::size_t>(dst_y) * full_w + dst_x) * 4u;
            const std::size_t sbase = static_cast<std::size_t>(px) * static_cast<std::size_t>(ch);
            if (color_type == 0) {
                const std::uint16_t raw_g = read_png_sample(curr.data(), sbase, bit_depth);
                const std::uint8_t g = scale_sample_to_u8(raw_g, bit_depth);
                const bool transparent = trns.size() >= 2 && raw_g == read_be16(trns.data());
                rgba[dst_idx] = g;
                rgba[dst_idx + 1] = g;
                rgba[dst_idx + 2] = g;
                rgba[dst_idx + 3] = transparent ? 0 : 255;
            } else if (color_type == 2) {
                const std::uint16_t r16 = read_png_sample(curr.data(), sbase, bit_depth);
                const std::uint16_t g16 = read_png_sample(curr.data(), sbase + 1, bit_depth);
                const std::uint16_t b16 = read_png_sample(curr.data(), sbase + 2, bit_depth);
                const bool transparent = trns.size() >= 6 &&
                    r16 == read_be16(trns.data()) &&
                    g16 == read_be16(trns.data() + 2) &&
                    b16 == read_be16(trns.data() + 4);
                rgba[dst_idx] = scale_sample_to_u8(r16, bit_depth);
                rgba[dst_idx + 1] = scale_sample_to_u8(g16, bit_depth);
                rgba[dst_idx + 2] = scale_sample_to_u8(b16, bit_depth);
                rgba[dst_idx + 3] = transparent ? 0 : 255;
            } else if (color_type == 3) {
                const std::size_t idx = read_png_sample(curr.data(), sbase, bit_depth);
                if (idx * 3u + 2u >= plte.size()) return false;
                rgba[dst_idx] = plte[idx * 3u];
                rgba[dst_idx + 1] = plte[idx * 3u + 1u];
                rgba[dst_idx + 2] = plte[idx * 3u + 2u];
                rgba[dst_idx + 3] = idx < trns.size() ? trns[idx] : 255;
            } else if (color_type == 4) {
                rgba[dst_idx] = rgba[dst_idx + 1] = rgba[dst_idx + 2] =
                    scale_sample_to_u8(read_png_sample(curr.data(), sbase, bit_depth), bit_depth);
                rgba[dst_idx + 3] = scale_sample_to_u8(read_png_sample(curr.data(), sbase + 1, bit_depth), bit_depth);
            } else if (color_type == 6) {
                rgba[dst_idx] = scale_sample_to_u8(read_png_sample(curr.data(), sbase, bit_depth), bit_depth);
                rgba[dst_idx + 1] = scale_sample_to_u8(read_png_sample(curr.data(), sbase + 1, bit_depth), bit_depth);
                rgba[dst_idx + 2] = scale_sample_to_u8(read_png_sample(curr.data(), sbase + 2, bit_depth), bit_depth);
                rgba[dst_idx + 3] = scale_sample_to_u8(read_png_sample(curr.data(), sbase + 3, bit_depth), bit_depth);
            }
        }
        prev.swap(curr);
    }
    return true;
}

// =============================================================================
// Baseline JPEG Decoder Helpers
// =============================================================================

constexpr std::array<std::uint8_t, 64> jpeg_zigzag = {
    0,  1,  8,  16, 9,  2,  3,  10,
    17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63,
};

struct JpegHuffTable {
    bool valid = false;
    std::array<std::uint8_t, 17> bits{};
    std::array<std::uint8_t, 256> huffval{};
    std::array<int, 17> maxcode{};
    std::array<int, 17> valoffset{};

    void build() {
        int code = 0;
        int k = 0;
        for (int len = 1; len <= 16; ++len) {
            if (bits[len] == 0) {
                maxcode[len] = -1;
            } else {
                valoffset[len] = k - code;
                k += bits[len];
                code += bits[len] - 1;
                maxcode[len] = code;
                ++code;
            }
            code <<= 1;
        }
        valid = true;
    }
};

struct JpegBitReader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    std::uint32_t buf = 0;
    int count = 0;
    std::uint8_t pending_marker = 0;

    bool fill_byte() {
        if (pending_marker != 0) return false;
        while (count <= 24) {
            if (pos >= size) return false;
            std::uint8_t b = data[pos++];
            if (b == 0xFF) {
                while (pos < size && data[pos] == 0xFF) ++pos;
                if (pos >= size) return false;
                const std::uint8_t next = data[pos++];
                if (next == 0x00) {
                    b = 0xFF;
                } else {
                    pending_marker = next;
                    return false;
                }
            }
            buf = (buf << 8) | b;
            count += 8;
        }
        return true;
    }

    bool read_bit(int& out) {
        if (count == 0 && !fill_byte()) {
            if (count == 0) return false;
        }
        out = static_cast<int>((buf >> (count - 1)) & 1u);
        --count;
        return true;
    }

    bool read_bits(int n, int& out) {
        if (n == 0) {
            out = 0;
            return true;
        }
        if (count < n) (void)fill_byte();
        if (count < n) return false;
        out = static_cast<int>((buf >> (count - n)) & ((1u << n) - 1u));
        count -= n;
        return true;
    }

    bool decode_huff(const JpegHuffTable& table, std::uint8_t& sym) {
        if (!table.valid) return false;
        int code = 0;
        for (int len = 1; len <= 16; ++len) {
            int bit = 0;
            if (!read_bit(bit)) return false;
            code = (code << 1) | bit;
            if (table.maxcode[len] >= 0 && code <= table.maxcode[len]) {
                const int idx = code + table.valoffset[len];
                if (idx < 0 || idx >= 256) return false;
                sym = table.huffval[static_cast<std::size_t>(idx)];
                return true;
            }
        }
        return false;
    }

    int receive_extend(int s, bool& ok) {
        if (s == 0) {
            ok = true;
            return 0;
        }
        int v = 0;
        if (!read_bits(s, v)) {
            ok = false;
            return 0;
        }
        ok = true;
        const int vt = 1 << (s - 1);
        return v < vt ? (v - ((1 << s) - 1)) : v;
    }

    bool consume_restart(int expected_rst) {
        count = 0;
        buf = 0;
        if (pending_marker == 0) {
            while (pos < size && data[pos] != 0xFF) ++pos;
            while (pos < size && data[pos] == 0xFF) ++pos;
            if (pos >= size) return false;
            pending_marker = data[pos++];
        }
        const std::uint8_t marker = pending_marker;
        pending_marker = 0;
        return marker == static_cast<std::uint8_t>(0xD0 + (expected_rst & 7));
    }
};

struct IdctCos {
    std::array<std::array<float, 8>, 8> table{};

    IdctCos() {
        constexpr double pi = 3.14159265358979323846;
        for (int u = 0; u < 8; ++u) {
            const double cu = (u == 0) ? (1.0 / std::sqrt(2.0)) : 1.0;
            for (int x = 0; x < 8; ++x) {
                table[u][x] = static_cast<float>(0.5 * cu * std::cos(((2.0 * x + 1.0) * u * pi) / 16.0));
            }
        }
    }
};

void idct_8x8(const std::array<float, 64>& coeff, std::array<std::uint8_t, 64>& pixels) {
    static const IdctCos cos_tab;
    std::array<float, 64> tmp{};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            float sum = 0.f;
            for (int u = 0; u < 8; ++u) {
                sum += coeff[y * 8 + u] * cos_tab.table[u][x];
            }
            tmp[y * 8 + x] = sum;
        }
    }
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            float sum = 0.f;
            for (int v = 0; v < 8; ++v) {
                sum += tmp[v * 8 + x] * cos_tab.table[v][y];
            }
            pixels[y * 8 + x] = clamp_byte(static_cast<int>(std::lround(sum + 128.f)));
        }
    }
}

struct JpegComponent {
    std::uint8_t id = 0;
    int h = 1;
    int v = 1;
    std::uint8_t tq = 0;
    std::uint8_t td = 0;
    std::uint8_t ta = 0;
    std::int64_t dc_pred = 0;
};

} // namespace

DecodedImage decode_png_rgba8(const std::uint8_t* data, std::size_t size) {
    DecodedImage img;
    static constexpr std::array<std::uint8_t, 8> sig = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    if (!data || size < 8 || std::memcmp(data, sig.data(), 8) != 0) return img;

    bool seen_ihdr = false;
    bool seen_iend = false;
    std::uint32_t width = 0, height = 0;
    std::uint8_t bit_depth = 0, color_type = 0, interlace = 0;
    std::vector<std::uint8_t> plte, trns, idat;

    std::size_t pos = 8;
    while (pos + 12 <= size) {
        const std::uint32_t len = read_be32(data + pos);
        const std::uint8_t* ctype = data + pos + 4;
        if (len > size - pos - 12) return img;
        const std::uint8_t* chunk = data + pos + 8;
        pos += 12u + len;

        if (!seen_ihdr) {
            if (std::memcmp(ctype, "IHDR", 4) != 0 || len < 13) return img;
            width = read_be32(chunk);
            height = read_be32(chunk + 4);
            bit_depth = chunk[8];
            color_type = chunk[9];
            const std::uint8_t compression = chunk[10];
            const std::uint8_t filter = chunk[11];
            interlace = chunk[12];
            if (width == 0 || height == 0 || width > max_image_dim || height > max_image_dim ||
                    static_cast<std::uint64_t>(width) * height > max_image_pixels) return img;
            if (!valid_png_depth(color_type, bit_depth) || compression != 0 || filter != 0 || interlace > 1) return img;
            seen_ihdr = true;
            continue;
        }
        if (std::memcmp(ctype, "PLTE", 4) == 0) {
            if (len % 3 != 0 || len > 768) return img;
            plte.assign(chunk, chunk + len);
        } else if (std::memcmp(ctype, "tRNS", 4) == 0) {
            if (len > 256) return img;
            trns.assign(chunk, chunk + len);
        } else if (std::memcmp(ctype, "IDAT", 4) == 0) {
            if (idat.size() + len > max_idat_bytes) return img;
            idat.insert(idat.end(), chunk, chunk + len);
        } else if (std::memcmp(ctype, "IEND", 4) == 0) {
            seen_iend = true;
            break;
        }
    }

    if (!seen_ihdr || !seen_iend || idat.empty()) return img;
    if (color_type == 3 && plte.empty()) return img;

    const int ch = png_channels(color_type);
    std::size_t expected_raw = 0;
    static constexpr std::array<std::uint32_t, 7> a7_x0 = {0, 4, 0, 2, 0, 1, 0};
    static constexpr std::array<std::uint32_t, 7> a7_dx = {8, 8, 4, 4, 2, 2, 1};
    static constexpr std::array<std::uint32_t, 7> a7_y0 = {0, 0, 4, 0, 2, 0, 1};
    static constexpr std::array<std::uint32_t, 7> a7_dy = {8, 8, 8, 4, 4, 2, 2};

    if (interlace == 0) {
        expected_raw = static_cast<std::size_t>(height) * (1u + png_row_bytes(width, ch, bit_depth));
    } else {
        for (int p = 0; p < 7; ++p) {
            if (width <= a7_x0[p] || height <= a7_y0[p]) continue;
            const std::uint32_t pw = (width - a7_x0[p] + a7_dx[p] - 1u) / a7_dx[p];
            const std::uint32_t ph = (height - a7_y0[p] + a7_dy[p] - 1u) / a7_dy[p];
            expected_raw += static_cast<std::size_t>(ph) * (1u + png_row_bytes(pw, ch, bit_depth));
        }
    }

    std::vector<std::uint8_t> raw;
    if (!inflate_zlib(idat.data(), idat.size(), expected_raw, raw)) return img;

    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4u, 255);
    std::size_t raw_off = 0;
    if (interlace == 0) {
        if (!decode_png_pass(raw.data(), raw_off, raw.size(), width, height, color_type, bit_depth,
                plte, trns, width, 0, 1, 0, 1, rgba)) {
            return img;
        }
    } else {
        for (int p = 0; p < 7; ++p) {
            if (width <= a7_x0[p] || height <= a7_y0[p]) continue;
            const std::uint32_t pw = (width - a7_x0[p] + a7_dx[p] - 1u) / a7_dx[p];
            const std::uint32_t ph = (height - a7_y0[p] + a7_dy[p] - 1u) / a7_dy[p];
            if (!decode_png_pass(raw.data(), raw_off, raw.size(), pw, ph, color_type, bit_depth,
                    plte, trns, width, a7_x0[p], a7_dx[p], a7_y0[p], a7_dy[p], rgba)) {
                return img;
            }
        }
    }

    img.width = width;
    img.height = height;
    img.rgba = std::move(rgba);
    return img;
}

DecodedImage decode_jpeg_rgba8(const std::uint8_t* data, std::size_t size) {
    DecodedImage img;
    if (!data || size < 4 || data[0] != 0xFF || data[1] != 0xD8) return img;

    std::array<std::array<std::uint16_t, 64>, 4> quant{};
    std::array<bool, 4> quant_valid{};
    std::array<JpegHuffTable, 4> dc_huff{}, ac_huff{};
    std::array<JpegComponent, 3> comps{};
    std::array<int, 3> scan_order = {0, 1, 2};
    int num_comps = 0;
    std::uint32_t width = 0, height = 0;
    std::uint16_t restart_interval = 0;
    bool seen_sof0 = false;

    std::size_t pos = 2;
    std::size_t sos_start = 0;
    while (pos < size) {
        if (data[pos] != 0xFF) return img;
        while (pos < size && data[pos] == 0xFF) ++pos;
        if (pos >= size) return img;
        const std::uint8_t marker = data[pos++];
        if (marker == 0xD9 || marker == 0x00) return img;
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) continue;
        if (pos + 2 > size) return img;
        const std::uint16_t mlen = read_be16(data + pos);
        if (mlen < 2 || pos + mlen > size) return img;
        const std::uint8_t* seg = data + pos + 2;
        const std::size_t slen = mlen - 2u;
        pos += mlen;

        if (marker == 0xDB) {
            std::size_t i = 0;
            while (i < slen) {
                const std::uint8_t pq = seg[i] >> 4;
                const std::uint8_t tq = seg[i] & 0x0F;
                ++i;
                if (tq >= 4 || pq > 1) return img;
                const std::size_t qbytes = pq == 0 ? 64u : 128u;
                if (i + qbytes > slen) return img;
                for (std::size_t k = 0; k < 64; ++k) {
                    const std::uint16_t qv = pq == 0 ? seg[i + k] : read_be16(seg + i + k * 2u);
                    quant[tq][jpeg_zigzag[k]] = qv;
                }
                quant_valid[tq] = true;
                i += qbytes;
            }
        } else if (marker == 0xC4) {
            std::size_t i = 0;
            while (i < slen) {
                if (i + 17 > slen) return img;
                const std::uint8_t tc = seg[i] >> 4;
                const std::uint8_t th = seg[i] & 0x0F;
                ++i;
                if (tc > 1 || th >= 4) return img;
                auto& table = tc == 0 ? dc_huff[th] : ac_huff[th];
                int sum = 0;
                for (int b = 1; b <= 16; ++b) {
                    table.bits[b] = seg[i + static_cast<std::size_t>(b - 1)];
                    sum += table.bits[b];
                }
                i += 16;
                if (sum > 256 || i + static_cast<std::size_t>(sum) > slen) return img;
                for (int k = 0; k < sum; ++k) table.huffval[static_cast<std::size_t>(k)] = seg[i + k];
                table.build();
                i += static_cast<std::size_t>(sum);
            }
        } else if (marker == 0xDD) {
            if (slen != 2) return img;
            restart_interval = read_be16(seg);
        } else if (marker == 0xC0) {
            if (slen < 6) return img;
            const std::uint8_t precision = seg[0];
            height = read_be16(seg + 1);
            width = read_be16(seg + 3);
            num_comps = seg[5];
            if (precision != 8 || width == 0 || height == 0 || width > max_image_dim || height > max_image_dim ||
                    static_cast<std::uint64_t>(width) * height > max_image_pixels) {
                return img;
            }
            if ((num_comps != 1 && num_comps != 3) || slen != static_cast<std::size_t>(6 + num_comps * 3)) return img;
            for (int c = 0; c < num_comps; ++c) {
                comps[c].id = seg[6 + c * 3];
                comps[c].h = seg[6 + c * 3 + 1] >> 4;
                comps[c].v = seg[6 + c * 3 + 1] & 0x0F;
                comps[c].tq = seg[6 + c * 3 + 2];
                if (comps[c].h < 1 || comps[c].h > 2 || comps[c].v < 1 || comps[c].v > 2 || comps[c].tq >= 4) {
                    return img;
                }
            }
            seen_sof0 = true;
        } else if (marker >= 0xC1 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            // Progressive/arithmetic/lossless SOF formats fall back to caller/platform decoder.
            return img;
        } else if (marker == 0xDA) {
            if (!seen_sof0 || slen < 4) return img;
            const int scan_comps = seg[0];
            if (scan_comps != num_comps || slen != static_cast<std::size_t>(4 + scan_comps * 2)) return img;
            for (int s = 0; s < scan_comps; ++s) {
                const std::uint8_t cid = seg[1 + s * 2];
                const std::uint8_t tdta = seg[2 + s * 2];
                const std::uint8_t td = tdta >> 4;
                const std::uint8_t ta = tdta & 0x0F;
                if (td >= 4 || ta >= 4 || !dc_huff[td].valid || !ac_huff[ta].valid) return img;
                bool matched = false;
                for (int c = 0; c < num_comps; ++c) {
                    if (comps[c].id == cid) {
                        comps[c].td = td;
                        comps[c].ta = ta;
                        scan_order[s] = c;
                        matched = true;
                        break;
                    }
                }
                if (!matched) return img;
            }
            if (seg[1 + scan_comps * 2] != 0 || seg[2 + scan_comps * 2] != 63 || seg[3 + scan_comps * 2] != 0) {
                return img;
            }
            sos_start = pos;
            break;
        }
    }

    if (!seen_sof0 || sos_start == 0) return img;
    if (num_comps == 1) {
        comps[0].h = 1;
        comps[0].v = 1;
    }
    int max_h = 1, max_v = 1;
    for (int c = 0; c < num_comps; ++c) {
        if (!quant_valid[comps[c].tq]) return img;
        max_h = std::max(max_h, comps[c].h);
        max_v = std::max(max_v, comps[c].v);
    }

    const int mcu_w = max_h * 8;
    const int mcu_h = max_v * 8;
    const int mcu_cols = (static_cast<int>(width) + mcu_w - 1) / mcu_w;
    const int mcu_rows = (static_cast<int>(height) + mcu_h - 1) / mcu_h;
    const std::size_t plane_pixels = static_cast<std::size_t>(width) * height;
    std::array<std::vector<std::uint8_t>, 3> planes;
    for (int c = 0; c < num_comps; ++c) planes[c].resize(plane_pixels, 0);

    JpegBitReader br{data + sos_start, size - sos_start};
    int mcu_count = 0;
    int rst_index = 0;
    std::array<std::array<std::uint8_t, 64>, 4> block_pixels{};

    for (int mr = 0; mr < mcu_rows; ++mr) {
        for (int mc = 0; mc < mcu_cols; ++mc) {
            if (restart_interval > 0 && mcu_count > 0 && (mcu_count % restart_interval) == 0) {
                if (!br.consume_restart(rst_index++)) return img;
                for (int c = 0; c < num_comps; ++c) comps[c].dc_pred = 0;
            }
            ++mcu_count;

            const int base_x = mc * mcu_w;
            const int base_y = mr * mcu_h;
            for (int s = 0; s < num_comps; ++s) {
                const int c = scan_order[s];
                const int blk_count = comps[c].h * comps[c].v;
                for (int b = 0; b < blk_count; ++b) {
                    std::array<float, 64> coeff{};
                    std::uint8_t dc_sym = 0;
                    if (!br.decode_huff(dc_huff[comps[c].td], dc_sym) || dc_sym > 11) return img;
                    bool ok = false;
                    const int dc_diff = br.receive_extend(dc_sym, ok);
                    if (!ok) return img;
                    comps[c].dc_pred += dc_diff;
                    coeff[0] = static_cast<float>(
                        static_cast<double>(comps[c].dc_pred) * static_cast<double>(quant[comps[c].tq][0]));

                    for (int k = 1; k < 64; ++k) {
                        std::uint8_t rs = 0;
                        if (!br.decode_huff(ac_huff[comps[c].ta], rs)) return img;
                        if (rs == 0) break;
                        const int run = rs >> 4;
                        const int cat = rs & 0x0F;
                        k += run;
                        if (cat == 0) {
                            if (run == 15) continue;
                            break;
                        }
                        if (k >= 64 || cat > 11) return img;
                        const int ac = br.receive_extend(cat, ok);
                        if (!ok) return img;
                        const int nat = jpeg_zigzag[static_cast<std::size_t>(k)];
                        coeff[static_cast<std::size_t>(nat)] =
                            static_cast<float>(ac * quant[comps[c].tq][static_cast<std::size_t>(nat)]);
                    }
                    idct_8x8(coeff, block_pixels[static_cast<std::size_t>(b)]);
                }

                const int scale_x = max_h / comps[c].h;
                const int scale_y = max_v / comps[c].v;
                const int y_limit = std::min(mcu_h, static_cast<int>(height) - base_y);
                const int x_limit = std::min(mcu_w, static_cast<int>(width) - base_x);
                for (int ly = 0; ly < y_limit; ++ly) {
                    const int sy = ly / scale_y;
                    const int by = sy >> 3;
                    const int iy = sy & 7;
                    std::uint8_t* dst = planes[c].data() +
                        static_cast<std::size_t>(base_y + ly) * width + base_x;
                    for (int lx = 0; lx < x_limit; ++lx) {
                        const int sx = lx / scale_x;
                        const int bx = sx >> 3;
                        const int ix = sx & 7;
                        dst[lx] = block_pixels[static_cast<std::size_t>(by * comps[c].h + bx)][
                            static_cast<std::size_t>(iy * 8 + ix)];
                    }
                }
            }
        }
    }

    img.width = width;
    img.height = height;
    img.rgba.resize(plane_pixels * 4u, 255);
    if (num_comps == 1) {
        for (std::size_t i = 0; i < plane_pixels; ++i) {
            const std::uint8_t y = planes[0][i];
            img.rgba[i * 4u] = y;
            img.rgba[i * 4u + 1u] = y;
            img.rgba[i * 4u + 2u] = y;
        }
    } else {
        for (std::size_t i = 0; i < plane_pixels; ++i) {
            const float y = static_cast<float>(planes[0][i]);
            const float cb = static_cast<float>(planes[1][i]) - 128.f;
            const float cr = static_cast<float>(planes[2][i]) - 128.f;
            img.rgba[i * 4u] = clamp_byte(static_cast<int>(std::lround(y + 1.402f * cr)));
            img.rgba[i * 4u + 1u] = clamp_byte(static_cast<int>(std::lround(y - 0.344136f * cb - 0.714136f * cr)));
            img.rgba[i * 4u + 2u] = clamp_byte(static_cast<int>(std::lround(y + 1.772f * cb)));
        }
    }
    return img;
}

} // namespace rmlui_visual
