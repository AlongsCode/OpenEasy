#include "llvm/x86_leaf_validator.hpp"
#include "llvm/x86_leaf_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace easyc::codegen::llvm_ir::x86 {
namespace {

using detail::PrefixInfo;
using detail::consumeBytes;
using detail::gprBit;
using detail::gprBit8;
using detail::kEntryDefinedMask;
using detail::readRel8;
using detail::readRel32;
using detail::scanPrefixes;

// ---- Entry-register liveness decoder & forward dataflow ----

struct LivenessModRM {
    std::uint8_t mod = 0;
    std::uint8_t reg = 0;
    std::uint8_t rm = 0;
    std::uint8_t addrReadMask = 0;
};

struct InstRW {
    std::size_t offset = 0;
    std::uint8_t readMask = 0;
    std::uint8_t writeMask = 0; // full 32-bit GPR definitions
    std::int8_t pushReg = -1;   // 0..7 = push reg, 8 = pushad, 9 = push imm/other
    std::int8_t popReg = -1;    // 0..7 = pop reg, 8 = popad, 9 = popf, 10 = pop m32
    bool readsEspMem = false;   // memory operand uses ESP
    bool fallsThrough = true;
    std::optional<std::int64_t> branchTarget;
};

struct LivenessState {
    std::uint8_t regs = 0;
    std::vector<bool> stackDef;
};

bool decodeLivenessModRM(std::span<const std::uint8_t> bytes, std::size_t& pos,
                         bool addr16, LivenessModRM& m) {
    if (pos >= bytes.size()) return false;
    const std::uint8_t b = bytes[pos++];
    m.mod = static_cast<std::uint8_t>(b >> 6);
    m.reg = static_cast<std::uint8_t>((b >> 3) & 7u);
    m.rm = static_cast<std::uint8_t>(b & 7u);
    m.addrReadMask = 0;
    if (m.mod == 3u) return true;
    if (addr16) {
        static constexpr std::uint8_t kRm16[8] = {
            (1u << 3) | (1u << 6), (1u << 3) | (1u << 7),
            (1u << 5) | (1u << 6), (1u << 5) | (1u << 7),
            (1u << 6), (1u << 7), (1u << 5), (1u << 3)
        };
        if (m.mod == 0u && m.rm == 6u) return consumeBytes(bytes, pos, 2);
        m.addrReadMask = kRm16[m.rm];
        if (m.mod == 1u) return consumeBytes(bytes, pos, 1);
        if (m.mod == 2u) return consumeBytes(bytes, pos, 2);
        return true;
    }
    bool disp32 = false;
    if (m.rm == 4u) {
        if (pos >= bytes.size()) return false;
        const std::uint8_t sib = bytes[pos++];
        const std::uint8_t index = static_cast<std::uint8_t>((sib >> 3) & 7u);
        const std::uint8_t base = static_cast<std::uint8_t>(sib & 7u);
        if (index != 4u) m.addrReadMask |= gprBit(index);
        if (m.mod == 0u && base == 5u) disp32 = true;
        else m.addrReadMask |= gprBit(base);
    } else if (m.mod == 0u && m.rm == 5u) {
        disp32 = true;
    } else {
        m.addrReadMask |= gprBit(m.rm);
    }
    if (disp32 || m.mod == 2u) return consumeBytes(bytes, pos, 4);
    if (m.mod == 1u) return consumeBytes(bytes, pos, 1);
    return true;
}

bool decodeLivenessTwoByteOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                             const PrefixInfo& p, InstRW& inst) {
    if (pos >= bytes.size()) return false;
    const std::uint8_t op2 = bytes[pos++];
    LivenessModRM m{};
    if (op2 == 0x1Fu) {
        return decodeLivenessModRM(bytes, pos, p.addr16, m);
    }
    if (op2 == 0x31u) {
        inst.writeMask = gprBit(0) | gprBit(2); // RDTSC -> EAX, EDX
        return true;
    }
    if (op2 >= 0x40u && op2 <= 0x4Fu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | gprBit(m.reg) | (m.mod == 3u ? gprBit(m.rm) : 0);
        return true;
    }
    if (op2 >= 0x80u && op2 <= 0x8Fu) {
        std::int64_t disp = 0;
        if (!readRel32(bytes, pos, disp)) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op2 >= 0x90u && op2 <= 0x9Fu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask;
        return true;
    }
    if (op2 == 0xA2u) {
        inst.readMask = gprBit(0) | gprBit(1); // CPUID reads EAX leaf and ECX sub-leaf
        inst.writeMask = gprBit(0) | gprBit(1) | gprBit(2) | gprBit(3);
        return true;
    }
    if (op2 == 0xA3u || op2 == 0xABu || op2 == 0xB3u || op2 == 0xBBu || op2 == 0xAFu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | gprBit(m.reg) | (m.mod == 3u ? gprBit(m.rm) : 0);
        return true;
    }
    if (op2 == 0xA4u || op2 == 0xACu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1)) return false;
        inst.readMask = m.addrReadMask | gprBit(m.reg) | (m.mod == 3u ? gprBit(m.rm) : 0);
        return true;
    }
    if (op2 == 0xA5u || op2 == 0xADu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | gprBit(m.reg) | gprBit(1) | (m.mod == 3u ? gprBit(m.rm) : 0);
        return true;
    }
    if (op2 == 0xB6u || op2 == 0xB7u || op2 == 0xBEu || op2 == 0xBFu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool src8 = (op2 == 0xB6u || op2 == 0xBEu);
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (src8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        if (!p.op16) inst.writeMask = gprBit(m.reg);
        return true;
    }
    if (op2 == 0xBCu || op2 == 0xBDu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | (m.mod == 3u ? gprBit(m.rm) : 0);
        if (!p.op16) inst.writeMask = gprBit(m.reg);
        return true;
    }
    if (op2 == 0xB0u || op2 == 0xB1u) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op2 == 0xB0u);
        inst.readMask = m.addrReadMask | gprBit(0) | (b8 ? gprBit8(m.reg) : gprBit(m.reg)) |
                        (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op2 == 0xBAu) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1)) return false;
        inst.readMask = m.addrReadMask | (m.mod == 3u ? gprBit(m.rm) : 0);
        return true;
    }
    if (op2 == 0xC0u || op2 == 0xC1u) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op2 == 0xC0u);
        inst.readMask = m.addrReadMask | (b8 ? gprBit8(m.reg) : gprBit(m.reg)) |
                        (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op2 == 0xC7u) {
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | gprBit(0) | gprBit(1) | gprBit(2) | gprBit(3);
        return true;
    }
    if (op2 >= 0xC8u && op2 <= 0xCFu) {
        inst.readMask = gprBit(op2 & 7u);
        return true;
    }
    return false;
}

