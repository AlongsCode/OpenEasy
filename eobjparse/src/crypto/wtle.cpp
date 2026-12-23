#include "eobjparse/crypto/wtle.hpp"

#include <algorithm>
#include <cstring>
#include <numeric>

#include "eobjparse/crypto/md5.hpp"

namespace eobjparse::crypto {

namespace {
constexpr std::size_t kHeaderSize = 8u;
constexpr std::size_t kDigestSize = 32u;
constexpr std::size_t kShellSize = kHeaderSize + kDigestSize;
constexpr std::size_t kPageSize = 4096u;
constexpr std::size_t kMaxModuleHintBytes = 1024u;
constexpr char kSourceHeader[kHeaderSize] = {'W', 'T', 'L', 'E', 1, 0, 0, 0};
constexpr char kModuleHeader[kHeaderSize] = {'W', 'T', 'L', 'E', 1, 0, 2, 0};

u32 ReadLe32(const u8* p) noexcept {
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8u) |
           (static_cast<u32>(p[2]) << 16u) | (static_cast<u32>(p[3]) << 24u);
}

void WriteLe32(u8* p, u32 v) noexcept {
    p[0] = static_cast<u8>(v & 0xFFu);
    p[1] = static_cast<u8>((v >> 8u) & 0xFFu);
    p[2] = static_cast<u8>((v >> 16u) & 0xFFu);
    p[3] = static_cast<u8>((v >> 24u) & 0xFFu);
}

class Rc4 {
public:
    Rc4(const std::array<u8, 256>& initial, std::span<const u8> key) : state_(initial) {
        u8 next = 0;
        for (std::size_t i = 0; i < state_.size(); ++i) {
            next = static_cast<u8>(next + state_[i] + key[i % key.size()]);
            std::swap(state_[i], state_[next]);
        }
    }

    u8 Next() noexcept {
        ++x_;
        y_ = static_cast<u8>(y_ + state_[x_]);
        std::swap(state_[x_], state_[y_]);
        return state_[static_cast<u8>(state_[x_] + state_[y_])];
    }

private:
    std::array<u8, 256> state_;
    u8 x_ = 0;
    u8 y_ = 0;
};

std::array<u8, 256> IdentityState() noexcept {
    std::array<u8, 256> s{};
    std::iota(s.begin(), s.end(), static_cast<u8>(0));
    return s;
}

SourceDigest ModulePasswordDigest(std::span<const u8> password) {
    const auto md5 = Md5(password);
    constexpr char kHex[] = "0123456789abcdef";
    SourceDigest digest{};
    for (std::size_t i = 0; i < md5.size(); ++i) {
        digest[2 * i] = static_cast<u8>(kHex[md5[i] >> 4u]);
        digest[2 * i + 1] = static_cast<u8>(kHex[md5[i] & 15u]);
    }
    for (std::size_t i = 0; i < 15u; ++i)
        std::swap(digest[i], digest[31u - i]);
    for (std::size_t i = 0; i < digest.size(); i += 2u)
        std::swap(digest[i], digest[i + 1u]);
    return digest;
}

void CryptSourceBytes(bytes& data, std::span<const u8> password, const SourceDigest& digest) {
    const auto initial = IdentityState();
    Rc4 seed(initial, password);
    for (std::size_t offset = 0; offset < data.size(); offset += kPageSize) {
        std::array<u8, 40> key{};
        const std::size_t pageNo = offset / kPageSize;
        for (std::size_t i = 0; i < 4u; ++i) {
            key[i] = seed.Next();
            key[36u + i] = static_cast<u8>(key[i] ^ (pageNo >> (8u * i)));
        }
        std::copy(digest.begin(), digest.end(), key.begin() + 4);
        Rc4 page(initial, key);
        const std::size_t start = std::max(offset, kHeaderSize);
        for (std::size_t i = 0; i < 36u + start - offset; ++i)
            page.Next();
        const std::size_t end = std::min(offset + kPageSize, data.size());
        for (std::size_t i = start; i < end; ++i)
            data[i] = static_cast<u8>(data[i] ^ page.Next());
    }
}

void TransformProtectedModule(bytes& data, std::size_t offset,
                              std::span<const u8> password, const SourceDigest& digest) {
    constexpr u8 kSeed[] = {
        0x10, 0x13, 0x49, 0x0b, 0x0f, 0xab, 0xcc, 0x1a, 0xc2, 0xbf, 0xe0, 0x3e,
        0x89, 0x9c, 0x4d, 0x32, 0xdd, 0x6c, 0x89, 0x5a, 0x2a, 0x9d, 0x19, 0x0e,
        0x21, 0x33, 0xf2, 0x9a, 0xe2, 0x9e, 0xee, 0x20, 0x3f, 0x02, 0x66, 0x71
    };
    std::array<u8, 256> initial{};
    std::iota(initial.rbegin(), initial.rend(), static_cast<u8>(0));
    u8 idx = 0;
    for (std::size_t i = 0; i < initial.size(); ++i) {
        idx = static_cast<u8>(idx + initial[i] + kSeed[i % sizeof(kSeed)]);
        std::swap(initial[i], initial[idx]);
    }
    Rc4 stream(initial, password);
    for (std::size_t i = 0; i < (offset / kPageSize) * 8u; ++i)
        stream.Next();
    while (offset < data.size()) {
        std::array<u8, 40> key{};
        for (std::size_t i = 0; i < 8u; ++i)
            key[i] = stream.Next();
        std::copy(digest.begin(), digest.end(), key.begin() + 8);
        Rc4 page(initial, key);
        const std::size_t align = offset % kPageSize;
        for (std::size_t i = 0; i < align; ++i)
            page.Next();
        const std::size_t end = std::min(offset + kPageSize - align, data.size());
        while (offset < end) {
            data[offset] = static_cast<u8>(data[offset] ^ page.Next());
            ++offset;
        }
    }
}
} // namespace

