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
using detail::readRel8;
using detail::readRel32;
using detail::scanPrefixes;

// ---- Leaf safety decoder & CFG stack-balance verification ----

struct LeafModRM {
    std::uint8_t mod = 0;
    std::uint8_t reg = 0;
    std::uint8_t rm = 0;
    bool usesEbp = false;
    bool simpleEbpDisp = false;
    int ebpDisp = 0;
};

struct DecodedLeafInst {
    std::size_t offset = 0;
    int stackDelta = 0;
    bool fallsThrough = true;
    std::optional<std::int64_t> branchTarget;
};

int floorSlot4(int x) {
    return x >= 0 ? (x & ~3) : -(((-x + 3) / 4) * 4);
}

void markUnknownEbp(EbpWriteSummary* ebpWrites) {
    if (ebpWrites) ebpWrites->unknown = true;
}

void recordLeafMemWrite(EbpWriteSummary* ebpWrites, const LeafModRM& m, std::size_t writeBytes) {
    if (!ebpWrites || m.mod == 3u || !m.usesEbp || writeBytes == 0u) return;
    if (!m.simpleEbpDisp) {
        ebpWrites->unknown = true;
        return;
    }
    const int firstSlot = floorSlot4(m.ebpDisp);
    const int lastSlot = floorSlot4(m.ebpDisp + static_cast<int>(writeBytes) - 1);
    for (int s = firstSlot; s <= lastSlot; s += 4)
        ebpWrites->offsets.push_back(s);
}

bool writesEbpReg(std::uint8_t reg) { return reg == 5u; }
bool writesEbpRm(const LeafModRM& m) { return m.mod == 3u && m.rm == 5u; }
bool writesEspReg(std::uint8_t reg) { return reg == 4u; }
bool writesEspRm(const LeafModRM& m) { return m.mod == 3u && m.rm == 4u; }

bool decodeLeafModRM(std::span<const std::uint8_t> bytes, std::size_t& pos,
                     bool addr16, LeafModRM& m) {
    m = {};
    if (pos >= bytes.size()) return false;
    const std::uint8_t b = bytes[pos++];
    m.mod = static_cast<std::uint8_t>(b >> 6);
    m.reg = static_cast<std::uint8_t>((b >> 3) & 7u);
    m.rm = static_cast<std::uint8_t>(b & 7u);
    if (m.mod == 3u) return true;
    if (addr16) {
        if (m.rm == 2u || m.rm == 3u || (m.mod != 0u && m.rm == 6u)) m.usesEbp = true;
        if (m.mod == 0u && m.rm == 6u) return consumeBytes(bytes, pos, 2);
        if (m.mod == 1u) return consumeBytes(bytes, pos, 1);
        if (m.mod == 2u) return consumeBytes(bytes, pos, 2);
        return true;
    }
    bool disp32 = false;
    bool sibSimpleEbp = false;
    if (m.rm == 4u) {
        if (pos >= bytes.size()) return false;
        const std::uint8_t sib = bytes[pos++];
        const std::uint8_t base = static_cast<std::uint8_t>(sib & 7u);
        const std::uint8_t index = static_cast<std::uint8_t>((sib >> 3) & 7u);
        if (m.mod == 0u && base == 5u) disp32 = true;
        if (m.mod != 0u && base == 5u) {
            m.usesEbp = true;
            sibSimpleEbp = (index == 4u);
        }
        if (index == 5u) m.usesEbp = true;
    } else if (m.mod == 0u && m.rm == 5u) {
        disp32 = true;
    } else if (m.mod != 0u && m.rm == 5u) {
        m.usesEbp = true;
        sibSimpleEbp = true;
    }
    std::int64_t disp = 0;
    if (disp32 || m.mod == 2u) {
        if (!readRel32(bytes, pos, disp)) return false;
    } else if (m.mod == 1u) {
        if (!readRel8(bytes, pos, disp)) return false;
    }
    if (sibSimpleEbp) {
        m.simpleEbpDisp = true;
        m.ebpDisp = static_cast<int>(disp);
    }
    return true;
}