bool decodeLivenessLowOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                         std::uint8_t op, const PrefixInfo& p, InstRW& inst) {
    const std::size_t opSize = p.opSize();
    if (op < 0x40u) {
        const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
        LivenessModRM m{};
        if (low <= 3u) {
            if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
            const bool b8 = (low == 0u || low == 2u);
            const bool selfZero = !b8 && !p.op16 && m.mod == 3u && m.reg == m.rm &&
                                  (op == 0x29u || op == 0x2Bu || op == 0x31u || op == 0x33u);
            if (selfZero) {
                inst.writeMask = gprBit(m.reg);
            } else {
                inst.readMask = m.addrReadMask | (b8 ? gprBit8(m.reg) : gprBit(m.reg)) |
                                (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
            }
            return true;
        }
        if (low == 4u) {
            if (!consumeBytes(bytes, pos, 1)) return false;
            inst.readMask = gprBit(0);
            return true;
        }
        if (low == 5u) {
            if (!consumeBytes(bytes, pos, opSize)) return false;
            inst.readMask = gprBit(0);
            return true;
        }
        inst.readMask = gprBit(0);
        return true;
    }
    if (op <= 0x4Fu) {
        inst.readMask = gprBit(op & 7u);
        return true;
    }
    if (op <= 0x57u) {
        // Defer reading pushed register until/unless observed via pop or [esp+...];
        // this permits standard balanced callee-save prologues (push esi/edi/ebx ... pop).
        if (p.op16) return false;
        inst.pushReg = static_cast<std::int8_t>(op & 7u);
        return true;
    }
    if (op <= 0x5Fu) {
        if (p.op16) return false;
        inst.popReg = static_cast<std::int8_t>(op & 7u);
        return true;
    }
    if (op == 0x60u) {
        if (p.op16) return false;
        inst.pushReg = 8; // PUSHAD
        return true;
    }
    if (op == 0x61u) {
        if (p.op16) return false;
        inst.popReg = 8; // POPAD
        return true;
    }
    if (op == 0x68u) {
        if (p.op16 || !consumeBytes(bytes, pos, opSize)) return false;
        inst.pushReg = 9; // push imm32
        return true;
    }
    if (op == 0x69u || op == 0x6Bu) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) ||
            !consumeBytes(bytes, pos, op == 0x69u ? opSize : 1u))
            return false;
        inst.readMask = m.addrReadMask | (m.mod == 3u ? gprBit(m.rm) : 0);
        if (!p.op16) inst.writeMask = gprBit(m.reg);
        return true;
    }
    if (op == 0x6Au) {
        if (!consumeBytes(bytes, pos, 1)) return false;
        inst.pushReg = 9; // push imm8
        return true;
    }
    return false;
}

