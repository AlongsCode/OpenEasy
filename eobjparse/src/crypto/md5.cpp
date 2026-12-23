#include "eobjparse/crypto/md5.hpp"

#include "eobjparse/types.hpp"

namespace eobjparse::crypto {

namespace {
constexpr u32 kShift[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

constexpr u32 kTable[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};

u32 RotateLeft(u32 value, u32 count) noexcept {
    return (value << count) | (value >> (32u - count));
}
} // namespace

Md5Digest Md5(std::span<const u8> data) {
    bytes buffer(data.data(), data.data() + data.size());
    const u64 bitLength = static_cast<u64>(data.size()) * 8u;
    buffer.push_back(0x80u);
    while (buffer.size() % 64u != 56u)
        buffer.push_back(0x00u);
    for (int i = 0; i < 8; ++i)
        buffer.push_back(static_cast<u8>((bitLength >> (8 * i)) & 0xFFu));

    u32 h0 = 0x67452301u, h1 = 0xefcdab89u, h2 = 0x98badcfeu, h3 = 0x10325476u;
    for (std::size_t chunk = 0; chunk < buffer.size(); chunk += 64u) {
        u32 words[16] = {};
        for (int i = 0; i < 16; ++i) {
            const u8* p = &buffer[chunk + static_cast<std::size_t>(i) * 4u];
            words[i] = static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8u) |
                       (static_cast<u32>(p[2]) << 16u) | (static_cast<u32>(p[3]) << 24u);
        }
        u32 a = h0, b = h1, c = h2, d = h3;
        for (int i = 0; i < 64; ++i) {
            u32 f = 0;
            int g = 0;
            if (i < 16) {
                f = (b & c) | (~b & d);
                g = i;
            } else if (i < 32) {
                f = (d & b) | (~d & c);
                g = (5 * i + 1) % 16;
            } else if (i < 48) {
                f = b ^ c ^ d;
                g = (3 * i + 5) % 16;
            } else {
                f = c ^ (b | ~d);
                g = (7 * i) % 16;
            }
            const u32 tmp = d;
            d = c;
            c = b;
            b = b + RotateLeft(a + f + kTable[i] + words[g], kShift[i]);
            a = tmp;
        }
        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
    }

    Md5Digest digest{};
    const u32 state[4] = {h0, h1, h2, h3};
    for (int i = 0; i < 4; ++i)
        for (int b = 0; b < 4; ++b)
            digest[static_cast<std::size_t>(i) * 4u + static_cast<std::size_t>(b)] =
                static_cast<u8>((state[i] >> (8 * b)) & 0xFFu);
    return digest;
}

} // namespace eobjparse::crypto