bool decodeLeafTwoByteOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                         const PrefixInfo& p, DecodedLeafInst& inst,
                         bool& lockAllowed, EbpWriteSummary* ebpWrites) {
    // Reject F2/F3-prefixed 0F opcodes so SSE/BMI/VMX encodings cannot sneak in.
    if (p.hasF2 || p.hasF3 || pos >= bytes.size()) return false;
    const std::uint8_t op2 = bytes[pos++];
    const std::size_t opSize = p.opSize();
    LeafModRM m{};
    if (op2 == 0x1Fu) {
        return decodeLeafModRM(bytes, pos, p.addr16, m);
    }
    if (op2 == 0x31u) {
        return !p.op16;
    }
    if (op2 >= 0x40u && op2 <= 0x4Fu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspReg(m.reg)) return false;
        if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 >= 0x80u && op2 <= 0x8Fu) {
        if (p.op16) return false;
        std::int64_t disp = 0;
        if (!readRel32(bytes, pos, disp)) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op2 >= 0x90u && op2 <= 0x9Fu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op2 == 0xA2u) {
        // CPUID clobbers eax/ebx/ecx/edx (all in inline-asm clobber list).
        return true;
    }
    if (op2 == 0xA3u) {
        return decodeLeafModRM(bytes, pos, p.addr16, m);
    }
    if (op2 == 0xA4u || op2 == 0xACu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1) || writesEspRm(m)) return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xA5u || op2 == 0xADu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspRm(m)) return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xABu || op2 == 0xB3u || op2 == 0xBBu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspRm(m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xAFu || op2 == 0xB6u || op2 == 0xB7u || op2 == 0xBCu ||
        op2 == 0xBDu || op2 == 0xBEu || op2 == 0xBFu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspReg(m.reg)) return false;
        if (writesEbpReg(m.reg)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xB0u) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op2 == 0xB1u) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspRm(m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xBAu) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1) || m.reg < 4u) return false;
        if (m.reg != 4u) {
            if (writesEspRm(m)) return false;
            lockAllowed = (m.mod != 3u);
            recordLeafMemWrite(ebpWrites, m, opSize);
            if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        }
        return true;
    }
    if (op2 == 0xC0u) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op2 == 0xC1u) {
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspReg(m.reg) || writesEspRm(m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op2 == 0xC7u) {
        if (p.op16 || !decodeLeafModRM(bytes, pos, p.addr16, m) || m.reg != 1u || m.mod == 3u) return false;
        lockAllowed = true;
        recordLeafMemWrite(ebpWrites, m, 8u);
        return true;
    }
    if (op2 >= 0xC8u && op2 <= 0xCFu) {
        if (p.op16 || (op2 & 7u) == 4u) return false;
        if ((op2 & 7u) == 5u) markUnknownEbp(ebpWrites);
        return true;
    }
    return false;
}

