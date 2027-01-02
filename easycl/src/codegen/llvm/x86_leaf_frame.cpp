#include "llvm/x86_leaf_validator.hpp"
#include "llvm/x86_leaf_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace easyc::codegen::llvm_ir::x86 {
namespace {

using detail::PrefixInfo;
using detail::consumeBytes;
using detail::readU16Le;
using detail::scanPrefixes;

// ---- Caller stack arg scanner & native frame classification helpers ----

bool checkCallerStackModRM(std::span<const std::uint8_t> c, std::size_t& pos,
                           bool addr16, bool allowEspArgRead,
                           std::uint8_t& modrmOut, bool& hit) {
    if (pos >= c.size()) return false;
    const std::uint8_t modrm = c[pos++];
    modrmOut = modrm;
    const std::uint8_t mod = static_cast<std::uint8_t>(modrm >> 6);
    const std::uint8_t rm = static_cast<std::uint8_t>(modrm & 7u);
    if (mod == 3u) return true;
    if (addr16) {
        if (mod == 0u && rm == 6u) return consumeBytes(c, pos, 2);
        if (mod == 1u) return consumeBytes(c, pos, 1);
        if (mod == 2u) return consumeBytes(c, pos, 2);
        return true;
    }
    bool disp32 = false;
    std::uint8_t sib = 0;
    const bool hasSib = (rm == 4u);
    if (hasSib) {
        if (pos >= c.size()) return false;
        sib = c[pos++];
        if (mod == 0u && (sib & 7u) == 5u) disp32 = true;
    } else if (mod == 0u && rm == 5u) {
        disp32 = true;
    }
    if (mod == 1u) {
        if (pos >= c.size()) return false;
        const std::uint8_t disp = c[pos++];
        if (!hasSib && rm == 5u && disp >= 8u && disp <= 0x7Fu) hit = true;
        if (allowEspArgRead && hasSib && sib == 0x24u && disp >= 4u && disp <= 0x7Fu) hit = true;
        return true;
    }
    if (mod == 2u) {
        if (pos + 4u > c.size()) return false;
        const std::uint32_t disp = static_cast<std::uint32_t>(c[pos]) |
                                   (static_cast<std::uint32_t>(c[pos + 1u]) << 8) |
                                   (static_cast<std::uint32_t>(c[pos + 2u]) << 16) |
                                   (static_cast<std::uint32_t>(c[pos + 3u]) << 24);
        pos += 4u;
        if (!hasSib && rm == 5u && disp >= 8u && disp <= 0x1000u) hit = true;
        if (allowEspArgRead && hasSib && sib == 0x24u && disp >= 4u && disp <= 0x1000u) hit = true;
        return true;
    }
    if (disp32) return consumeBytes(c, pos, 4);
    return true;
}

bool stepCallerStackTwoByteOp(std::span<const std::uint8_t> c, std::size_t& pos,
                              const PrefixInfo& p, bool allowEspArgRead, bool& hit) {
    if (pos >= c.size()) return false;
    const std::uint8_t op2 = c[pos++];
    std::uint8_t modrm = 0;
    if (op2 == 0x38u || op2 == 0x3Au) {
        if (pos >= c.size()) return false;
        ++pos; // op3
        if (!checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit)) return false;
        return op2 != 0x3Au || consumeBytes(c, pos, 1);
    }
    if (op2 >= 0x80u && op2 <= 0x8Fu) return consumeBytes(c, pos, p.opSize());
    if (op2 == 0x31u || op2 == 0x77u || op2 == 0xA2u ||
        op2 == 0xA0u || op2 == 0xA1u || op2 == 0xA8u || op2 == 0xA9u ||
        (op2 >= 0xC8u && op2 <= 0xCFu)) {
        return true;
    }
    if (op2 == 0x70u || op2 == 0x71u || op2 == 0x72u || op2 == 0x73u ||
        op2 == 0xA4u || op2 == 0xACu || op2 == 0xBAu || op2 == 0xC2u ||
        op2 == 0xC4u || op2 == 0xC5u || op2 == 0xC6u) {
        return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit) &&
               consumeBytes(c, pos, 1);
    }
    // Covers 0F 10..1F, 0F 28..2F, 0F 40..6F, 0F 7E/7F, 0F 90..9F,
    // 0F A3/A5/AB/AD/AF, 0F B0..BF (incl. movzx/movsx), 0F C0/C1/C7, 0F D0..FF
    return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit);
}

