#include "dp1_core.hpp"

#include "third_party/zlib/zlib.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace edk_lib::dp1 {

namespace {

template <typename Bytes>
[[nodiscard]] std::uint8_t* bytes_mut_data(Bytes& b) noexcept {
    if constexpr (requires { b.mutable_data(); }) {
        return b.mutable_data();
    } else {
        return b.data();
    }
}

[[nodiscard]] std::uint32_t load_le32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

void store_le32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

[[nodiscard]] std::uint32_t load_be32(const std::uint8_t* p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

void store_be32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<std::uint8_t>(v & 0xFFu);
}

void md5_transform(std::array<std::uint32_t, 4>& state, const std::uint8_t block[64]) noexcept {
    static constexpr std::array<std::uint32_t, 64> kT = {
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
        0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u,
    };
    static constexpr std::array<int, 64> kS = {
        7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,
        5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,
        4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,
        6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,
    };

    std::array<std::uint32_t, 16> x{};
    for (std::size_t i = 0; i < 16; ++i) {
        x[i] = load_le32(block + i * 4);
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];

    for (std::size_t i = 0; i < 64; ++i) {
        std::uint32_t f = 0;
        std::size_t g = 0;
        if (i < 16) {
            f = (b & c) | (~b & d);
            g = i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);
            g = (5u * i + 1u) & 15u;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = (3u * i + 5u) & 15u;
        } else {
            f = c ^ (b | ~d);
            g = (7u * i) & 15u;
        }
        const std::uint32_t tmp = d;
        d = c;
        c = b;
        b = b + std::rotl(a + f + kT[i] + x[g], kS[i]);
        a = tmp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

struct DesContext {
    std::array<std::uint32_t, 32> knl{};

    // 原版 dp1 采用 AT&T VNC 修改版 D3DES：bytebit[] 按低位优先排列
    // （忽略每个密钥字节的最高位 bit 7，而非标准 DES 的最低位 bit 0）。
    void init(const std::array<std::uint8_t, 8>& key, bool decrypt_mode) noexcept {
        static constexpr std::array<std::uint16_t, 8> kByteBit = {
            0x01u, 0x02u, 0x04u, 0x08u, 0x10u, 0x20u, 0x40u, 0x80u
        };
        static constexpr std::array<std::uint32_t, 24> kBigByte = {
            0x800000u, 0x400000u, 0x200000u, 0x100000u,
            0x080000u, 0x040000u, 0x020000u, 0x010000u,
            0x008000u, 0x004000u, 0x002000u, 0x001000u,
            0x000800u, 0x000400u, 0x000200u, 0x000100u,
            0x000080u, 0x000040u, 0x000020u, 0x000010u,
            0x000008u, 0x000004u, 0x000002u, 0x000001u
        };
        static constexpr std::array<std::uint8_t, 56> kPc1 = {
            56, 48, 40, 32, 24, 16,  8,  0, 57, 49, 41, 33, 25, 17,
             9,  1, 58, 50, 42, 34, 26, 18, 10,  2, 59, 51, 43, 35,
            62, 54, 46, 38, 30, 22, 14,  6, 61, 53, 45, 37, 29, 21,
            13,  5, 60, 52, 44, 36, 28, 20, 12,  4, 27, 19, 11,  3
        };
        static constexpr std::array<std::uint8_t, 16> kTotRot = {
            1, 2, 4, 6, 8, 10, 12, 14, 15, 17, 19, 21, 23, 25, 27, 28
        };
        static constexpr std::array<std::uint8_t, 48> kPc2 = {
            13, 16, 10, 23,  0,  4,  2, 27, 14,  5, 20,  9,
            22, 18, 11,  3, 25,  7, 15,  6, 26, 19, 12,  1,
            40, 51, 30, 36, 46, 54, 29, 39, 50, 44, 32, 47,
            43, 48, 38, 55, 33, 52, 45, 41, 49, 35, 28, 31
        };

        std::array<std::uint8_t, 56> pc1m{};
        std::array<std::uint8_t, 56> pcr{};
        std::array<std::uint32_t, 32> kn{};

        for (std::size_t j = 0; j < 56; ++j) {
            const std::size_t l = kPc1[j];
            pc1m[j] = ((key[l >> 3] & kByteBit[l & 7u]) != 0u) ? 1u : 0u;
        }
        for (std::size_t i = 0; i < 16; ++i) {
            const std::size_t m = decrypt_mode ? ((15u - i) << 1) : (i << 1);
            const std::size_t n = m + 1u;
            kn[m] = 0u;
            kn[n] = 0u;
            for (std::size_t j = 0; j < 28; ++j) {
                const std::size_t l = j + kTotRot[i];
                pcr[j] = pc1m[l < 28u ? l : (l - 28u)];
            }
            for (std::size_t j = 28; j < 56; ++j) {
                const std::size_t l = j + kTotRot[i];
                pcr[j] = pc1m[l < 56u ? l : (l - 28u)];
            }
            for (std::size_t j = 0; j < 24; ++j) {
                if (pcr[kPc2[j]]) kn[m] |= kBigByte[j];
                if (pcr[kPc2[j + 24]]) kn[n] |= kBigByte[j];
            }
        }

        for (std::size_t i = 0; i < 16; ++i) {
            const std::uint32_t raw0 = kn[i * 2];
            const std::uint32_t raw1 = kn[i * 2 + 1];
            knl[i * 2] =
                ((raw0 & 0x00fc0000u) << 6) |
                ((raw0 & 0x00000fc0u) << 10) |
                ((raw1 & 0x00fc0000u) >> 10) |
                ((raw1 & 0x00000fc0u) >> 6);
            knl[i * 2 + 1] =
                ((raw0 & 0x0003f000u) << 12) |
                ((raw0 & 0x0000003fu) << 16) |
                ((raw1 & 0x0003f000u) >> 4) |
                (raw1 & 0x0000003fu);
        }
    }

    void process_block(std::uint8_t block[8]) const noexcept {
        static constexpr std::array<std::uint32_t, 64> kSp1 = {
            0x01010400u, 0x00000000u, 0x00010000u, 0x01010404u,
            0x01010004u, 0x00010404u, 0x00000004u, 0x00010000u,
            0x00000400u, 0x01010400u, 0x01010404u, 0x00000400u,
            0x01000404u, 0x01010004u, 0x01000000u, 0x00000004u,
            0x00000404u, 0x01000400u, 0x01000400u, 0x00010400u,
            0x00010400u, 0x01010000u, 0x01010000u, 0x01000404u,
            0x00010004u, 0x01000004u, 0x01000004u, 0x00010004u,
            0x00000000u, 0x00000404u, 0x00010404u, 0x01000000u,
            0x00010000u, 0x01010404u, 0x00000004u, 0x01010000u,
            0x01010400u, 0x01000000u, 0x01000000u, 0x00000400u,
            0x01010004u, 0x00010000u, 0x00010400u, 0x01000004u,
            0x00000400u, 0x00000004u, 0x01000404u, 0x00010404u,
            0x01010404u, 0x00010004u, 0x01010000u, 0x01000404u,
            0x01000004u, 0x00000404u, 0x00010404u, 0x01010400u,
            0x00000404u, 0x01000400u, 0x01000400u, 0x00000000u,
            0x00010004u, 0x00010400u, 0x00000000u, 0x01010004u
        };
        static constexpr std::array<std::uint32_t, 64> kSp2 = {
            0x80108020u, 0x80008000u, 0x00008000u, 0x00108020u,
            0x00100000u, 0x00000020u, 0x80100020u, 0x80008020u,
            0x80000020u, 0x80108020u, 0x80108000u, 0x80000000u,
            0x80008000u, 0x00100000u, 0x00000020u, 0x80100020u,
            0x00108000u, 0x00100020u, 0x80008020u, 0x00000000u,
            0x80000000u, 0x00008000u, 0x00108020u, 0x80100000u,
            0x00100020u, 0x80000020u, 0x00000000u, 0x00108000u,
            0x00008020u, 0x80108000u, 0x80100000u, 0x00008020u,
            0x00000000u, 0x00108020u, 0x80100020u, 0x00100000u,
            0x80008020u, 0x80100000u, 0x80108000u, 0x00008000u,
            0x80100000u, 0x80008000u, 0x00000020u, 0x80108020u,
            0x00108020u, 0x00000020u, 0x00008000u, 0x80000000u,
            0x00008020u, 0x80108000u, 0x00100000u, 0x80000020u,
            0x00100020u, 0x80008020u, 0x80000020u, 0x00100020u,
            0x00108000u, 0x00000000u, 0x80008000u, 0x00008020u,
            0x80000000u, 0x80100020u, 0x80108020u, 0x00108000u
        };
        static constexpr std::array<std::uint32_t, 64> kSp3 = {
            0x00000208u, 0x08020200u, 0x00000000u, 0x08020008u,
            0x08000200u, 0x00000000u, 0x00020208u, 0x08000200u,
            0x00020008u, 0x08000008u, 0x08000008u, 0x00020000u,
            0x08020208u, 0x00020008u, 0x08020000u, 0x00000208u,
            0x08000000u, 0x00000008u, 0x08020200u, 0x00000200u,
            0x00020200u, 0x08020000u, 0x08020008u, 0x00020208u,
            0x08000208u, 0x00020200u, 0x00020000u, 0x08000208u,
            0x00000008u, 0x08020208u, 0x00000200u, 0x08000000u,
            0x08020200u, 0x08000000u, 0x00020008u, 0x00000208u,
            0x00020000u, 0x08020200u, 0x08000200u, 0x00000000u,
            0x00000200u, 0x00020008u, 0x08020208u, 0x08000200u,
            0x08000008u, 0x00000200u, 0x00000000u, 0x08020008u,
            0x08000208u, 0x00020000u, 0x08000000u, 0x08020208u,
            0x00000008u, 0x00020208u, 0x00020200u, 0x08000008u,
            0x08020000u, 0x08000208u, 0x00000208u, 0x08020000u,
            0x00020208u, 0x00000008u, 0x08020008u, 0x00020200u
        };
        static constexpr std::array<std::uint32_t, 64> kSp4 = {
            0x00802001u, 0x00002081u, 0x00002081u, 0x00000080u,
            0x00802080u, 0x00800081u, 0x00800001u, 0x00002001u,
            0x00000000u, 0x00802000u, 0x00802000u, 0x00802081u,
            0x00000081u, 0x00000000u, 0x00800080u, 0x00800001u,
            0x00000001u, 0x00002000u, 0x00800000u, 0x00802001u,
            0x00000080u, 0x00800000u, 0x00002001u, 0x00002080u,
            0x00800081u, 0x00000001u, 0x00002080u, 0x00800080u,
            0x00002000u, 0x00802080u, 0x00802081u, 0x00000081u,
            0x00800080u, 0x00800001u, 0x00802000u, 0x00802081u,
            0x00000081u, 0x00000000u, 0x00000000u, 0x00802000u,
            0x00002080u, 0x00800080u, 0x00800081u, 0x00000001u,
            0x00802001u, 0x00002081u, 0x00002081u, 0x00000080u,
            0x00802081u, 0x00000081u, 0x00000001u, 0x00002000u,
            0x00800001u, 0x00002001u, 0x00802080u, 0x00800081u,
            0x00002001u, 0x00002080u, 0x00800000u, 0x00802001u,
            0x00000080u, 0x00800000u, 0x00002000u, 0x00802080u
        };
        static constexpr std::array<std::uint32_t, 64> kSp5 = {
            0x00000100u, 0x02080100u, 0x02080000u, 0x42000100u,
            0x00080000u, 0x00000100u, 0x40000000u, 0x02080000u,
            0x40080100u, 0x00080000u, 0x02000100u, 0x40080100u,
            0x42000100u, 0x42080000u, 0x00080100u, 0x40000000u,
            0x02000000u, 0x40080000u, 0x40080000u, 0x00000000u,
            0x40000100u, 0x42080100u, 0x42080100u, 0x02000100u,
            0x42080000u, 0x40000100u, 0x00000000u, 0x42000000u,
            0x02080100u, 0x02000000u, 0x42000000u, 0x00080100u,
            0x00080000u, 0x42000100u, 0x00000100u, 0x02000000u,
            0x40000000u, 0x02080000u, 0x42000100u, 0x40080100u,
            0x02000100u, 0x40000000u, 0x42080000u, 0x02080100u,
            0x40080100u, 0x00000100u, 0x02000000u, 0x42080000u,
            0x42080100u, 0x00080100u, 0x42000000u, 0x42080100u,
            0x02080000u, 0x00000000u, 0x40080000u, 0x42000000u,
            0x00080100u, 0x02000100u, 0x40000100u, 0x00080000u,
            0x00000000u, 0x40080000u, 0x02080100u, 0x40000100u
        };
        static constexpr std::array<std::uint32_t, 64> kSp6 = {
            0x20000010u, 0x20400000u, 0x00004000u, 0x20404010u,
            0x20400000u, 0x00000010u, 0x20404010u, 0x00400000u,
            0x20004000u, 0x00404010u, 0x00400000u, 0x20000010u,
            0x00400010u, 0x20004000u, 0x20000000u, 0x00004010u,
            0x00000000u, 0x00400010u, 0x20004010u, 0x00004000u,
            0x00404000u, 0x20004010u, 0x00000010u, 0x20400010u,
            0x20400010u, 0x00000000u, 0x00404010u, 0x20404000u,
            0x00004010u, 0x00404000u, 0x20404000u, 0x20000000u,
            0x20004000u, 0x00000010u, 0x20400010u, 0x00404000u,
            0x20404010u, 0x00400000u, 0x00004010u, 0x20000010u,
            0x00400000u, 0x20004000u, 0x20000000u, 0x00004010u,
            0x20000010u, 0x20404010u, 0x00404000u, 0x20400000u,
            0x00404010u, 0x20404000u, 0x00000000u, 0x20400010u,
            0x00000010u, 0x00004000u, 0x20400000u, 0x00404010u,
            0x00004000u, 0x00400010u, 0x20004010u, 0x00000000u,
            0x20404000u, 0x20000000u, 0x00400010u, 0x20004010u
        };
        static constexpr std::array<std::uint32_t, 64> kSp7 = {
            0x00200000u, 0x04200002u, 0x04000802u, 0x00000000u,
            0x00000800u, 0x04000802u, 0x00200802u, 0x04200800u,
            0x04200802u, 0x00200000u, 0x00000000u, 0x04000002u,
            0x00000002u, 0x04000000u, 0x04200002u, 0x00000802u,
            0x04000800u, 0x00200802u, 0x00200002u, 0x04000800u,
            0x04000002u, 0x04200000u, 0x04200800u, 0x00200002u,
            0x04200000u, 0x00000800u, 0x00000802u, 0x04200802u,
            0x00200800u, 0x00000002u, 0x04000000u, 0x00200800u,
            0x04000000u, 0x00200800u, 0x00200000u, 0x04000802u,
            0x04000802u, 0x04200002u, 0x04200002u, 0x00000002u,
            0x00200002u, 0x04000000u, 0x04000800u, 0x00200000u,
            0x04200800u, 0x00000802u, 0x00200802u, 0x04200800u,
            0x00000802u, 0x04000002u, 0x04200802u, 0x04200000u,
            0x00200800u, 0x00000000u, 0x00000002u, 0x04200802u,
            0x00000000u, 0x00200802u, 0x04200000u, 0x00000800u,
            0x04000002u, 0x04000800u, 0x00000800u, 0x00200002u
        };
        static constexpr std::array<std::uint32_t, 64> kSp8 = {
            0x10001040u, 0x00001000u, 0x00040000u, 0x10041040u,
            0x10000000u, 0x10001040u, 0x00000040u, 0x10000000u,
            0x00040040u, 0x10040000u, 0x10041040u, 0x00041000u,
            0x10041000u, 0x00041040u, 0x00001000u, 0x00000040u,
            0x10040000u, 0x10000040u, 0x10001000u, 0x00001040u,
            0x00041000u, 0x00040040u, 0x10040040u, 0x10041000u,
            0x00001040u, 0x00000000u, 0x00000000u, 0x10040040u,
            0x10000040u, 0x10001000u, 0x00041040u, 0x00040000u,
            0x00041040u, 0x00040000u, 0x10041000u, 0x00001000u,
            0x00000040u, 0x10040040u, 0x00001000u, 0x00041040u,
            0x10001000u, 0x00000040u, 0x10000040u, 0x10040000u,
            0x10040040u, 0x10000000u, 0x00040000u, 0x10001040u,
            0x00000000u, 0x10041040u, 0x00040040u, 0x10000040u,
            0x10040000u, 0x10001000u, 0x10001040u, 0x00000000u,
            0x10041040u, 0x00041000u, 0x00041000u, 0x00001040u,
            0x00001040u, 0x00040040u, 0x10000000u, 0x10041000u
        };

        std::uint32_t leftt = load_be32(block);
        std::uint32_t right = load_be32(block + 4);

        std::uint32_t work = ((leftt >> 4) ^ right) & 0x0f0f0f0fu;
        right ^= work;
        leftt ^= (work << 4);
        work = ((leftt >> 16) ^ right) & 0x0000ffffu;
        right ^= work;
        leftt ^= (work << 16);
        work = ((right >> 2) ^ leftt) & 0x33333333u;
        leftt ^= work;
        right ^= (work << 2);
        work = ((right >> 8) ^ leftt) & 0x00ff00ffu;
        leftt ^= work;
        right ^= (work << 8);
        right = std::rotl(right, 1);
        work = (leftt ^ right) & 0xaaaaaaaau;
        leftt ^= work;
        right ^= work;
        leftt = std::rotl(leftt, 1);

        const std::uint32_t* keys = knl.data();
        for (int round = 0; round < 8; ++round) {
            work = std::rotr(right, 4) ^ *keys++;
            std::uint32_t fval =
                kSp7[ work        & 0x3fu] |
                kSp5[(work >>  8) & 0x3fu] |
                kSp3[(work >> 16) & 0x3fu] |
                kSp1[(work >> 24) & 0x3fu];
            work = right ^ *keys++;
            fval |=
                kSp8[ work        & 0x3fu] |
                kSp6[(work >>  8) & 0x3fu] |
                kSp4[(work >> 16) & 0x3fu] |
                kSp2[(work >> 24) & 0x3fu];
            leftt ^= fval;

            work = std::rotr(leftt, 4) ^ *keys++;
            fval =
                kSp7[ work        & 0x3fu] |
                kSp5[(work >>  8) & 0x3fu] |
                kSp3[(work >> 16) & 0x3fu] |
                kSp1[(work >> 24) & 0x3fu];
            work = leftt ^ *keys++;
            fval |=
                kSp8[ work        & 0x3fu] |
                kSp6[(work >>  8) & 0x3fu] |
                kSp4[(work >> 16) & 0x3fu] |
                kSp2[(work >> 24) & 0x3fu];
            right ^= fval;
        }

        right = std::rotr(right, 1);
        work = (leftt ^ right) & 0xaaaaaaaau;
        leftt ^= work;
        right ^= work;
        leftt = std::rotr(leftt, 1);
        work = ((leftt >> 8) ^ right) & 0x00ff00ffu;
        right ^= work;
        leftt ^= (work << 8);
        work = ((leftt >> 2) ^ right) & 0x33333333u;
        right ^= work;
        leftt ^= (work << 2);
        work = ((right >> 16) ^ leftt) & 0x0000ffffu;
        leftt ^= work;
        right ^= (work << 16);
        work = ((right >> 4) ^ leftt) & 0x0f0f0f0fu;
        leftt ^= work;
        right ^= (work << 4);

        store_be32(block, right);
        store_be32(block + 4, leftt);
    }
};

[[nodiscard]] std::array<std::uint8_t, 8> derive_des_key(std::string_view password) noexcept {
    std::array<std::uint8_t, 8> key{};
    for (std::size_t i = 0; i < password.size(); ++i) {
        key[i & 7u] ^= static_cast<std::uint8_t>(password[i]);
    }
    return key;
}

void rc4_transform(std::uint8_t* data, std::size_t len, std::string_view password) noexcept {
    std::array<std::uint8_t, 256> state{};
    for (int i = 0; i < 256; ++i) {
        state[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i);
    }

    if (!password.empty()) {
        // 与原版 dp1.fne 一致：index1 为 8 位无符号字节。
        std::uint8_t index1 = 0;
        std::uint8_t index2 = 0;
        const std::size_t key_len = password.size();
        for (int counter = 0; counter < 256; ++counter) {
            const auto c = static_cast<std::size_t>(counter);
            index2 = static_cast<std::uint8_t>(
                static_cast<std::uint8_t>(password[index1]) + state[c] + index2);
            std::swap(state[c], state[index2]);
            index1 = static_cast<std::uint8_t>((static_cast<std::size_t>(index1) + 1u) % key_len);
        }
    }

    std::uint8_t x = 0;
    std::uint8_t y = 0;
    for (std::size_t i = 0; i < len; ++i) {
        x = static_cast<std::uint8_t>(x + 1u);
        y = static_cast<std::uint8_t>(state[x] + y);
        std::swap(state[x], state[y]);
        const auto xor_idx = static_cast<std::uint8_t>(state[x] + state[y]);
        data[i] ^= state[xor_idx];
    }
}

[[nodiscard]] edk::bytes run_crypt(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo,
    bool is_encrypt) noexcept {
    try {
        if (input.empty()) {
            return {};
        }

        const int mode = (algo.has_value() && *algo == 2) ? 2 : 1;
        if (mode == 2) {
            edk::bytes out(input.data(), input.data() + input.size());
            rc4_transform(bytes_mut_data(out), out.size(), password);
            return out;
        }

        constexpr std::size_t kMaxAbiBin =
            static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());
        const auto key = derive_des_key(password);
        DesContext ctx;
        ctx.init(key, !is_encrypt);

        if (is_encrypt) {
            if (input.size() > kMaxAbiBin - 12u) {
                return {};
            }
            const std::size_t rem = (input.size() + 4u) & 7u;
            const std::size_t pad = (rem > 0u) ? (8u - rem) : 0u;
            const std::size_t out_size = 4u + input.size() + pad;

            edk::bytes out(out_size, 0);
            auto* dst = bytes_mut_data(out);
            store_le32(dst, static_cast<std::uint32_t>(input.size()));
            std::memcpy(dst + 4, input.data(), input.size());

            for (std::size_t off = 0; off < out_size; off += 8u) {
                ctx.process_block(dst + off);
            }
            return out;
        }

        if ((input.size() & 7u) != 0u || input.size() < 8u) {
            return {};
        }

        edk::bytes buf(input.data(), input.data() + input.size());
        auto* ptr = bytes_mut_data(buf);
        for (std::size_t off = 0; off < input.size(); off += 8u) {
            ctx.process_block(ptr + off);
        }

        const auto orig_len = static_cast<std::int32_t>(load_le32(ptr));
        const auto in_sz = static_cast<std::int64_t>(input.size());
        if (orig_len <= 0 || in_sz >= static_cast<std::int64_t>(orig_len) + 12 ||
            static_cast<std::int64_t>(orig_len) > in_sz - 4) {
            return {};
        }

        return edk::bytes(ptr + 4, ptr + 4 + static_cast<std::size_t>(orig_len));
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

} // namespace

std::int32_t compress_to_buffer(
    std::uint8_t* dest,
    std::uint32_t dest_len,
    const std::uint8_t* src,
    std::int32_t src_len) noexcept {
    if (!dest) {
        if (src_len < 0) {
            return -1;
        }
        const std::int64_t required =
            static_cast<std::int64_t>(src_len) + (src_len / 1000) + 1032;
        if (required > static_cast<std::int64_t>((std::numeric_limits<std::int32_t>::max)())) {
            return -1;
        }
        return static_cast<std::int32_t>(required);
    }
    if (src_len < 0 || dest_len < 8u) {
        return -1;
    }

    store_le32(dest, kZipFileMark);
    store_le32(dest + 4, static_cast<std::uint32_t>(src_len));
    if (src_len == 0) {
        return 8;
    }
    if (!src) {
        return -1;
    }

    z_size_t out_len = static_cast<z_size_t>(dest_len) - 8u;
    const int err = compress_z(dest + 8, &out_len, src, static_cast<z_size_t>(src_len));
    if (err != Z_OK ||
        out_len > static_cast<z_size_t>((std::numeric_limits<std::int32_t>::max)()) - 8u) {
        return -1;
    }
    return static_cast<std::int32_t>(out_len + 8u);
}

edk::bytes compress_data(edk::bytes_view input) noexcept {
    try {
        constexpr std::size_t kHeaderSize = 8u;
        constexpr std::size_t kMaxAbiBin =
            static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());

        if (input.size() > kMaxAbiBin) {
            return {};
        }

        if (input.empty()) {
            edk::bytes out(kHeaderSize, 0);
            auto* dst = bytes_mut_data(out);
            store_le32(dst, kZipFileMark);
            store_le32(dst + 4, 0u);
            return out;
        }

        const z_size_t bound = compressBound_z(input.size());
        if (bound == static_cast<z_size_t>(-1) || bound > kMaxAbiBin - kHeaderSize) {
            return {};
        }

        edk::bytes out(kHeaderSize + bound, 0);
        auto* dst = bytes_mut_data(out);
        store_le32(dst, kZipFileMark);
        store_le32(dst + 4, static_cast<std::uint32_t>(input.size()));

        z_size_t compressed_len = bound;
        const int err = compress_z(dst + kHeaderSize, &compressed_len, input.data(), input.size());
        if (err != Z_OK) {
            return {};
        }

        out.resize(kHeaderSize + compressed_len);
        return out;
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

edk::bytes uncompress_data(edk::bytes_view input) noexcept {
    try {
        constexpr std::size_t kHeaderSize = 8u;
        constexpr std::size_t kMaxAbiBin =
            static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());

        if (input.size() < kHeaderSize) {
            return {};
        }

        const std::uint32_t mark = load_le32(input.data());
        if (mark != kZipFileMark) {
            return {};
        }

        const auto declared_len = static_cast<std::int32_t>(load_le32(input.data() + 4));
        if (declared_len <= 0) {
            return {};
        }

        // 原版 dp1.fne 按 (declared_len * 2) 作为解压输出上限；
        // 这里使用流式 inflate 按需扩容，防止伪造超大头部长度触发一次性数 GB 分配。
        const std::uint64_t doubled = static_cast<std::uint64_t>(declared_len) * 2ull;
        const std::size_t max_out = static_cast<std::size_t>((std::min)(
            doubled, static_cast<std::uint64_t>(kMaxAbiBin)));

        z_stream strm{};
        strm.zalloc = nullptr;
        strm.zfree = nullptr;
        strm.opaque = nullptr;
        if (inflateInit(&strm) != Z_OK) {
            return {};
        }

        struct InflateGuard {
            z_stream* s;
            ~InflateGuard() noexcept { inflateEnd(s); }
        } guard{ &strm };

        constexpr std::size_t kInitialCapLimit = 262144u; // 初始上限 256 KiB
        const std::size_t declared_sz = static_cast<std::size_t>(declared_len);
        const std::size_t initial_size = (std::min)(max_out, (std::min)(declared_sz, kInitialCapLimit));

        edk::bytes out(initial_size, 0);
        std::size_t total_out = 0;
        std::size_t in_offset = kHeaderSize;
        const std::size_t in_end = input.size();
        constexpr std::size_t kMaxChunk = static_cast<std::size_t>((std::numeric_limits<uInt>::max)());

        for (;;) {
            if (strm.avail_in == 0 && in_offset < in_end) {
                const std::size_t chunk = (std::min)(in_end - in_offset, kMaxChunk);
                strm.next_in = const_cast<Bytef*>(input.data() + in_offset);
                strm.avail_in = static_cast<uInt>(chunk);
                in_offset += chunk;
            }

            if (total_out == out.size()) {
                if (out.size() >= max_out) {
                    std::uint8_t probe = 0;
                    strm.next_out = &probe;
                    strm.avail_out = 1;
                    const int err = inflate(&strm, Z_NO_FLUSH);
                    if (err == Z_STREAM_END && strm.avail_out == 1) {
                        out.resize(total_out);
                        return out;
                    }
                    return {};
                }

                std::size_t next_size = (out.size() <= max_out / 2u) ? (out.size() * 2u) : max_out;
                if (out.size() < declared_sz && next_size > declared_sz) {
                    next_size = declared_sz;
                }
                if (next_size <= out.size()) {
                    next_size = max_out;
                }
                out.resize(next_size);
            }

            const std::size_t avail = (std::min)(out.size() - total_out, kMaxChunk);
            strm.next_out = bytes_mut_data(out) + total_out;
            strm.avail_out = static_cast<uInt>(avail);

            const int err = inflate(&strm, Z_NO_FLUSH);
            total_out += avail - static_cast<std::size_t>(strm.avail_out);

            if (err == Z_STREAM_END) {
                out.resize(total_out);
                return out;
            }
            if (err != Z_OK) {
                return {};
            }
        }
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

std::array<std::uint8_t, 16> md5_digest(edk::bytes_view input) noexcept {
    std::array<std::uint32_t, 4> state = {
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u
    };

    const std::uint8_t* ptr = input.data();
    std::size_t len = input.size();
    const std::uint64_t bit_len = static_cast<std::uint64_t>(len) << 3;

    while (len >= 64u) {
        md5_transform(state, ptr);
        ptr += 64u;
        len -= 64u;
    }

    std::array<std::uint8_t, 64> tail{};
    if (len > 0) {
        std::memcpy(tail.data(), ptr, len);
    }
    tail[len] = 0x80u;
    if (len >= 56u) {
        md5_transform(state, tail.data());
        tail.fill(0);
    }

    store_le32(tail.data() + 56, static_cast<std::uint32_t>(bit_len & 0xFFFFFFFFull));
    store_le32(tail.data() + 60, static_cast<std::uint32_t>((bit_len >> 32) & 0xFFFFFFFFull));
    md5_transform(state, tail.data());

    std::array<std::uint8_t, 16> digest{};
    for (std::size_t i = 0; i < 4; ++i) {
        store_le32(digest.data() + i * 4, state[i]);
    }
    return digest;
}

void md5_hex_to_buffer(edk::bytes_view input, char* out) noexcept {
    if (!out) {
        return;
    }
    static constexpr char kHexLower[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
    };
    const auto digest = md5_digest(input);
    for (std::size_t i = 0; i < 16; ++i) {
        out[i * 2] = kHexLower[digest[i] >> 4];
        out[i * 2 + 1] = kHexLower[digest[i] & 0x0Fu];
    }
    out[32] = '\0';
}

std::string md5_hex(edk::bytes_view input) {
    char buf[33];
    md5_hex_to_buffer(input, buf);
    return std::string(buf, 32);
}

edk::bytes encrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo) {
    return run_crypt(input, password, algo, true);
}

edk::bytes decrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo) {
    return run_crypt(input, password, algo, false);
}

} // namespace edk_lib::dp1