bool decodeLeafLowOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                     std::uint8_t op, const PrefixInfo& p, DecodedLeafInst& inst,
                     bool& lockAllowed, EbpWriteSummary* ebpWrites) {
    const std::size_t opSize = p.opSize();
    if (op < 0x40u) {
        const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
        LeafModRM m{};
        if (low == 0u || low == 2u) {
            if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
            lockAllowed = (low == 0u && op != 0x38u && m.mod != 3u);
            if (low == 0u && op != 0x38u) recordLeafMemWrite(ebpWrites, m, 1u);
            return true;
        }
        if (low == 1u) {
            if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
            if (op != 0x39u) {
                if (writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordLeafMemWrite(ebpWrites, m, opSize);
                if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
            }
            return true;
        }
        if (low == 3u) {
            if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
            if (op != 0x3Bu && writesEspReg(m.reg)) return false;
            if (op != 0x3Bu && writesEbpReg(m.reg)) markUnknownEbp(ebpWrites);
            return true;
        }
        if (low == 4u) return consumeBytes(bytes, pos, 1);
        if (low == 5u) return consumeBytes(bytes, pos, opSize);
        if (op == 0x27u || op == 0x2Fu || op == 0x37u || op == 0x3Fu) return true; // DAA/DAS/AAA/AAS
        return false; // 06/07/0E/16/17/1E/1F segment push/pop
    }
    if (op <= 0x4Fu) {
        if ((op & 7u) == 4u) return false; // INC/DEC ESP
        if ((op & 7u) == 5u) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op <= 0x57u) {
        if ((op & 7u) == 5u) markUnknownEbp(ebpWrites); // PUSH EBP
        inst.stackDelta = static_cast<int>(opSize);
        return true;
    }
    if (op <= 0x5Fu) {
        if ((op & 7u) == 4u) return false; // POP ESP
        if ((op & 7u) == 5u) markUnknownEbp(ebpWrites); // POP EBP
        inst.stackDelta = -static_cast<int>(opSize);
        return true;
    }
    if (op == 0x60u) {
        markUnknownEbp(ebpWrites); // PUSHAD exposes EBP
        inst.stackDelta = p.op16 ? 16 : 32;
        return true;
    }
    if (op == 0x61u) {
        markUnknownEbp(ebpWrites); // POPAD writes EBP
        inst.stackDelta = p.op16 ? -16 : -32;
        return true;
    }
    if (op == 0x68u) {
        if (!consumeBytes(bytes, pos, opSize)) return false;
        inst.stackDelta = static_cast<int>(opSize);
        return true;
    }
    if (op == 0x69u || op == 0x6Bu) {
        LeafModRM m{};
        const std::size_t imm = (op == 0x69u) ? opSize : 1u;
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, imm) || writesEspReg(m.reg))
            return false;
        if (writesEbpReg(m.reg)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0x6Au) {
        if (!consumeBytes(bytes, pos, 1)) return false;
        inst.stackDelta = static_cast<int>(opSize);
        return true;
    }
    return false;
}

bool decodeLeafMidOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                     std::uint8_t op, const PrefixInfo& p, DecodedLeafInst& inst,
                     bool& lockAllowed, EbpWriteSummary* ebpWrites) {
    const std::size_t opSize = p.opSize();
    const std::size_t addrSize = p.addrSize();
    if (op <= 0x7Fu) {
        if (p.op16) return false;
        std::int64_t disp = 0;
        if (!readRel8(bytes, pos, disp)) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op == 0x80u || op == 0x82u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1)) return false;
        lockAllowed = (m.reg != 7u && m.mod != 3u);
        if (m.reg != 7u) recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0x81u || op == 0x83u) {
        LeafModRM m{};
        const std::size_t imm = (op == 0x81u) ? opSize : 1u;
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, imm)) return false;
        if (m.reg != 7u) {
            if (writesEspRm(m)) return false;
            lockAllowed = (m.mod != 3u);
            recordLeafMemWrite(ebpWrites, m, opSize);
            if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        }
        return true;
    }
    if (op == 0x84u || op == 0x85u || op == 0x8Au) {
        LeafModRM m{};
        return decodeLeafModRM(bytes, pos, p.addr16, m);
    }
    if (op == 0x88u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0x86u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0x87u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspReg(m.reg) || writesEspRm(m)) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0x89u || op == 0x8Cu) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspRm(m)) return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (op == 0x89u && (writesEbpReg(m.reg) || writesEbpRm(m))) markUnknownEbp(ebpWrites);
        if (op == 0x8Cu && writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0x8Bu) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || writesEspReg(m.reg)) return false;
        if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0x8Du) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || m.mod == 3u || writesEspReg(m.reg)) return false;
        if (m.usesEbp || writesEbpReg(m.reg)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0x8Fu) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || m.reg != 0u || writesEspRm(m)) return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        inst.stackDelta = -static_cast<int>(opSize);
        return true;
    }
    if (op >= 0x90u && op <= 0x97u) {
        if (op == 0x94u) return false; // XCHG EAX, ESP
        if (op == 0x95u) markUnknownEbp(ebpWrites); // XCHG EAX, EBP
        return true;
    }
    if (op == 0x98u || op == 0x99u || op == 0x9Eu || op == 0x9Fu) return true; // CBW/CWDE, CWD/CDQ, SAHF, LAHF
    if (op == 0x9Cu) { inst.stackDelta = static_cast<int>(opSize); return true; }
    if (op == 0x9Du) { inst.stackDelta = -static_cast<int>(opSize); return true; }
    if (op >= 0xA0u && op <= 0xA3u) return consumeBytes(bytes, pos, addrSize);
    if ((op >= 0xA4u && op <= 0xA7u) || (op >= 0xAAu && op <= 0xAFu)) return true; // String ops
    if (op == 0xA8u) return consumeBytes(bytes, pos, 1);
    if (op == 0xA9u) return consumeBytes(bytes, pos, opSize);
    if (op >= 0xB0u && op <= 0xB7u) return consumeBytes(bytes, pos, 1);
    if (op >= 0xB8u && op <= 0xBFu) {
        if (op == 0xBCu) return false; // MOV ESP, imm
        if (op == 0xBDu) markUnknownEbp(ebpWrites); // MOV EBP, imm
        return consumeBytes(bytes, pos, opSize);
    }
    return false;
}