bool stepCallerStackOneByteOp(std::span<const std::uint8_t> c, std::size_t& pos,
                              std::uint8_t op, const PrefixInfo& p,
                              bool allowEspArgRead, bool& hit) {
    const std::size_t opSize = p.opSize();
    const std::size_t addrSize = p.addrSize();
    std::uint8_t modrm = 0;
    if (op < 0x40u) {
        const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
        if (low <= 3u) return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit);
        if (low == 4u) return consumeBytes(c, pos, 1);
        if (low == 5u) return consumeBytes(c, pos, opSize);
        return true;
    }
    if ((op >= 0x40u && op <= 0x61u) || (op >= 0x90u && op <= 0x9Fu) ||
        (op >= 0xA4u && op <= 0xA7u) || (op >= 0xAAu && op <= 0xAFu) ||
        op == 0xC3u || op == 0xC9u || op == 0xCBu || op == 0xCCu || op == 0xCFu ||
        op == 0xD7u || (op >= 0xF4u && op <= 0xF5u) || (op >= 0xF8u && op <= 0xFDu)) {
        return true;
    }
    if (op == 0x62u || op == 0x63u || (op >= 0x84u && op <= 0x8Fu) ||
        (op >= 0xD0u && op <= 0xD3u) || (op >= 0xD8u && op <= 0xDFu) ||
        op == 0xFEu || op == 0xFFu) {
        return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit);
    }
    if (op == 0x68u || op == 0xE8u || op == 0xE9u || op == 0xA9u || (op >= 0xB8u && op <= 0xBFu)) {
        return consumeBytes(c, pos, opSize);
    }
    if (op == 0x69u || op == 0x6Bu) {
        return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit) &&
               consumeBytes(c, pos, op == 0x69u ? opSize : 1u);
    }
    if (op == 0x6Au || (op >= 0x70u && op <= 0x7Fu) || op == 0xA8u ||
        (op >= 0xB0u && op <= 0xB7u) || op == 0xCDu ||
        (op >= 0xE0u && op <= 0xE7u) || op == 0xEBu) {
        return consumeBytes(c, pos, 1);
    }
    if (op == 0x80u || op == 0x82u || op == 0x83u || op == 0xC0u || op == 0xC1u || op == 0xC6u) {
        return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit) &&
               consumeBytes(c, pos, 1);
    }
    if (op == 0x81u || op == 0xC7u) {
        return checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit) &&
               consumeBytes(c, pos, opSize);
    }
    if (op >= 0xA0u && op <= 0xA3u) return consumeBytes(c, pos, addrSize);
    if (op == 0xC2u || op == 0xCAu) return consumeBytes(c, pos, 2);
    if (op == 0xC8u) return consumeBytes(c, pos, 3);
    if (op == 0xF6u || op == 0xF7u) {
        if (!checkCallerStackModRM(c, pos, p.addr16, allowEspArgRead, modrm, hit)) return false;
        const std::uint8_t reg = static_cast<std::uint8_t>((modrm >> 3) & 7u);
        return reg > 1u || consumeBytes(c, pos, op == 0xF6u ? 1u : opSize);
    }
    return false;
}