bool decodeLivenessMidOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                         std::uint8_t op, const PrefixInfo& p, InstRW& inst) {
    const std::size_t opSize = p.opSize();
    const std::size_t addrSize = p.addrSize();
    const bool hasRep = p.hasRep();
    if (op <= 0x7Fu) {
        std::int64_t disp = 0;
        if (!readRel8(bytes, pos, disp)) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op == 0x80u || op == 0x82u || op == 0x81u || op == 0x83u) {
        LivenessModRM m{};
        const std::size_t imm = (op == 0x81u) ? opSize : 1u;
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, imm)) return false;
        const bool b8 = (op == 0x80u || op == 0x82u);
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op == 0x84u || op == 0x85u || op == 0x86u || op == 0x87u) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op == 0x84u || op == 0x86u);
        inst.readMask = m.addrReadMask | (b8 ? gprBit8(m.reg) : gprBit(m.reg)) |
                        (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op == 0x88u || op == 0x89u) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op == 0x88u);
        inst.readMask = m.addrReadMask | (b8 ? gprBit8(m.reg) : gprBit(m.reg));
        if (!b8 && !p.op16 && m.mod == 3u) inst.writeMask = gprBit(m.rm);
        return true;
    }
    if (op == 0x8Au || op == 0x8Bu) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op == 0x8Au);
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        if (!b8 && !p.op16) inst.writeMask = gprBit(m.reg);
        return true;
    }
    if (op == 0x8Cu) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask;
        if (!p.op16 && m.mod == 3u) inst.writeMask = gprBit(m.rm);
        return true;
    }
    if (op == 0x8Du) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask;
        if (!p.op16) inst.writeMask = gprBit(m.reg);
        return true;
    }
    if (op == 0x8Fu) {
        if (p.op16) return false;
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) || m.reg != 0u) return false;
        inst.readMask = m.addrReadMask;
        inst.popReg = (m.mod == 3u) ? static_cast<std::int8_t>(m.rm) : static_cast<std::int8_t>(10);
        return true;
    }
    if (op == 0x90u) return true; // NOP
    if (op >= 0x91u && op <= 0x97u) {
        inst.readMask = gprBit(0) | gprBit(op & 7u);
        return true;
    }
    if (op == 0x98u || op == 0x99u) {
        inst.readMask = gprBit(0);
        if (op == 0x99u && !p.op16) inst.writeMask = gprBit(2);
        return true;
    }
    if (op == 0x9Cu) { if (p.op16) return false; inst.pushReg = 9; return true; } // PUSHFD
    if (op == 0x9Du) { if (p.op16) return false; inst.popReg = 9; return true; }  // POPFD
    if (op == 0x9Fu) return true; // LAHF
    if (op == 0x9Eu) { inst.readMask = gprBit(0); return true; }
    if (op == 0xA0u || op == 0xA1u) {
        if (!consumeBytes(bytes, pos, addrSize)) return false;
        if (op == 0xA1u && !p.op16) inst.writeMask = gprBit(0);
        return true;
    }
    if (op == 0xA2u || op == 0xA3u) {
        if (!consumeBytes(bytes, pos, addrSize)) return false;
        inst.readMask = gprBit(0);
        return true;
    }
    if (op >= 0xA4u && op <= 0xA7u) {
        inst.readMask = gprBit(6) | gprBit(7) | (hasRep ? gprBit(1) : 0);
        return true;
    }
    if (op == 0xAAu || op == 0xABu || op == 0xAEu || op == 0xAFu) {
        inst.readMask = gprBit(0) | gprBit(7) | (hasRep ? gprBit(1) : 0);
        return true;
    }
    if (op == 0xACu || op == 0xADu) {
        inst.readMask = gprBit(6) | (hasRep ? gprBit(1) : 0);
        // With REP, ECX==0 skips execution so EAX is not guaranteed written.
        if (op == 0xADu && !p.op16 && !hasRep) inst.writeMask = gprBit(0);
        return true;
    }
    if (op == 0xA8u || op == 0xA9u) {
        if (!consumeBytes(bytes, pos, op == 0xA8u ? 1u : opSize)) return false;
        inst.readMask = gprBit(0);
        return true;
    }
    if (op >= 0xB0u && op <= 0xB7u) return consumeBytes(bytes, pos, 1);
    if (op >= 0xB8u && op <= 0xBFu) {
        if (!consumeBytes(bytes, pos, opSize)) return false;
        if (!p.op16) inst.writeMask = gprBit(op & 7u);
        return true;
    }
    return false;
}

