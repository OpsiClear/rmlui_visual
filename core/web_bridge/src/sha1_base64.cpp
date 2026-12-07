#include "sha1_base64.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace rmlui_visual::web_bridge_detail {
namespace {

std::uint32_t rotate_left(std::uint32_t word, unsigned bits) {
    return (word << bits) | (word >> (32 - bits));
}

std::array<std::uint8_t, 20> sha1(std::string_view input) {
    std::vector<std::uint8_t> bytes(input.begin(), input.end());
    const auto bit_count = std::uint64_t(bytes.size()) * 8;
    bytes.push_back(0x80);
    while (bytes.size() % 64 != 56) bytes.push_back(0);
    for (int shift = 56; shift >= 0; shift -= 8)
        bytes.push_back(static_cast<std::uint8_t>(bit_count >> shift));

    std::array<std::uint32_t, 5> hash{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    for (std::size_t offset = 0; offset < bytes.size(); offset += 64) {
        std::array<std::uint32_t, 80> words{};
        for (int i = 0; i < 16; ++i)
            for (int j = 0; j < 4; ++j)
                words[i] = (words[i] << 8) | bytes[offset + i * 4 + j];
        for (int i = 16; i < 80; ++i)
            words[i] = rotate_left(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);

        auto [a, b, c, d, e] = hash;
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f, k;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5a827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdc;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6;
            }
            const auto next = rotate_left(a, 5) + f + e + k + words[i];
            e = d;
            d = c;
            c = rotate_left(b, 30);
            b = a;
            a = next;
        }
        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
    }

    std::array<std::uint8_t, 20> digest{};
    for (std::size_t i = 0; i < digest.size(); ++i)
        digest[i] = static_cast<std::uint8_t>(hash[i / 4] >> (24 - (i % 4) * 8));
    return digest;
}

std::string base64(const std::array<std::uint8_t, 20>& bytes) {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto count = bytes.size() - i;
        std::uint32_t word = std::uint32_t(bytes[i]) << 16;
        if (count > 1) word |= std::uint32_t(bytes[i + 1]) << 8;
        if (count > 2) word |= bytes[i + 2];
        result += alphabet[word >> 18];
        result += alphabet[(word >> 12) & 63];
        result += count > 1 ? alphabet[(word >> 6) & 63] : '=';
        result += count > 2 ? alphabet[word & 63] : '=';
    }
    return result;
}

}

std::string websocket_accept(std::string_view key) {
    return base64(sha1(std::string(key) + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

}