bool containsBytePattern(std::span<const std::uint8_t> c,
                         std::initializer_list<std::uint8_t> pat) {
    if (c.size() < pat.size()) return false;
    for (std::size_t i = 0; i + pat.size() <= c.size(); ++i) {
        bool match = true;
        std::size_t k = 0;
        for (std::uint8_t b : pat) {
            if (c[i + k++] != b) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

bool endsWithTailIndirectJmp(std::span<const std::uint8_t> c, bool& isSeh) {
    isSeh = false;
    if (c.size() < 2u || c.size() > 128u) return false;
    const std::size_t n = c.size();
    const bool jmp2 = c[n - 2u] == 0xFFu && (c[n - 1u] == 0x20u || c[n - 1u] == 0xE0u || c[n - 1u] == 0xE1u);
    const bool jmp3 = n >= 3u && c[n - 3u] == 0xFFu && (c[n - 2u] == 0x60u || c[n - 2u] == 0x61u);
    const bool jmp6 = n >= 6u && c[n - 6u] == 0xFFu && (c[n - 5u] == 0xA0u || c[n - 5u] == 0xA1u);
    if (!jmp2 && !jmp3 && !jmp6) return false;
    const std::size_t jmpLen = jmp2 ? 2u : (jmp3 ? 3u : 6u);
    const std::size_t scanFrom = n > jmpLen + 16u ? n - jmpLen - 16u : 0u;
    bool matched = false;
    for (std::size_t i = scanFrom; i + jmpLen <= n; ++i) {
        if (c[i] == 0xC9u) matched = true; // leave before tail jmp
        if (i + 1u < n && c[i] == 0x89u && c[i + 1u] == 0xCDu) matched = true; // mov ebp, ecx (k32_* thunk)
        if (i + 2u < n && c[i] == 0x83u && c[i + 1u] == 0xC4u) { matched = true; isSeh = true; }
        if (i + 5u < n && c[i] == 0x64u && (c[i + 1u] == 0xA3u || c[i + 1u] == 0x89u)) { matched = true; isSeh = true; }
    }
    return matched;
}

bool hasLeadingCallerStackPrologue(std::span<const std::uint8_t> first) {
    const bool hasLeadingLeave = !first.empty() && first[0] == 0xC9u;
    const bool hasProloguePushBsi = first.size() >= 3u &&
        ((first[0] == 0x57u && first[1] == 0x56u && first[2] == 0x53u) ||
         (first[0] == 0x53u && first[1] == 0x56u && first[2] == 0x57u) ||
         (first[0] == 0x56u && first[1] == 0x53u && first[2] == 0x57u));
    return hasLeadingLeave || hasProloguePushBsi;
}

} // namespace

bool isDeadFrameLoadOnly(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return false;
    bool sawFrameLoad = false;
    for (std::size_t i = 0; i < bytes.size();) {
        if (bytes[i] == 0x8Bu && i + 2u < bytes.size() && (bytes[i + 1u] & 0xC7u) == 0x45u) {
            sawFrameLoad = true;
            i += 3u;
        } else if (bytes[i] == 0x8Bu && i + 1u < bytes.size() && (bytes[i + 1u] & 0xC0u) == 0x00u &&
                   (bytes[i + 1u] & 7u) != 4u && (bytes[i + 1u] & 7u) != 5u) {
            i += 2u;
        } else if (bytes[i] == 0x90u) {
            ++i;
        } else {
            return false;
        }
    }
    return sawFrameLoad;
}

bool chunkReadsCallerStackArgs(std::span<const std::uint8_t> c, bool allowEspArgRead) {
    bool hit = false;
    for (std::size_t pos = 0; pos < c.size() && !hit;) {
        const PrefixInfo p = scanPrefixes(c, pos);
        if (pos >= c.size()) break;
        const std::uint8_t op = c[pos++];
        const bool ok = (op == 0x0Fu)
            ? stepCallerStackTwoByteOp(c, pos, p, allowEspArgRead, hit)
            : stepCallerStackOneByteOp(c, pos, op, p, allowEspArgRead, hit);
        if (!ok) break;
    }
    return hit;
}

NativeFrameMode classifyNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                                    unsigned declaredPop, bool isClassMethod,
                                    bool isPublic, bool isFpReturn) {
    (void)isFpReturn;
    if (chunks.empty()) return NativeFrameMode::Trampoline;

    // 1. Tail indirect jump (Easy-ABI target) or fs:[0] SEH.
    bool lastIsSeh = false;
    if (endsWithTailIndirectJmp(chunks.back(), lastIsSeh)) {
        return NativeFrameMode::Direct;
    }
    for (const auto& c : chunks) {
        bool chunkIsSeh = false;
        if (c.size() <= 128u &&
            (containsBytePattern(c, {0x64, 0x89, 0x0D, 0x00, 0x00, 0x00, 0x00}) ||
             containsBytePattern(c, {0x64, 0xA3, 0x00, 0x00, 0x00, 0x00})) &&
            endsWithTailIndirectJmp(c, chunkIsSeh))
            return NativeFrameMode::Direct;
    }

    // 2 & 3. Trailing `ret imm16` mismatching declared pop.
    for (const auto& c : chunks) {
        if (c.size() >= 3u && c[c.size() - 3u] == 0xC2u) {
            const unsigned imm = readU16Le(c, c.size() - 2u);
            if ((imm & 3u) == 0u && imm > 0u && imm <= 256u) {
                if (imm > declaredPop) return NativeFrameMode::Direct;
                if (isClassMethod && !isPublic && imm < declaredPop) return NativeFrameMode::Direct;
            }
        }
    }

    // 4. Declared 0-param non-class functions reading caller stack args (decoded boundaries).
    //    Leading `leave` (0xC9) alone stays in Trampoline mode so 0-param leaf helpers like
    //    CPU::has* (`leave; mov eax, 1; cpuid; ...; ret`) keep EBX/ESI/EDI saved across `cpuid`.
    if (declaredPop == 0u && !isClassMethod) {
        const bool allowEspArgRead = hasLeadingCallerStackPrologue(chunks.front());
        for (const auto& c : chunks) {
            if (chunkReadsCallerStackArgs(c, allowEspArgRead))
                return NativeFrameMode::Direct;
        }
    }
    return NativeFrameMode::Trampoline;
}

bool needsDirectNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                            unsigned declaredPop, bool isClassMethod,
                            bool isPublic, bool isFpReturn) {
    return classifyNativeFrame(chunks, declaredPop, isClassMethod, isPublic, isFpReturn) ==
           NativeFrameMode::Direct;
}

} // namespace easyc::codegen::llvm_ir::x86
