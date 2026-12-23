#include "ec_os_platform.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

constexpr std::array<uint32_t, 64> kSha256K = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

struct Sha256Ctx {
    uint32_t h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    uint8_t  buf[64]{};
    size_t   buf_len = 0;
    uint64_t total_bits = 0;

    void transform(const uint8_t block[64]) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = hh + S1 + ch + kSha256K[static_cast<size_t>(i)] + w[i];
            const uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const uint8_t* data, size_t len) {
        if (!data || len == 0) return;
        total_bits += static_cast<uint64_t>(len) * 8u;
        size_t pos = 0;
        if (buf_len > 0) {
            const size_t take = std::min(len, 64 - buf_len);
            std::memcpy(buf + buf_len, data, take);
            buf_len += take;
            pos += take;
            if (buf_len == 64) {
                transform(buf);
                buf_len = 0;
            }
        }
        while (pos + 64 <= len) {
            transform(data + pos);
            pos += 64;
        }
        if (pos < len) {
            buf_len = len - pos;
            std::memcpy(buf, data + pos, buf_len);
        }
    }

    void finish(uint8_t digest[32]) {
        buf[buf_len++] = 0x80u;
        if (buf_len > 56) {
            std::memset(buf + buf_len, 0, 64 - buf_len);
            transform(buf);
            buf_len = 0;
        }
        std::memset(buf + buf_len, 0, 56 - buf_len);
        for (int i = 0; i < 8; ++i) {
            buf[56 + i] = static_cast<uint8_t>((total_bits >> ((7 - i) * 8)) & 0xFFu);
        }
        transform(buf);
        for (int i = 0; i < 8; ++i) {
            digest[i * 4]     = static_cast<uint8_t>((h[i] >> 24) & 0xFFu);
            digest[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFFu);
            digest[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFFu);
            digest[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFFu);
        }
    }
};

void format_hex_bytes(const uint8_t* digest, size_t n, char* out_hex) {
    static constexpr char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < n; ++i) {
        out_hex[i * 2]     = kHex[(digest[i] >> 4) & 0xFu];
        out_hex[i * 2 + 1] = kHex[digest[i] & 0xFu];
    }
    out_hex[n * 2] = '\0';
}

inline uint32_t rotl32(uint32_t x, uint32_t n) {
    return (x << n) | (x >> (32u - n));
}

struct Md5Ctx {
    uint32_t a0 = 0x67452301u;
    uint32_t b0 = 0xefcdab89u;
    uint32_t c0 = 0x98badcfeu;
    uint32_t d0 = 0x10325476u;
    uint8_t  buf[64]{};
    size_t   buf_len = 0;
    uint64_t total_bits = 0;