SourceDigest SourcePasswordDigest(std::span<const u8> password) {
    auto digest = ModulePasswordDigest(password);
    std::swap(digest[14], digest[17]);
    return digest;
}

bool IsProtectedSource(std::span<const u8> data) noexcept {
    return data.size() >= 4u && std::memcmp(data.data(), "WTLE", 4u) == 0;
}

bool IsProtectedModule(std::span<const u8> data) noexcept {
    return data.size() >= kHeaderSize && std::memcmp(data.data(), kModuleHeader, kHeaderSize) == 0;
}

std::expected<std::string, std::string> ReadProtectedModuleHintRaw(std::span<const u8> data) {
    if (data.size() < 52u || !IsProtectedModule(data))
        return std::unexpected("不是 WTLE 加密易模块");
    const u32 hintLen = ReadLe32(data.data() + 8u);
    if (hintLen > kMaxModuleHintBytes || hintLen > data.size() - 52u)
        return std::unexpected("加密易模块密码提示长度不合法");
    return std::string(reinterpret_cast<const char*>(data.data() + 12u), hintLen);
}

std::expected<bytes, std::string> UnlockProtectedSource(
    std::span<const u8> data, std::span<const u8> password) {
    if (password.empty())
        return std::unexpected("密码为空");
    if (data.size() < kShellSize + 8u || std::memcmp(data.data(), kSourceHeader, kHeaderSize) != 0)
        return std::unexpected("不是 WTLE 加密源码（头或尺寸不符）");

    const auto digest = SourcePasswordDigest(password);
    bytes prefix;
    prefix.append(data.data(), kShellSize + 8u);
    CryptSourceBytes(prefix, password, digest);
    if (std::memcmp(prefix.data() + kHeaderSize, digest.data(), digest.size()) != 0 ||
        std::memcmp(prefix.data() + kShellSize, "CNWTEPRG", 8u) != 0)
        return std::unexpected("密码错误");

    bytes archive;
    archive.append(data.data(), data.size());
    CryptSourceBytes(archive, password, digest);
    const std::size_t plainSize = archive.size() - kShellSize;
    std::memmove(archive.mutable_data(), archive.data() + kShellSize, plainSize);
    archive.resize(plainSize);
    return archive;
}

