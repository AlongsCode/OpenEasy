#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace easyc::codegen::llvm_ir::x86::detail {

inline constexpr std::uint8_t kEntryDefinedMask = (1u << 4) | (1u << 5); // ESP, EBP

inline std::uint8_t gprBit(std::uint8_t r) {
    return static_cast<std::uint8_t>(1u << (r & 7u));
}

inline std::uint8_t gprBit8(std::uint8_t r) {
    return static_cast<std::uint8_t>(1u << (r & 3u));
}

inline bool consumeBytes(std::span<const std::uint8_t> bytes, std::size_t& pos, std::size_t n) {
    if (n > bytes.size() - pos) return false;
    pos += n;
    return true;
}

inline bool readRel8(std::span<const std::uint8_t> bytes, std::size_t& pos, std::int64_t& disp) {
    if (pos >= bytes.size()) return false;
    disp = static_cast<std::int64_t>(static_cast<std::int8_t>(bytes[pos++]));
    return true;
}

inline bool readRel32(std::span<const std::uint8_t> bytes, std::size_t& pos, std::int64_t& disp) {
    if (bytes.size() - pos < 4u) return false;
    const std::uint32_t raw =
        static_cast<std::uint32_t>(bytes[pos]) |
        (static_cast<std::uint32_t>(bytes[pos + 1u]) << 8) |
        (static_cast<std::uint32_t>(bytes[pos + 2u]) << 16) |
        (static_cast<std::uint32_t>(bytes[pos + 3u]) << 24);
    pos += 4u;
    disp = static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
    return true;
}

inline unsigned readU16Le(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<unsigned>(bytes[at]) | (static_cast<unsigned>(bytes[at + 1u]) << 8);
}

struct PrefixInfo {
    bool hasLock = false;
    bool hasF2 = false;
    bool hasF3 = false;
    bool op16 = false;
    bool addr16 = false;

    [[nodiscard]] bool hasRep() const { return hasF2 || hasF3; }
    [[nodiscard]] std::size_t opSize() const { return op16 ? 2u : 4u; }
    [[nodiscard]] std::size_t addrSize() const { return addr16 ? 2u : 4u; }
};

inline PrefixInfo scanPrefixes(std::span<const std::uint8_t> bytes, std::size_t& pos) {
    PrefixInfo p{};
    while (pos < bytes.size()) {
        const std::uint8_t b = bytes[pos];
        if (b == 0xF0u) { p.hasLock = true; ++pos; }
        else if (b == 0xF2u) { p.hasF2 = true; ++pos; }
        else if (b == 0xF3u) { p.hasF3 = true; ++pos; }
        else if (b == 0x66u) { p.op16 = true; ++pos; }
        else if (b == 0x67u) { p.addr16 = true; ++pos; }
        else if (b == 0x26u || b == 0x2Eu || b == 0x36u || b == 0x3Eu || b == 0x64u || b == 0x65u) { ++pos; }
        else break;
    }
    return p;
}

} // namespace easyc::codegen::llvm_ir::x86::detail