bool decodeLeafHighOp(std::span<const std::uint8_t> bytes, std::size_t& pos,
                      std::uint8_t op, const PrefixInfo& p, DecodedLeafInst& inst,
                      bool& lockAllowed, EbpWriteSummary* ebpWrites) {
    const std::size_t opSize = p.opSize();
    if (op == 0xC0u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1) || m.reg == 6u) return false;
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0xC1u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1) || m.reg == 6u || writesEspRm(m))
            return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0xC6u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, 1) || m.reg != 0u) return false;
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0xC7u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || !consumeBytes(bytes, pos, opSize) || m.reg != 0u || writesEspRm(m))
            return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0xD0u || op == 0xD2u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || m.reg == 6u) return false;
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0xD1u || op == 0xD3u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || m.reg == 6u || writesEspRm(m)) return false;
        recordLeafMemWrite(ebpWrites, m, opSize);
        if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        return true;
    }
    if (op == 0xD7u) return true; // XLATB
    if (op >= 0xE0u && op <= 0xE3u) {
        if (p.op16) return false;
        std::int64_t disp = 0;
        if (!readRel8(bytes, pos, disp)) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        return true;
    }
    if (op == 0xE9u || op == 0xEBu) {
        if (p.op16) return false;
        std::int64_t disp = 0;
        if (!(op == 0xE9u ? readRel32(bytes, pos, disp) : readRel8(bytes, pos, disp))) return false;
        inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        inst.fallsThrough = false;
        return true;
    }
    if (op == 0xF5u || op == 0xF8u || op == 0xF9u || op == 0xFCu || op == 0xFDu) return true; // CMC/CLC/STC/CLD/STD
    if (op == 0xF6u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        if (m.reg <= 1u) return consumeBytes(bytes, pos, 1);
        if (m.reg == 2u || m.reg == 3u) {
            lockAllowed = (m.mod != 3u);
            recordLeafMemWrite(ebpWrites, m, 1u);
        }
        return true;
    }
    if (op == 0xF7u) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        if (m.reg <= 1u) return consumeBytes(bytes, pos, opSize);
        if (m.reg == 2u || m.reg == 3u) {
            if (writesEspRm(m)) return false;
            lockAllowed = (m.mod != 3u);
            recordLeafMemWrite(ebpWrites, m, opSize);
            if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
        }
        return true;
    }
    if (op == 0xFEu) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m) || m.reg > 1u) return false;
        lockAllowed = (m.mod != 3u);
        recordLeafMemWrite(ebpWrites, m, 1u);
        return true;
    }
    if (op == 0xFFu) {
        LeafModRM m{};
        if (!decodeLeafModRM(bytes, pos, p.addr16, m)) return false;
        if (m.reg == 0u || m.reg == 1u) {
            if (writesEspRm(m)) return false;
            lockAllowed = (m.mod != 3u);
            recordLeafMemWrite(ebpWrites, m, opSize);
            if (writesEbpRm(m)) markUnknownEbp(ebpWrites);
            return true;
        }
        if (m.reg == 6u) {
            inst.stackDelta = static_cast<int>(opSize);
            return true;
        }
        // Indirect/far CALL (2/3), indirect/far JMP (4/5), undefined (7).
        return false;
    }
    // Rejected: RET/RETF/IRET/LEAVE/ENTER/CALL/INT*/JMP-FAR/IN/OUT/HLT/CLI/STI/FPU/segment moves/etc.
    return false;
}