bytes ProtectSource(std::span<const u8> plain, std::span<const u8> password) {
    const auto digest = SourcePasswordDigest(password);
    bytes wrapped;
    wrapped.append(kSourceHeader, kHeaderSize);
    wrapped.append(digest.data(), digest.size());
    wrapped.append(plain.data(), plain.size());
    CryptSourceBytes(wrapped, password, digest);
    return wrapped;
}

std::expected<bytes, std::string> ProtectModule(
    std::span<const u8> plain, std::span<const u8> password, std::span<const u8> hint) {
    if (password.empty())
        return std::unexpected("模块密码为空");
    if (hint.size() > kMaxModuleHintBytes)
        return std::unexpected("模块密码提示超出 1024 字节上限");
    for (u8 ch : password)
        if (ch == 0u)
            return std::unexpected("模块密码不能包含空字节");

    const auto digest = ModulePasswordDigest(password);
    bytes out;
    out.append(kModuleHeader, kHeaderSize);
    u8 hintLen[4] = {};
    WriteLe32(hintLen, static_cast<u32>(hint.size()));
    out.append(hintLen, sizeof(hintLen));
    if (!hint.empty())
        out.append(hint.data(), hint.size());
    const std::size_t offset = out.size();
    out.append(digest.data(), digest.size());
    out.append(plain.data(), plain.size());
    TransformProtectedModule(out, offset, password, digest);
    return out;
}

std::expected<bytes, std::string> UnlockProtectedModule(
    std::span<const u8> data, std::span<const u8> password) {
    if (password.empty())
        return std::unexpected("密码为空");
    if (data.size() < 52u || !IsProtectedModule(data))
        return std::unexpected("不是 WTLE 加密易模块（头或尺寸不符）");
    const u32 hintLen = ReadLe32(data.data() + 8u);
    if (hintLen > kMaxModuleHintBytes || hintLen > data.size() - 52u)
        return std::unexpected("加密易模块密码提示长度不合法");

    const std::size_t offset = 12u + hintLen;
    const auto digest = ModulePasswordDigest(password);

    bytes prefix;
    prefix.append(data.data(), offset + 40u);
    TransformProtectedModule(prefix, offset, password, digest);
    if (std::memcmp(prefix.data() + offset, digest.data(), digest.size()) != 0 ||
        std::memcmp(prefix.data() + offset + digest.size(), "CNWTEPRG", 8u) != 0)
        return std::unexpected("易模块密码错误");

    bytes archive;
    archive.append(data.data(), data.size());
    TransformProtectedModule(archive, offset, password, digest);
    const std::size_t payloadOffset = offset + digest.size();
    const std::size_t plainSize = archive.size() - payloadOffset;
    std::memmove(archive.mutable_data(), archive.data() + payloadOffset, plainSize);
    archive.resize(plainSize);

    // 还原受保护模块中每个 100 字节段头 +56 处与 1 异或过的段体长度。
    std::size_t pos = 8u;
    while (pos < archive.size()) {
        if (archive.size() - pos < 100u)
            return std::unexpected("解密后的易模块段头被截断");
        const std::size_t lenAt = pos + 56u;
        const u32 length = ReadLe32(archive.data() + lenAt) ^ 1u;
        WriteLe32(archive.mutable_data() + lenAt, length);
        pos += 100u;
        if (length > archive.size() - pos)
            return std::unexpected("解密后的易模块段体越界");
        pos += length;
    }
    return archive;
}

} // namespace eobjparse::crypto
