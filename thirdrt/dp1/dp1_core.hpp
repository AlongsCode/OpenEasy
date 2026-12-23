#pragma once

#include <edk.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "third_party/zlib/zlib.h"

namespace edk_lib::dp1 {

// ============================================================================
// Wire-Format & Little-Endian Helpers
// ============================================================================

inline constexpr std::uint32_t kZipFileMark = 54398733u; // 0x033E0F0D (MY_ZIPFILE_MARK)

template <typename Bytes>
[[nodiscard]] inline std::uint8_t* bytes_mut_data(Bytes& b) noexcept {
    if constexpr (requires { b.mutable_data(); }) {
        return b.mutable_data();
    } else {
        return b.data();
    }
}

[[nodiscard]] inline std::uint32_t load_le32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

inline void store_le32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

[[nodiscard]] inline std::uint32_t load_be32(const std::uint8_t* p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

inline void store_be32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<std::uint8_t>(v & 0xFFu);
}

// ============================================================================
// 1. Zlib Compression / Decompression (commands 0 & 1)
// ============================================================================

[[nodiscard]] inline std::int32_t compress_to_buffer(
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

[[nodiscard]] inline edk::bytes compress_data(edk::bytes_view input) noexcept {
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

[[nodiscard]] inline edk::bytes uncompress_data(edk::bytes_view input) noexcept {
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
            // Matches dp1.fne for declared_len == 0 (empty bin) and fixes its crash on negative length.
            return {};
        }

        // Original dp1.fne allocates (declared_len * 2) bytes to tolerate slight header underestimate,
        // while failing when decompressed output exceeds 2 * declared_len.
        // Use streaming inflate with gradual buffer growth so corrupt/malicious huge declared_len
        // headers cannot trigger multi-GB upfront allocation or zip-bomb OOM.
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

        constexpr std::size_t kInitialCapLimit = 262144u; // 256 KiB cap before data is verified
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
                    // Output buffer reached max_out; probe with 1 byte in case only trailer bytes remain.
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

// ============================================================================
// 2. MD5 Digest (RFC 1321, command 2)
// ============================================================================

namespace detail {

inline void md5_transform(std::array<std::uint32_t, 4>& state, const std::uint8_t block[64]) noexcept {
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

} // namespace detail

[[nodiscard]] inline std::array<std::uint8_t, 16> md5_digest(edk::bytes_view input) noexcept {
    std::array<std::uint32_t, 4> state = {
        0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u
    };

    const std::uint8_t* ptr = input.data();
    std::size_t len = input.size();
    const std::uint64_t bit_len = static_cast<std::uint64_t>(len) << 3;

    while (len >= 64u) {
        detail::md5_transform(state, ptr);
        ptr += 64u;
        len -= 64u;
    }

    std::array<std::uint8_t, 64> tail{};
    if (len > 0) {
        std::memcpy(tail.data(), ptr, len);
    }
    tail[len] = 0x80u;
    if (len >= 56u) {
        detail::md5_transform(state, tail.data());
        tail.fill(0);
    }

    store_le32(tail.data() + 56, static_cast<std::uint32_t>(bit_len & 0xFFFFFFFFull));
    store_le32(tail.data() + 60, static_cast<std::uint32_t>((bit_len >> 32) & 0xFFFFFFFFull));
    detail::md5_transform(state, tail.data());

    std::array<std::uint8_t, 16> digest{};
    for (std::size_t i = 0; i < 4; ++i) {
        store_le32(digest.data() + i * 4, state[i]);
    }
    return digest;
}

inline void md5_hex_to_buffer(edk::bytes_view input, char* out) noexcept {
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

[[nodiscard]] inline std::string md5_hex(edk::bytes_view input) {
    char buf[33];
    md5_hex_to_buffer(input, buf);
    return std::string(buf, 32);
}

// ============================================================================
// 3. DES (VNC-modified D3DES V5.09) & RC4 (commands 3 & 4)
// ============================================================================

namespace detail {

struct DesContext {
    std::array<std::uint32_t, 32> knl{};

    // Original dp1 uses AT&T VNC-modified D3DES where bytebit[] is LSB-first
    // (ignoring MSB bit 7 of each key byte instead of standard DES LSB bit 0).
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

        // cookey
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

        // Initial permutation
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

        // Final permutation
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

[[nodiscard]] inline std::array<std::uint8_t, 8> derive_des_key(std::string_view password) noexcept {
    std::array<std::uint8_t, 8> key{};
    for (std::size_t i = 0; i < password.size(); ++i) {
        key[i & 7u] ^= static_cast<std::uint8_t>(password[i]);
    }
    return key;
}

inline void rc4_transform(std::uint8_t* data, std::size_t len, std::string_view password) noexcept {
    std::array<std::uint8_t, 256> state{};
    for (int i = 0; i < 256; ++i) {
        state[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(i);
    }

    if (!password.empty()) {
        // Exact match to original dp1.fne: index1 is 8-bit unsigned char!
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

[[nodiscard]] inline edk::bytes run_crypt(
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

        // DES (mode == 1)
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

        // DES decrypt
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

} // namespace detail

[[nodiscard]] inline edk::bytes encrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo) {
    return detail::run_crypt(input, password, algo, true);
}

[[nodiscard]] inline edk::bytes decrypt_data(
    edk::bytes_view input,
    std::string_view password,
    std::optional<std::int32_t> algo) {
    return detail::run_crypt(input, password, algo, false);
}

// ============================================================================
// 4. BigUInt & RSA Digital Signature / Verification (commands 5 & 6)
// ============================================================================

namespace detail {

class BigUInt {
public:
    // Little-endian base-2^32 limbs; canonical zero has limbs.empty().
    std::vector<std::uint32_t> limbs;

    BigUInt() = default;
    explicit BigUInt(std::uint32_t v) {
        if (v != 0u) limbs.push_back(v);
    }

    [[nodiscard]] bool is_zero() const noexcept { return limbs.empty(); }
    [[nodiscard]] bool is_one() const noexcept { return limbs.size() == 1 && limbs[0] == 1u; }
    [[nodiscard]] bool is_odd() const noexcept { return !limbs.empty() && ((limbs[0] & 1u) != 0u); }

    void trim() noexcept {
        while (!limbs.empty() && limbs.back() == 0u) {
            limbs.pop_back();
        }
    }

    [[nodiscard]] std::size_t bit_length() const noexcept {
        if (limbs.empty()) return 0;
        return (limbs.size() - 1u) * 32u + static_cast<std::size_t>(32 - std::countl_zero(limbs.back()));
    }

    [[nodiscard]] bool get_bit(std::size_t idx) const noexcept {
        const std::size_t w = idx >> 5;
        if (w >= limbs.size()) return false;
        return ((limbs[w] >> (idx & 31u)) & 1u) != 0u;
    }

    [[nodiscard]] static int cmp(const BigUInt& a, const BigUInt& b) noexcept {
        if (a.limbs.size() != b.limbs.size()) {
            return a.limbs.size() < b.limbs.size() ? -1 : 1;
        }
        for (std::size_t i = a.limbs.size(); i > 0; --i) {
            const std::uint32_t la = a.limbs[i - 1];
            const std::uint32_t lb = b.limbs[i - 1];
            if (la != lb) return la < lb ? -1 : 1;
        }
        return 0;
    }

    [[nodiscard]] static BigUInt add(const BigUInt& a, const BigUInt& b) {
        const std::size_t n = (std::max)(a.limbs.size(), b.limbs.size());
        BigUInt res;
        res.limbs.resize(n, 0);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint64_t av = (i < a.limbs.size()) ? a.limbs[i] : 0u;
            const std::uint64_t bv = (i < b.limbs.size()) ? b.limbs[i] : 0u;
            const std::uint64_t sum = av + bv + carry;
            res.limbs[i] = static_cast<std::uint32_t>(sum);
            carry = sum >> 32;
        }
        if (carry) res.limbs.push_back(static_cast<std::uint32_t>(carry));
        res.trim();
        return res;
    }

    // Assumes a >= b
    [[nodiscard]] static BigUInt sub(const BigUInt& a, const BigUInt& b) {
        BigUInt res;
        res.limbs.resize(a.limbs.size(), 0);
        std::int64_t borrow = 0;
        for (std::size_t i = 0; i < a.limbs.size(); ++i) {
            const std::int64_t av = static_cast<std::int64_t>(a.limbs[i]);
            const std::int64_t bv = (i < b.limbs.size()) ? static_cast<std::int64_t>(b.limbs[i]) : 0;
            std::int64_t diff = av - bv - borrow;
            if (diff < 0) {
                diff += (1LL << 32);
                borrow = 1;
            } else {
                borrow = 0;
            }
            res.limbs[i] = static_cast<std::uint32_t>(diff);
        }
        res.trim();
        return res;
    }

    [[nodiscard]] static BigUInt mul(const BigUInt& a, const BigUInt& b) {
        if (a.is_zero() || b.is_zero()) return {};
        BigUInt res;
        res.limbs.assign(a.limbs.size() + b.limbs.size(), 0u);
        for (std::size_t i = 0; i < a.limbs.size(); ++i) {
            std::uint64_t carry = 0;
            const std::uint64_t ai = a.limbs[i];
            for (std::size_t j = 0; j < b.limbs.size(); ++j) {
                const std::uint64_t prod = ai * b.limbs[j] + res.limbs[i + j] + carry;
                res.limbs[i + j] = static_cast<std::uint32_t>(prod);
                carry = prod >> 32;
            }
            res.limbs[i + b.limbs.size()] = static_cast<std::uint32_t>(carry);
        }
        res.trim();
        return res;
    }

    // Knuth Algorithm D: returns {quotient, remainder}. If v == 0, returns {0, 0}.
    [[nodiscard]] static std::pair<BigUInt, BigUInt> divmod(const BigUInt& u, const BigUInt& v) {
        if (v.is_zero()) return { {}, {} };
        const int c = cmp(u, v);
        if (c < 0) return { {}, u };
        if (c == 0) return { BigUInt(1u), {} };

        if (v.limbs.size() == 1) {
            const std::uint64_t d = v.limbs[0];
            BigUInt q;
            q.limbs.resize(u.limbs.size(), 0u);
            std::uint64_t rem = 0;
            for (std::size_t i = u.limbs.size(); i > 0; --i) {
                const std::uint64_t cur = (rem << 32) | u.limbs[i - 1];
                q.limbs[i - 1] = static_cast<std::uint32_t>(cur / d);
                rem = cur % d;
            }
            q.trim();
            return { std::move(q), BigUInt(static_cast<std::uint32_t>(rem)) };
        }

        const std::size_t n = v.limbs.size();
        const std::size_t m = u.limbs.size() - n;
        const int s = std::countl_zero(v.limbs.back());

        // Normalize v and u by shifting left s bits
        std::vector<std::uint32_t> vn(n, 0u);
        if (s > 0) {
            for (std::size_t i = n - 1; i > 0; --i) {
                vn[i] = (v.limbs[i] << s) | (v.limbs[i - 1] >> (32 - s));
            }
            vn[0] = v.limbs[0] << s;
        } else {
            vn = v.limbs;
        }

        std::vector<std::uint32_t> un(m + n + 1, 0u);
        if (s > 0) {
            un[m + n] = u.limbs[m + n - 1] >> (32 - s);
            for (std::size_t i = m + n - 1; i > 0; --i) {
                un[i] = (u.limbs[i] << s) | (u.limbs[i - 1] >> (32 - s));
            }
            un[0] = u.limbs[0] << s;
        } else {
            std::copy(u.limbs.begin(), u.limbs.end(), un.begin());
        }

        BigUInt q;
        q.limbs.assign(m + 1, 0u);
        constexpr std::uint64_t kBase = 1ULL << 32;

        for (std::size_t j_rev = 0; j_rev <= m; ++j_rev) {
            const std::size_t j = m - j_rev;
            const std::uint64_t num = (static_cast<std::uint64_t>(un[j + n]) << 32) | un[j + n - 1];
            std::uint64_t qhat = num / vn[n - 1];
            std::uint64_t rhat = num % vn[n - 1];

            while (qhat >= kBase ||
                   qhat * vn[n - 2] > (rhat << 32) + un[j + n - 2]) {
                --qhat;
                rhat += vn[n - 1];
                if (rhat >= kBase) break;
            }

            // Multiply and subtract qhat * vn from un[j .. j + n]
            std::int64_t borrow = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint64_t p = qhat * vn[i];
                const std::int64_t t = static_cast<std::int64_t>(un[j + i]) -
                                       static_cast<std::int64_t>(p & 0xFFFFFFFFull) - borrow;
                un[j + i] = static_cast<std::uint32_t>(t);
                borrow = static_cast<std::int64_t>(p >> 32) - (t >> 32);
            }
            const std::int64_t top = static_cast<std::int64_t>(un[j + n]) - borrow;
            un[j + n] = static_cast<std::uint32_t>(top);

            if (top < 0) {
                // Qhat was 1 too large; add vn back
                --qhat;
                std::uint64_t carry = 0;
                for (std::size_t i = 0; i < n; ++i) {
                    const std::uint64_t sum = static_cast<std::uint64_t>(un[j + i]) + vn[i] + carry;
                    un[j + i] = static_cast<std::uint32_t>(sum);
                    carry = sum >> 32;
                }
                un[j + n] = static_cast<std::uint32_t>(un[j + n] + carry);
            }

            q.limbs[j] = static_cast<std::uint32_t>(qhat);
        }

        // Unnormalize remainder
        BigUInt r;
        r.limbs.resize(n, 0u);
        if (s > 0) {
            for (std::size_t i = 0; i + 1 < n; ++i) {
                r.limbs[i] = (un[i] >> s) | (un[i + 1] << (32 - s));
            }
            r.limbs[n - 1] = un[n - 1] >> s;
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                r.limbs[i] = un[i];
            }
        }

        q.trim();
        r.trim();
        return { std::move(q), std::move(r) };
    }

    [[nodiscard]] static BigUInt mod(const BigUInt& a, const BigUInt& m) {
        return divmod(a, m).second;
    }

    // Modular inverse a^-1 mod m.
    // Returns {true, inv} if gcd(a, m) == 1, else {false, gcd(a, m)} matching FreeLIP zinv().
    [[nodiscard]] static std::pair<bool, BigUInt> modinv(const BigUInt& a, const BigUInt& m) {
        if (m.is_zero() || m.is_one()) return { false, {} };
        BigUInt r0 = m;
        BigUInt r1 = mod(a, m);
        BigUInt t0;
        BigUInt t1(1u);
        bool t0_neg = false;
        bool t1_neg = false;

        while (!r1.is_zero()) {
            auto [q, r2] = divmod(r0, r1);
            BigUInt qt1 = mul(q, t1);
            // t2 = t0 - q * t1 (signed)
            BigUInt t2;
            bool t2_neg = false;
            if (t0_neg == t1_neg) {
                if (cmp(t0, qt1) >= 0) {
                    t2 = sub(t0, qt1);
                    t2_neg = t0_neg;
                } else {
                    t2 = sub(qt1, t0);
                    t2_neg = !t0_neg;
                }
            } else {
                t2 = add(t0, qt1);
                t2_neg = t0_neg;
            }
            if (t2.is_zero()) t2_neg = false;

            r0 = std::move(r1);
            r1 = std::move(r2);
            t0 = std::move(t1);
            t0_neg = t1_neg;
            t1 = std::move(t2);
            t1_neg = t2_neg;
        }

        if (!r0.is_one()) return { false, std::move(r0) };
        if (t0_neg && !t0.is_zero()) {
            BigUInt rem = mod(t0, m);
            return { true, rem.is_zero() ? BigUInt{} : sub(m, rem) };
        }
        return { true, mod(t0, m) };
    }

    // Fast CIOS Montgomery modular multiplication for odd modulus n (a, b < n)
    [[nodiscard]] static BigUInt mont_mul(
        const BigUInt& a,
        const BigUInt& b,
        const BigUInt& n,
        std::uint32_t n0inv,
        std::vector<std::uint32_t>& scratch) {
        const std::size_t k = n.limbs.size();
        scratch.assign(k + 2, 0u);

        for (std::size_t i = 0; i < k; ++i) {
            const std::uint64_t ai = (i < a.limbs.size()) ? a.limbs[i] : 0u;
            std::uint64_t carry = 0;
            for (std::size_t j = 0; j < k; ++j) {
                const std::uint64_t bj = (j < b.limbs.size()) ? b.limbs[j] : 0u;
                const std::uint64_t prod = ai * bj + scratch[j] + carry;
                scratch[j] = static_cast<std::uint32_t>(prod);
                carry = prod >> 32;
            }
            const std::uint64_t sum = static_cast<std::uint64_t>(scratch[k]) + carry;
            scratch[k] = static_cast<std::uint32_t>(sum);
            scratch[k + 1] = static_cast<std::uint32_t>(sum >> 32);

            const std::uint32_t m = scratch[0] * n0inv;
            std::uint64_t carry2 = (static_cast<std::uint64_t>(m) * n.limbs[0] + scratch[0]) >> 32;
            for (std::size_t j = 1; j < k; ++j) {
                const std::uint64_t prod = static_cast<std::uint64_t>(m) * n.limbs[j] + scratch[j] + carry2;
                scratch[j - 1] = static_cast<std::uint32_t>(prod);
                carry2 = prod >> 32;
            }
            const std::uint64_t sum2 = static_cast<std::uint64_t>(scratch[k]) + carry2;
            scratch[k - 1] = static_cast<std::uint32_t>(sum2);
            scratch[k] = static_cast<std::uint32_t>(scratch[k + 1] + (sum2 >> 32));
            scratch[k + 1] = 0u;
        }

        // Conditional final subtraction if scratch[0..k] >= n
        bool ge = (scratch[k] != 0u);
        if (!ge) {
            ge = true;
            for (std::size_t i = k; i > 0; --i) {
                if (scratch[i - 1] != n.limbs[i - 1]) {
                    ge = scratch[i - 1] > n.limbs[i - 1];
                    break;
                }
            }
        }
        if (ge) {
            std::int64_t borrow = 0;
            for (std::size_t i = 0; i < k; ++i) {
                std::int64_t diff = static_cast<std::int64_t>(scratch[i]) -
                                    static_cast<std::int64_t>(n.limbs[i]) - borrow;
                if (diff < 0) {
                    diff += (1LL << 32);
                    borrow = 1;
                } else {
                    borrow = 0;
                }
                scratch[i] = static_cast<std::uint32_t>(diff);
            }
        }

        BigUInt res;
        res.limbs.assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(k));
        res.trim();
        return res;
    }

    // Computes (base ^ exp) mod n for n > 0, exp > 0.
    [[nodiscard]] static BigUInt modexp(const BigUInt& base_in, const BigUInt& exp, const BigUInt& n) {
        if (n.is_zero() || n.is_one()) return {};
        const BigUInt base = mod(base_in, n);
        if (exp.is_zero()) return BigUInt(1u);
        if (base.is_zero()) return {};

        if (!n.is_odd()) {
            // Even modulus fallback: binary square-and-multiply with Knuth divmod
            BigUInt acc(1u);
            const std::size_t bits = exp.bit_length();
            for (std::size_t i = bits; i > 0; --i) {
                acc = mod(mul(acc, acc), n);
                if (exp.get_bit(i - 1)) {
                    acc = mod(mul(acc, base), n);
                }
            }
            return acc;
        }

        // Odd modulus: 4-bit fixed-window CIOS Montgomery exponentiation
        const std::size_t k = n.limbs.size();
        std::uint32_t inv = 1u;
        for (int i = 0; i < 5; ++i) {
            inv *= (2u - n.limbs[0] * inv);
        }
        const std::uint32_t n0inv = 0u - inv;

        BigUInt r2_pow;
        r2_pow.limbs.assign(2u * k + 1u, 0u);
        r2_pow.limbs[2u * k] = 1u;
        const BigUInt r2 = mod(r2_pow, n);

        std::vector<std::uint32_t> scratch;
        scratch.reserve(k + 2);

        const BigUInt one(1u);
        std::array<BigUInt, 16> table{};
        table[0] = mont_mul(one, r2, n, n0inv, scratch);  // 1 in Montgomery form
        table[1] = mont_mul(base, r2, n, n0inv, scratch); // base in Montgomery form
        for (std::size_t i = 2; i < 16; ++i) {
            table[i] = mont_mul(table[i - 1], table[1], n, n0inv, scratch);
        }

        BigUInt acc = table[0];
        const std::size_t total_nibbles = exp.limbs.size() * 8u;
        bool started = false;
        for (std::size_t nib = total_nibbles; nib > 0; --nib) {
            const std::size_t idx = nib - 1u;
            const std::uint32_t win = (exp.limbs[idx >> 3] >> ((idx & 7u) * 4u)) & 0xFu;
            if (!started) {
                if (win == 0u) continue;
                acc = table[win];
                started = true;
            } else {
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                if (win != 0u) {
                    acc = mont_mul(acc, table[win], n, n0inv, scratch);
                }
            }
        }

        return mont_mul(acc, one, n, n0inv, scratch);
    }
};

inline constexpr std::size_t kMaxRsaHexDigits = 2048u; // 8,192 bits (2x documented 4,096-bit max)

struct LipParsedInt {
    bool is_empty = false;
    bool negative = false;
    bool overflow = false;
    BigUInt mag;
};

[[nodiscard]] inline bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

[[nodiscard]] inline std::uint32_t lip_hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return static_cast<std::uint32_t>(c - '0');
    if (c >= 'A' && c <= 'F') return static_cast<std::uint32_t>(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return static_cast<std::uint32_t>(c - 'a' + 10);
    return 0u; // Exact match to FreeLIP value(c) default
}

// Mirrors FreeLIP zhsread(): skip leading whitespace, take first token, optional '-'/'_', hex nibbles.
// Strips leading zero-nibble characters before allocating limbs and enforces kMaxRsaHexDigits to
// prevent OOM and O(k^3) CPU DoS on hostile/corrupt oversized hex inputs.
[[nodiscard]] inline LipParsedInt parse_lip_hex(std::string_view sv) {
    std::size_t pos = 0;
    while (pos < sv.size() && is_ascii_space(sv[pos])) {
        ++pos;
    }
    std::size_t end = pos;
    while (end < sv.size() && !is_ascii_space(sv[end])) {
        ++end;
    }
    if (pos == end) {
        return { .is_empty = true, .negative = false, .overflow = false, .mag = {} };
    }

    std::string_view tok = sv.substr(pos, end - pos);
    bool neg = false;
    if (tok.front() == '-' || tok.front() == '_') {
        neg = true;
        tok.remove_prefix(1);
    }

    while (!tok.empty() && lip_hex_nibble(tok.front()) == 0u) {
        tok.remove_prefix(1);
    }
    if (tok.size() > kMaxRsaHexDigits) {
        return { .is_empty = false, .negative = false, .overflow = true, .mag = {} };
    }

    BigUInt mag;
    if (!tok.empty()) {
        const std::size_t num_limbs = (tok.size() + 7u) / 8u;
        mag.limbs.assign(num_limbs, 0u);
        std::size_t limb_idx = 0;
        std::size_t right = tok.size();
        while (right > 0) {
            const std::size_t chunk = (std::min)(right, std::size_t{ 8 });
            const std::size_t left = right - chunk;
            std::uint32_t word = 0;
            for (std::size_t i = left; i < right; ++i) {
                word = (word << 4) | lip_hex_nibble(tok[i]);
            }
            mag.limbs[limb_idx++] = word;
            right = left;
        }
        mag.trim();
    }
    if (mag.is_zero()) {
        neg = false;
    }
    return { .is_empty = false, .negative = neg, .overflow = false, .mag = std::move(mag) };
}

struct LipExpResult {
    bool is_null = false;
    bool negative = false;
    BigUInt mag;
};

[[nodiscard]] inline LipExpResult lip_expmod(
    const LipParsedInt& a,
    const LipParsedInt& e,
    const LipParsedInt& n) {
    // Exact FreeLIP zexpmod semantics:
    // 1. N missing (NULL) -> early return leaving C == NULL (zhswrite prints "00")
    if (n.is_empty) {
        return { .is_null = true, .negative = false, .mag = {} };
    }
    // 2. E missing or E == 0 -> result is +1 (even for negative/zero N)
    if (e.is_empty || e.mag.is_zero()) {
        return { .is_null = false, .negative = false, .mag = BigUInt(1u) };
    }
    // 3. A missing or N == 0 -> result is 0
    if (a.is_empty || n.mag.is_zero()) {
        return { .is_null = false, .negative = false, .mag = {} };
    }

    BigUInt base = BigUInt::mod(a.mag, n.mag);
    if (a.negative && !base.is_zero()) {
        base = BigUInt::sub(n.mag, base);
    }

    BigUInt res = BigUInt::modexp(base, e.mag, n.mag);
    if (n.negative) {
        // FreeLIP zmod produces a negative representative in (-|n|, 0], and FreeLIP zinv
        // returns early without modifying b when n < 0.
        if (res.is_zero()) {
            return { .is_null = false, .negative = false, .mag = {} };
        }
        return { .is_null = false, .negative = true, .mag = BigUInt::sub(n.mag, res) };
    }

    if (e.negative && !n.mag.is_one()) {
        auto [ok, inv_or_gcd] = BigUInt::modinv(res, n.mag);
        (void)ok;
        res = std::move(inv_or_gcd);
    }
    return { .is_null = false, .negative = false, .mag = std::move(res) };
}

[[nodiscard]] inline std::string format_lip_hex(const LipExpResult& val) {
    if (val.is_null) {
        return "00";
    }
    if (val.mag.is_zero()) {
        return "0";
    }
    static constexpr char kHexUpper[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
    };
    std::string out;
    out.reserve(val.mag.limbs.size() * 8u + (val.negative ? 1u : 0u));
    if (val.negative) {
        out.push_back('-');
    }
    const std::uint32_t top = val.mag.limbs.back();
    bool started = false;
    for (int shift = 28; shift >= 0; shift -= 4) {
        const std::uint32_t nib = (top >> shift) & 0xFu;
        if (!started && nib == 0u) continue;
        started = true;
        out.push_back(kHexUpper[nib]);
    }
    for (std::size_t i = val.mag.limbs.size() - 1u; i > 0; --i) {
        const std::uint32_t w = val.mag.limbs[i - 1u];
        for (int shift = 28; shift >= 0; shift -= 4) {
            out.push_back(kHexUpper[(w >> shift) & 0xFu]);
        }
    }
    return out;
}

[[nodiscard]] inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

} // namespace detail

[[nodiscard]] inline std::string rsa_sign(
    edk::bytes_view data,
    std::string_view priv_key_hex,
    std::string_view modulus_hex) noexcept {
    try {
        const std::string digest = md5_hex(data);
        const auto m = detail::parse_lip_hex(digest);
        const auto d = detail::parse_lip_hex(priv_key_hex);
        const auto n = detail::parse_lip_hex(modulus_hex);
        if (m.overflow || d.overflow || n.overflow) {
            return {};
        }
        const auto c = detail::lip_expmod(m, d, n);
        return detail::format_lip_hex(c);
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

[[nodiscard]] inline bool rsa_verify(
    edk::bytes_view data,
    std::string_view signature_hex,
    std::string_view pub_key_hex,
    std::string_view modulus_hex) noexcept {
    try {
        const auto c = detail::parse_lip_hex(signature_hex);
        const auto e = detail::parse_lip_hex(pub_key_hex);
        const auto n = detail::parse_lip_hex(modulus_hex);
        if (c.overflow || e.overflow || n.overflow) {
            return false;
        }
        const auto m = detail::lip_expmod(c, e, n);
        std::string recovered = detail::format_lip_hex(m);
        if (recovered.size() < 32u) {
            recovered.insert(0, 32u - recovered.size(), '0');
        }
        const std::string digest = md5_hex(data);
        return detail::ascii_iequals(recovered, digest);
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}

} // namespace edk_lib::dp1