bool verifyLeafStackCfg(const std::vector<DecodedLeafInst>& insts,
                        std::unordered_map<std::size_t, std::size_t>& offsetToIndex,
                        std::size_t byteCount) {
    const std::size_t exitIndex = insts.size();
    offsetToIndex.emplace(byteCount, exitIndex);

    std::vector<std::optional<std::size_t>> targetIndices(insts.size());
    for (std::size_t i = 0; i < insts.size(); ++i) {
        if (!insts[i].branchTarget) continue;
        const std::int64_t target = *insts[i].branchTarget;
        if (target < 0 || target > static_cast<std::int64_t>(byteCount)) return false;
        const auto it = offsetToIndex.find(static_cast<std::size_t>(target));
        if (it == offsetToIndex.end()) return false;
        targetIndices[i] = it->second;
    }

    // Verify exact stack depth along every reachable path:
    // depth >= 0 everywhere (never pops saved ebp/edi/esi) and depth == 0 at exit.
    std::vector<int> depth(insts.size(), -1);
    std::vector<std::size_t> worklist;
    worklist.reserve(insts.size());
    depth[0] = 0;
    worklist.push_back(0);

    auto visitEdge = [&](std::size_t next, int nextDepth) -> bool {
        if (next == exitIndex) return nextDepth == 0;
        if (depth[next] == -1) {
            depth[next] = nextDepth;
            worklist.push_back(next);
            return true;
        }
        return depth[next] == nextDepth;
    };

    while (!worklist.empty()) {
        const std::size_t cur = worklist.back();
        worklist.pop_back();
        const int nextDepth = depth[cur] + insts[cur].stackDelta;
        if (nextDepth < 0) return false;
        if (insts[cur].fallsThrough && !visitEdge(cur + 1u, nextDepth)) return false;
        if (targetIndices[cur] && !visitEdge(*targetIndices[cur], nextDepth)) return false;
    }
    return true;
}

} // namespace

bool isSafeLeafFragment(std::span<const std::uint8_t> bytes, EbpWriteSummary* ebpWrites) {
    if (ebpWrites) *ebpWrites = {};
    if (bytes.empty()) return false;

    std::vector<DecodedLeafInst> insts;
    std::unordered_map<std::size_t, std::size_t> offsetToIndex;
    insts.reserve(bytes.size());

    for (std::size_t pos = 0; pos < bytes.size();) {
        const std::size_t instStart = pos;
        const PrefixInfo p = scanPrefixes(bytes, pos);
        if (pos >= bytes.size()) return false;

        const std::uint8_t op = bytes[pos++];
        DecodedLeafInst inst{};
        inst.offset = instStart;
        bool lockAllowed = false;

        bool decoded = false;
        if (op == 0x0Fu)
            decoded = decodeLeafTwoByteOp(bytes, pos, p, inst, lockAllowed, ebpWrites);
        else if (op < 0x70u)
            decoded = decodeLeafLowOp(bytes, pos, op, p, inst, lockAllowed, ebpWrites);
        else if (op < 0xC0u)
            decoded = decodeLeafMidOp(bytes, pos, op, p, inst, lockAllowed, ebpWrites);
        else
            decoded = decodeLeafHighOp(bytes, pos, op, p, inst, lockAllowed, ebpWrites);

        if (!decoded) return false;
        if (pos - instStart > 15u) return false;
        if (p.hasLock && !lockAllowed) return false;

        offsetToIndex.emplace(inst.offset, insts.size());
        insts.push_back(inst);
    }

    return verifyLeafStackCfg(insts, offsetToIndex, bytes.size());
}

} // namespace easyc::codegen::llvm_ir::x86