bool decodeLivenessHighOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                          std::uint8_t op, const PrefixInfo& p, InstRW& inst) {
    const std::size_t opSize = p.opSize();
    if (op == 0xC0u || op == 0xC1u) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1)) return false;
        const bool b8 = (op == 0xC0u);
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op == 0xC6u || op == 0xC7u) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m) ||
            !consumeBytes(bytes, pos, op == 0xC6u ? 1u : opSize))
            return false;
        inst.readMask = m.addrReadMask;
        if (op == 0xC7u && !p.op16 && m.mod == 3u) inst.writeMask = gprBit(m.rm);
        return true;
    }
    if (op == 0xD0u || op == 0xD1u || op == 0xD2u || op == 0xD3u) {
        LivenessModRM m{};
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        const bool b8 = (op == 0xD0u || op == 0xD2u);
        const bool byCl = (op == 0xD2u || op == 0xD3u);
        inst.readMask = m.addrReadMask | (byCl ? gprBit(1) : 0) |
                        (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        return true;
    }
    if (op == 0xD7u) {
        inst.readMask = gprBit(0) | gprBit(3);
        return true;
    }
    if (op >= 0xE0u && op <= 0xE3u) {
        std::int64_t disp = 0;
        if (!readRel8(bytes, pos, disp)) return false;
        inst.readMask = gprBit(1);
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op == 0xE9u || op == 0xEBu) {
        std::int64_t disp = 0;
        if (!(op == 0xE9u ? readRel32(bytes, pos, disp) : readRel8(bytes, pos, disp))) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        inst.fallsThrough = false;
        return true;
    }
    if (op == 0xF5u || op == 0xF8u || op == 0xF9u || op == 0xFCu || op == 0xFDu) return true; // Flag ops
    if (op == 0xF6u || op == 0xF7u) {
        LivenessModRM m{};
        const bool b8 = (op == 0xF6u);
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        if (m.reg <= 1u && !consumeBytes(bytes, pos, b8 ? 1u : opSize)) return false;
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        if (m.reg >= 4u) {
            inst.readMask |= gprBit(0);
            if (!b8 && m.reg >= 6u) inst.readMask |= gprBit(2); // DIV/IDIV reads EDX:EAX
            if (!b8 && !p.op16) inst.writeMask = gprBit(0) | gprBit(2);
        }
        return true;
    }
    if (op == 0xFEu || op == 0xFFu) {
        LivenessModRM m{};
        const bool b8 = (op == 0xFEu);
        if (!decodeLivenessModRM(bytes, pos, p.addr16, m)) return false;
        inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? gprBit8(m.rm) : gprBit(m.rm)) : 0);
        if (!b8 && m.reg == 6u) {
            if (p.op16) return false;
            inst.pushReg = 9; // PUSH r/m32
        }
        return true;
    }
    return false;
}

// Returns true if executing `ins` in `st` reads an undefined register or stack slot.
bool applyInstLivenessTransfer(const InstRW& ins, LivenessState& st) {
    if ((ins.readMask & ~st.regs) != 0u) return true;
    if (ins.readsEspMem) {
        for (bool slotDef : st.stackDef)
            if (!slotDef) return true;
    }
    if (ins.pushReg >= 0) {
        if (ins.pushReg <= 7) {
            st.stackDef.push_back((st.regs & gprBit(static_cast<std::uint8_t>(ins.pushReg))) != 0u);
        } else if (ins.pushReg == 8) {
            // PUSHAD pushes EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI in order.
            for (std::uint8_t r = 0; r < 8u; ++r)
                st.stackDef.push_back((st.regs & gprBit(r)) != 0u);
        } else {
            st.stackDef.push_back(true);
        }
    }
    if (ins.popReg >= 0) {
        if (ins.popReg <= 7) {
            if (st.stackDef.empty()) return true;
            const bool slotDef = st.stackDef.back();
            st.stackDef.pop_back();
            const std::uint8_t b = gprBit(static_cast<std::uint8_t>(ins.popReg));
            if (slotDef) st.regs |= b;
            else st.regs &= static_cast<std::uint8_t>(~b);
        } else if (ins.popReg == 8) {
            if (st.stackDef.size() < 8u) return true;
            for (int r = 7; r >= 0; --r) {
                const bool slotDef = st.stackDef.back();
                st.stackDef.pop_back();
                if (r == 4) continue; // POPAD discards popped ESP
                const std::uint8_t b = gprBit(static_cast<std::uint8_t>(r));
                if (slotDef) st.regs |= b;
                else st.regs &= static_cast<std::uint8_t>(~b);
            }
        } else {
            // POPFD (9) or POP m32 (10): popped slot is observed immediately (flags/memory).
            if (st.stackDef.empty() || !st.stackDef.back()) return true;
            st.stackDef.pop_back();
        }
    }
    st.regs = static_cast<std::uint8_t>(st.regs | ins.writeMask | kEntryDefinedMask);
    return false;
}