    void transform(const uint8_t block[64]) {
        static constexpr std::array<uint32_t, 64> kS = {
            7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,
            5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,
            4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,
            6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21
        };
        static constexpr std::array<uint32_t, 64> kK = {
            0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
            0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
            0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
            0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
            0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
            0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
            0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
            0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
            0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
            0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
            0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
            0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
            0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
            0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
            0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
            0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
        };
        uint32_t m[16];
        for (int i = 0; i < 16; ++i) {
            m[i] = static_cast<uint32_t>(block[i * 4]) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 8) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 3]) << 24);
        }
        uint32_t a = a0, b = b0, c = c0, d = d0;
        for (uint32_t i = 0; i < 64u; ++i) {
            uint32_t f = 0;
            uint32_t g = 0;
            if (i < 16u) {
                f = (b & c) | ((~b) & d);
                g = i;
            } else if (i < 32u) {
                f = (d & b) | ((~d) & c);
                g = (5u * i + 1u) & 15u;
            } else if (i < 48u) {
                f = b ^ c ^ d;
                g = (3u * i + 5u) & 15u;
            } else {
                f = c ^ (b | (~d));
                g = (7u * i) & 15u;
            }
            const uint32_t sum = f + a + kK[i] + m[g];
            a = d;
            d = c;
            c = b;
            b = b + rotl32(sum, kS[i]);
        }
        a0 += a; b0 += b; c0 += c; d0 += d;
    }

    void update(const uint8_t* data, size_t len) {
        if (!data || len == 0) return;
        total_bits += static_cast<uint64_t>(len) * 8u;
        size_t pos = 0;
        if (buf_len > 0) {
            const size_t take = std::min(len, 64 - buf_len);
            std::memcpy(buf + buf_len, data, take);
            buf_len += take;
            pos += take;
            if (buf_len == 64) {
                transform(buf);
                buf_len = 0;
            }
        }
        while (pos + 64 <= len) {
            transform(data + pos);
            pos += 64;
        }
        if (pos < len) {
            buf_len = len - pos;
            std::memcpy(buf, data + pos, buf_len);
        }
    }

    void finish(uint8_t digest[16]) {
        buf[buf_len++] = 0x80u;
        if (buf_len > 56) {
            std::memset(buf + buf_len, 0, 64 - buf_len);
            transform(buf);
            buf_len = 0;
        }
        std::memset(buf + buf_len, 0, 56 - buf_len);
        for (int i = 0; i < 8; ++i) {
            buf[56 + i] = static_cast<uint8_t>((total_bits >> (i * 8)) & 0xFFu);
        }
        transform(buf);
        const uint32_t out[4] = {a0, b0, c0, d0};
        for (int i = 0; i < 4; ++i) {
            digest[i * 4]     = static_cast<uint8_t>(out[i] & 0xFFu);
            digest[i * 4 + 1] = static_cast<uint8_t>((out[i] >> 8) & 0xFFu);
            digest[i * 4 + 2] = static_cast<uint8_t>((out[i] >> 16) & 0xFFu);
            digest[i * 4 + 3] = static_cast<uint8_t>((out[i] >> 24) & 0xFFu);
        }
    }
};

} // namespace

extern "C" void ec_sha256_hex(const uint8_t* data, size_t len, char out_hex65[65]) {
    if (!out_hex65) return;
    Sha256Ctx ctx;
    ctx.update(data, len);
    uint8_t digest[32]{};
    ctx.finish(digest);
    format_hex_bytes(digest, 32, out_hex65);
}

extern "C" int32_t ec_sha256_file_hex(const char* path_utf8, char out_hex65[65]) {
    if (!path_utf8 || !out_hex65) return 0;
    const size_t plen = std::strlen(path_utf8);
    const std::filesystem::path p(
        reinterpret_cast<const char8_t*>(path_utf8),
        reinterpret_cast<const char8_t*>(path_utf8 + plen));
    std::ifstream in(p, std::ios::binary);
    if (!in) return 0;
    Sha256Ctx ctx;
    std::vector<uint8_t> chunk(16384);
    while (in) {
        in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
        const auto got = in.gcount();
        if (got > 0) ctx.update(chunk.data(), static_cast<size_t>(got));
    }
    uint8_t digest[32]{};
    ctx.finish(digest);
    format_hex_bytes(digest, 32, out_hex65);
    return 1;
}

extern "C" void ec_md5_hex(const uint8_t* data, size_t len, char out_hex33[33]) {
    if (!out_hex33) return;
    Md5Ctx ctx;
    ctx.update(data, len);
    uint8_t digest[16]{};
    ctx.finish(digest);
    format_hex_bytes(digest, 16, out_hex33);
}

extern "C" int32_t ec_md5_file_hex(const char* path_utf8, char out_hex33[33]) {
    if (!path_utf8 || !out_hex33) return 0;
    const size_t plen = std::strlen(path_utf8);
    const std::filesystem::path p(
        reinterpret_cast<const char8_t*>(path_utf8),
        reinterpret_cast<const char8_t*>(path_utf8 + plen));
    std::ifstream in(p, std::ios::binary);
    if (!in) return 0;
    Md5Ctx ctx;
    std::vector<uint8_t> chunk(16384);
    while (in) {
        in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
        const auto got = in.gcount();
        if (got > 0) ctx.update(chunk.data(), static_cast<size_t>(got));
    }
    uint8_t digest[16]{};
    ctx.finish(digest);
    format_hex_bytes(digest, 16, out_hex33);
    return 1;
}