bool runEntryLivenessDataflow(const std::vector<InstRW>& insts,
                              std::unordered_map<std::size_t, std::size_t>& offsetToIndex,
                              std::size_t byteCount) {
    const std::size_t exitIndex = insts.size();
    offsetToIndex.emplace(byteCount, exitIndex);
    std::vector<std::optional<std::size_t>> targetIndices(insts.size());
    for (std::size_t i = 0; i < insts.size(); ++i) {
        if (!insts[i].branchTarget) continue;
        const std::int64_t target = *insts[i].branchTarget;
        if (target < 0 || target > static_cast<std::int64_t>(byteCount)) return true;
        const auto it = offsetToIndex.find(static_cast<std::size_t>(target));
        if (it == offsetToIndex.end()) return true;
        targetIndices[i] = it->second;
    }

    // Must-be-defined forward dataflow (intersection at CFG joins), tracking
    // definedness of pushed stack slots so balanced callee-save push/pop
    // prologues are allowed while leaking an undefined reg via push+pop or
    // [esp+...] is rejected.
    std::vector<bool> visited(insts.size(), false);
    std::vector<LivenessState> stateIn(insts.size());
    std::vector<std::size_t> worklist;
    visited[0] = true;
    stateIn[0].regs = kEntryDefinedMask;
    worklist.push_back(0);

    bool failedClosed = false;
    auto propagate = [&](std::size_t next, const LivenessState& st) {
        if (next >= exitIndex || failedClosed) return;
        if (!visited[next]) {
            visited[next] = true;
            stateIn[next] = st;
            worklist.push_back(next);
            return;
        }
        auto& dst = stateIn[next];
        if (dst.stackDef.size() != st.stackDef.size()) {
            // Unbalanced stack depth at join — fail closed immediately.
            failedClosed = true;
            return;
        }
        const std::uint8_t joinedRegs = static_cast<std::uint8_t>(dst.regs & st.regs);
        bool changed = (joinedRegs != dst.regs);
        dst.regs = joinedRegs;
        for (std::size_t s = 0; s < dst.stackDef.size(); ++s) {
            const bool joinedSlot = dst.stackDef[s] && st.stackDef[s];
            if (joinedSlot != dst.stackDef[s]) {
                dst.stackDef[s] = joinedSlot;
                changed = true;
            }
        }
        if (changed) worklist.push_back(next);
    };

    while (!worklist.empty()) {
        const std::size_t cur = worklist.back();
        worklist.pop_back();
        const auto& ins = insts[cur];
        LivenessState st = stateIn[cur];
        if (applyInstLivenessTransfer(ins, st)) return true;
        if (ins.fallsThrough) propagate(cur + 1u, st);
        if (targetIndices[cur]) propagate(*targetIndices[cur], st);
        if (failedClosed) return true;
    }
    return false;
}

} // namespace

bool readsUndefinedEntryRegister(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return false;

    std::vector<InstRW> insts;
    std::unordered_map<std::size_t, std::size_t> offsetToIndex;
    for (std::size_t pos = 0; pos < bytes.size();) {
        const std::size_t instStart = pos;
        const PrefixInfo p = scanPrefixes(bytes, pos);
        if (pos >= bytes.size()) return true;

        const std::uint8_t op = bytes[pos++];
        InstRW inst{};
        inst.offset = instStart;

        bool decoded = false;
        if (op == 0x0Fu)
            decoded = decodeLivenessTwoByteOp(bytes, pos, p, inst);
        else if (op < 0x70u)
            decoded = decodeLivenessLowOp(bytes, pos, op, p, inst);
        else if (op < 0xC0u)
            decoded = decodeLivenessMidOp(bytes, pos, op, p, inst);
        else
            decoded = decodeLivenessHighOp(bytes, pos, op, p, inst);

        if (!decoded) return true;
        if ((inst.readMask & gprBit(4)) != 0u) inst.readsEspMem = true;
        offsetToIndex.emplace(inst.offset, insts.size());
        insts.push_back(inst);
    }

    return runEntryLivenessDataflow(insts, offsetToIndex, bytes.size());
}

} // namespace easyc::codegen::llvm_ir::x86
