#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace easyc::codegen::llvm_ir::x86 {

struct EbpWriteSummary {
    std::vector<int> offsets;
    bool unknown = false;
};

// x86-32 叶子置入代码校验器（影子 EBP 帧路径）：
// 仅放行整数指令且禁止控制流退出/特权指令/直接改 ESP/越界跳转/栈失衡，未知指令一律保守拒绝。
inline bool isSafeLeafFragment(std::span<const std::uint8_t> bytes,
                               EbpWriteSummary* ebpWrites = nullptr) {
    if (ebpWrites) *ebpWrites = {};
    if (bytes.empty()) return false;

    struct ModRM {
        std::uint8_t mod = 0;
        std::uint8_t reg = 0;
        std::uint8_t rm = 0;
        bool usesEbp = false;
        bool simpleEbpDisp = false;
        int ebpDisp = 0;
    };
    struct DecodedInst {
        std::size_t offset = 0;
        int stackDelta = 0;
        bool fallsThrough = true;
        std::optional<std::int64_t> branchTarget;
    };

    auto consume = [&](std::size_t& pos, std::size_t n) -> bool {
        if (n > bytes.size() - pos) return false;
        pos += n;
        return true;
    };
    auto readRel8 = [&](std::size_t& pos, std::int64_t& disp) -> bool {
        if (pos >= bytes.size()) return false;
        disp = static_cast<std::int64_t>(static_cast<std::int8_t>(bytes[pos++]));
        return true;
    };
    auto readRel32 = [&](std::size_t& pos, std::int64_t& disp) -> bool {
        if (bytes.size() - pos < 4) return false;
        const std::uint32_t raw =
            static_cast<std::uint32_t>(bytes[pos]) |
            (static_cast<std::uint32_t>(bytes[pos + 1]) << 8) |
            (static_cast<std::uint32_t>(bytes[pos + 2]) << 16) |
            (static_cast<std::uint32_t>(bytes[pos + 3]) << 24);
        pos += 4;
        disp = static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
        return true;
    };
    auto decodeModRM = [&](std::size_t& pos, bool addr16, ModRM& m) -> bool {
        m = {};
        if (pos >= bytes.size()) return false;
        const std::uint8_t b = bytes[pos++];
        m.mod = static_cast<std::uint8_t>(b >> 6);
        m.reg = static_cast<std::uint8_t>((b >> 3) & 7u);
        m.rm = static_cast<std::uint8_t>(b & 7u);
        if (m.mod == 3u) return true;
        if (addr16) {
            if (m.rm == 2u || m.rm == 3u || (m.mod != 0u && m.rm == 6u)) m.usesEbp = true;
            if (m.mod == 0u && m.rm == 6u) return consume(pos, 2);
            if (m.mod == 1u) return consume(pos, 1);
            if (m.mod == 2u) return consume(pos, 2);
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
            if (!readRel32(pos, disp)) return false;
        } else if (m.mod == 1u) {
            if (!readRel8(pos, disp)) return false;
        }
        if (sibSimpleEbp) {
            m.simpleEbpDisp = true;
            m.ebpDisp = static_cast<int>(disp);
        }
        return true;
    };
    auto floor4 = [](int x) -> int {
        return x >= 0 ? (x & ~3) : -(((-x + 3) / 4) * 4);
    };
    auto markUnknownEbp = [&]() {
        if (ebpWrites) ebpWrites->unknown = true;
    };
    auto recordMemWrite = [&](const ModRM& m, std::size_t writeBytes) {
        if (!ebpWrites || m.mod == 3u || !m.usesEbp || writeBytes == 0u) return;
        if (!m.simpleEbpDisp) {
            ebpWrites->unknown = true;
            return;
        }
        const int firstSlot = floor4(m.ebpDisp);
        const int lastSlot = floor4(m.ebpDisp + static_cast<int>(writeBytes) - 1);
        for (int s = firstSlot; s <= lastSlot; s += 4)
            ebpWrites->offsets.push_back(s);
    };
    auto writesEbpReg = [](std::uint8_t reg) -> bool { return reg == 5u; };
    auto writesEbpRm = [](const ModRM& m) -> bool { return m.mod == 3u && m.rm == 5u; };
    auto writesEspReg = [](std::uint8_t reg) -> bool { return reg == 4u; };
    auto writesEspRm = [](const ModRM& m) -> bool { return m.mod == 3u && m.rm == 4u; };

    std::vector<DecodedInst> insts;
    std::unordered_map<std::size_t, std::size_t> offsetToIndex;
    insts.reserve(bytes.size());

    for (std::size_t pos = 0; pos < bytes.size();) {
        const std::size_t instStart = pos;
        bool hasLock = false;
        bool hasF2 = false;
        bool hasF3 = false;
        bool op16 = false;
        bool addr16 = false;

        while (pos < bytes.size()) {
            const std::uint8_t p = bytes[pos];
            if (p == 0xF0u) { hasLock = true; ++pos; }
            else if (p == 0xF2u) { hasF2 = true; ++pos; }
            else if (p == 0xF3u) { hasF3 = true; ++pos; }
            else if (p == 0x66u) { op16 = true; ++pos; }
            else if (p == 0x67u) { addr16 = true; ++pos; }
            else if (p == 0x26u || p == 0x2Eu || p == 0x36u || p == 0x3Eu || p == 0x64u || p == 0x65u) { ++pos; }
            else break;
        }
        if (pos >= bytes.size()) return false;

        const std::size_t opSize = op16 ? 2u : 4u;
        const std::size_t addrSize = addr16 ? 2u : 4u;
        const std::uint8_t op = bytes[pos++];

        DecodedInst inst{};
        inst.offset = instStart;
        bool lockAllowed = false;

        if (op == 0x0Fu) {
            // Reject F2/F3-prefixed 0F opcodes so SSE/BMI/VMX encodings cannot sneak in.
            if (hasF2 || hasF3 || pos >= bytes.size()) return false;
            const std::uint8_t op2 = bytes[pos++];
            ModRM m{};
            if (op2 == 0x1Fu) {
                if (!decodeModRM(pos, addr16, m)) return false;
            } else if (op2 == 0x31u) {
                if (op16) return false;
            } else if (op2 >= 0x40u && op2 <= 0x4Fu) {
                if (!decodeModRM(pos, addr16, m) || writesEspReg(m.reg)) return false;
                if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp();
            } else if (op2 >= 0x80u && op2 <= 0x8Fu) {
                if (op16) return false;
                std::int64_t disp = 0;
                if (!readRel32(pos, disp)) return false;
                inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
            } else if (op2 >= 0x90u && op2 <= 0x9Fu) {
                if (!decodeModRM(pos, addr16, m)) return false;
                recordMemWrite(m, 1u);
            } else if (op2 == 0xA2u) {
                // CPUID clobbers eax/ebx/ecx/edx (all in inline-asm clobber list).
            } else if (op2 == 0xA3u) {
                if (!decodeModRM(pos, addr16, m)) return false;
            } else if (op2 == 0xA4u || op2 == 0xACu) {
                if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || writesEspRm(m)) return false;
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            } else if (op2 == 0xA5u || op2 == 0xADu) {
                if (!decodeModRM(pos, addr16, m) || writesEspRm(m)) return false;
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            } else if (op2 == 0xABu || op2 == 0xB3u || op2 == 0xBBu) {
                if (!decodeModRM(pos, addr16, m) || writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            } else if (op2 == 0xAFu || op2 == 0xB6u || op2 == 0xB7u || op2 == 0xBCu ||
                       op2 == 0xBDu || op2 == 0xBEu || op2 == 0xBFu) {
                if (!decodeModRM(pos, addr16, m) || writesEspReg(m.reg)) return false;
                if (writesEbpReg(m.reg)) markUnknownEbp();
            } else if (op2 == 0xB0u) {
                if (!decodeModRM(pos, addr16, m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, 1u);
            } else if (op2 == 0xB1u) {
                if (!decodeModRM(pos, addr16, m) || writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            } else if (op2 == 0xBAu) {
                if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || m.reg < 4u) return false;
                if (m.reg != 4u) {
                    if (writesEspRm(m)) return false;
                    lockAllowed = (m.mod != 3u);
                    recordMemWrite(m, opSize);
                    if (writesEbpRm(m)) markUnknownEbp();
                }
            } else if (op2 == 0xC0u) {
                if (!decodeModRM(pos, addr16, m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, 1u);
            } else if (op2 == 0xC1u) {
                if (!decodeModRM(pos, addr16, m) || writesEspReg(m.reg) || writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp();
            } else if (op2 == 0xC7u) {
                if (op16 || !decodeModRM(pos, addr16, m) || m.reg != 1u || m.mod == 3u) return false;
                lockAllowed = true;
                recordMemWrite(m, 8u);
            } else if (op2 >= 0xC8u && op2 <= 0xCFu) {
                if (op16 || (op2 & 7u) == 4u) return false;
                if ((op2 & 7u) == 5u) markUnknownEbp();
            } else {
                return false;
            }
        } else if (op < 0x40u) {
            const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
            ModRM m{};
            if (low == 0u || low == 2u) {
                if (!decodeModRM(pos, addr16, m)) return false;
                lockAllowed = (low == 0u && op != 0x38u && m.mod != 3u);
                if (low == 0u && op != 0x38u) recordMemWrite(m, 1u);
            } else if (low == 1u) {
                if (!decodeModRM(pos, addr16, m)) return false;
                if (op != 0x39u) {
                    if (writesEspRm(m)) return false;
                    lockAllowed = (m.mod != 3u);
                    recordMemWrite(m, opSize);
                    if (writesEbpRm(m)) markUnknownEbp();
                }
            } else if (low == 3u) {
                if (!decodeModRM(pos, addr16, m)) return false;
                if (op != 0x3Bu && writesEspReg(m.reg)) return false;
                if (op != 0x3Bu && writesEbpReg(m.reg)) markUnknownEbp();
            } else if (low == 4u) {
                if (!consume(pos, 1)) return false;
            } else if (low == 5u) {
                if (!consume(pos, opSize)) return false;
            } else if (op == 0x27u || op == 0x2Fu || op == 0x37u || op == 0x3Fu) {
                // DAA/DAS/AAA/AAS (1 byte, writes AL/AX).
            } else {
                // 06/07/0E/16/17/1E/1F segment push/pop.
                return false;
            }
        } else if (op >= 0x40u && op <= 0x4Fu) {
            if ((op & 7u) == 4u) return false; // INC/DEC ESP
            if ((op & 7u) == 5u) markUnknownEbp();
        } else if (op >= 0x50u && op <= 0x57u) {
            if ((op & 7u) == 5u) markUnknownEbp(); // PUSH EBP
            inst.stackDelta = static_cast<int>(opSize);
        } else if (op >= 0x58u && op <= 0x5Fu) {
            if ((op & 7u) == 4u) return false; // POP ESP
            if ((op & 7u) == 5u) markUnknownEbp(); // POP EBP
            inst.stackDelta = -static_cast<int>(opSize);
        } else if (op == 0x60u) {
            markUnknownEbp(); // PUSHAD exposes EBP
            inst.stackDelta = op16 ? 16 : 32;
        } else if (op == 0x61u) {
            markUnknownEbp(); // POPAD writes EBP
            inst.stackDelta = op16 ? -16 : -32;
        } else if (op == 0x68u) {
            if (!consume(pos, opSize)) return false;
            inst.stackDelta = static_cast<int>(opSize);
        } else if (op == 0x69u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, opSize) || writesEspReg(m.reg)) return false;
            if (writesEbpReg(m.reg)) markUnknownEbp();
        } else if (op == 0x6Au) {
            if (!consume(pos, 1)) return false;
            inst.stackDelta = static_cast<int>(opSize);
        } else if (op == 0x6Bu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || writesEspReg(m.reg)) return false;
            if (writesEbpReg(m.reg)) markUnknownEbp();
        } else if (op >= 0x70u && op <= 0x7Fu) {
            if (op16) return false;
            std::int64_t disp = 0;
            if (!readRel8(pos, disp)) return false;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        } else if (op == 0x80u || op == 0x82u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1)) return false;
            lockAllowed = (m.reg != 7u && m.mod != 3u);
            if (m.reg != 7u) recordMemWrite(m, 1u);
        } else if (op == 0x81u || op == 0x83u) {
            ModRM m{};
            const std::size_t imm = (op == 0x81u) ? opSize : 1u;
            if (!decodeModRM(pos, addr16, m) || !consume(pos, imm)) return false;
            if (m.reg != 7u) {
                if (writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            }
        } else if (op == 0x84u || op == 0x85u || op == 0x8Au) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
        } else if (op == 0x88u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
            recordMemWrite(m, 1u);
        } else if (op == 0x86u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
            lockAllowed = (m.mod != 3u);
            recordMemWrite(m, 1u);
        } else if (op == 0x87u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || writesEspReg(m.reg) || writesEspRm(m)) return false;
            lockAllowed = (m.mod != 3u);
            recordMemWrite(m, opSize);
            if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0x89u || op == 0x8Cu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || writesEspRm(m)) return false;
            recordMemWrite(m, opSize);
            if (op == 0x89u && (writesEbpReg(m.reg) || writesEbpRm(m))) markUnknownEbp();
            if (op == 0x8Cu && writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0x8Bu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || writesEspReg(m.reg)) return false;
            if (writesEbpReg(m.reg) || writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0x8Du) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || m.mod == 3u || writesEspReg(m.reg)) return false;
            if (m.usesEbp || writesEbpReg(m.reg)) markUnknownEbp();
        } else if (op == 0x8Fu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || m.reg != 0u || writesEspRm(m)) return false;
            recordMemWrite(m, opSize);
            if (writesEbpRm(m)) markUnknownEbp();
            inst.stackDelta = -static_cast<int>(opSize);
        } else if (op >= 0x90u && op <= 0x97u) {
            if (op == 0x94u) return false; // XCHG EAX, ESP
            if (op == 0x95u) markUnknownEbp(); // XCHG EAX, EBP
        } else if (op == 0x98u || op == 0x99u || op == 0x9Eu || op == 0x9Fu) {
            // CBW/CWDE, CWD/CDQ, SAHF, LAHF
        } else if (op == 0x9Cu) {
            inst.stackDelta = static_cast<int>(opSize);
        } else if (op == 0x9Du) {
            inst.stackDelta = -static_cast<int>(opSize);
        } else if (op >= 0xA0u && op <= 0xA3u) {
            if (!consume(pos, addrSize)) return false;
        } else if ((op >= 0xA4u && op <= 0xA7u) || (op >= 0xAAu && op <= 0xAFu)) {
            // String ops (MOVS/CMPS/STOS/LODS/SCAS)
        } else if (op == 0xA8u) {
            if (!consume(pos, 1)) return false;
        } else if (op == 0xA9u) {
            if (!consume(pos, opSize)) return false;
        } else if (op >= 0xB0u && op <= 0xB7u) {
            if (!consume(pos, 1)) return false;
        } else if (op >= 0xB8u && op <= 0xBFu) {
            if (op == 0xBCu) return false; // MOV ESP, imm
            if (op == 0xBDu) markUnknownEbp(); // MOV EBP, imm
            if (!consume(pos, opSize)) return false;
        } else if (op == 0xC0u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || m.reg == 6u) return false;
            recordMemWrite(m, 1u);
        } else if (op == 0xC1u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || m.reg == 6u || writesEspRm(m)) return false;
            recordMemWrite(m, opSize);
            if (writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0xC6u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1) || m.reg != 0u) return false;
            recordMemWrite(m, 1u);
        } else if (op == 0xC7u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, opSize) || m.reg != 0u || writesEspRm(m)) return false;
            recordMemWrite(m, opSize);
            if (writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0xD0u || op == 0xD2u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || m.reg == 6u) return false;
            recordMemWrite(m, 1u);
        } else if (op == 0xD1u || op == 0xD3u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || m.reg == 6u || writesEspRm(m)) return false;
            recordMemWrite(m, opSize);
            if (writesEbpRm(m)) markUnknownEbp();
        } else if (op == 0xD7u) {
            // XLATB
        } else if (op >= 0xE0u && op <= 0xE3u) {
            if (op16) return false;
            std::int64_t disp = 0;
            if (!readRel8(pos, disp)) return false;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        } else if (op == 0xE9u) {
            if (op16) return false;
            std::int64_t disp = 0;
            if (!readRel32(pos, disp)) return false;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
            inst.fallsThrough = false;
        } else if (op == 0xEBu) {
            if (op16) return false;
            std::int64_t disp = 0;
            if (!readRel8(pos, disp)) return false;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
            inst.fallsThrough = false;
        } else if (op == 0xF5u || op == 0xF8u || op == 0xF9u || op == 0xFCu || op == 0xFDu) {
            // CMC, CLC, STC, CLD, STD
        } else if (op == 0xF6u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
            if (m.reg <= 1u) {
                if (!consume(pos, 1)) return false;
            } else if (m.reg == 2u || m.reg == 3u) {
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, 1u);
            }
        } else if (op == 0xF7u) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
            if (m.reg <= 1u) {
                if (!consume(pos, opSize)) return false;
            } else if (m.reg == 2u || m.reg == 3u) {
                if (writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            }
        } else if (op == 0xFEu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m) || m.reg > 1u) return false;
            lockAllowed = (m.mod != 3u);
            recordMemWrite(m, 1u);
        } else if (op == 0xFFu) {
            ModRM m{};
            if (!decodeModRM(pos, addr16, m)) return false;
            if (m.reg == 0u || m.reg == 1u) {
                if (writesEspRm(m)) return false;
                lockAllowed = (m.mod != 3u);
                recordMemWrite(m, opSize);
                if (writesEbpRm(m)) markUnknownEbp();
            } else if (m.reg == 6u) {
                inst.stackDelta = static_cast<int>(opSize);
            } else {
                // Indirect/far CALL (2/3), indirect/far JMP (4/5), undefined (7).
                return false;
            }
        } else {
            // Rejected: RET/RETF/IRET/LEAVE/ENTER/CALL/INT*/JMP-FAR/IN/OUT/HLT/CLI/STI/FPU/segment moves/etc.
            return false;
        }

        if (pos - instStart > 15u) return false;
        if (hasLock && !lockAllowed) return false;

        offsetToIndex.emplace(inst.offset, insts.size());
        insts.push_back(inst);
    }

    const std::size_t exitIndex = insts.size();
    offsetToIndex.emplace(bytes.size(), exitIndex);

    std::vector<std::optional<std::size_t>> targetIndices(insts.size());
    for (std::size_t i = 0; i < insts.size(); ++i) {
        if (!insts[i].branchTarget) continue;
        const std::int64_t target = *insts[i].branchTarget;
        if (target < 0 || target > static_cast<std::int64_t>(bytes.size())) return false;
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

// Conservative entry-register liveness check for leaf fragments wrapped in
// sourceFragmentShadow(). At fragment entry, only ESP (reg 4) and EBP (reg 5)
// hold defined values; EAX/ECX/EDX/EBX/ESI/EDI hold arbitrary LLVM state.
// Returns true if any reachable instruction may read a GPR before defining it
// (e.g. fastcall `mov [ebp-4], ecx` = 89 4D FC), so the caller fails closed.
inline bool readsUndefinedEntryRegister(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return false;

    constexpr std::uint8_t kEntryDefined = (1u << 4) | (1u << 5); // ESP, EBP
    auto bit = [](std::uint8_t r) -> std::uint8_t { return static_cast<std::uint8_t>(1u << (r & 7u)); };
    auto bit8 = [](std::uint8_t r) -> std::uint8_t { return static_cast<std::uint8_t>(1u << (r & 3u)); };

    struct ModRMInfo {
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
        std::int8_t popReg = -1;    // 0..7 = pop reg, 8 = popad, 9 = popf
        bool readsEspMem = false;   // memory operand uses ESP
        bool fallsThrough = true;
        std::optional<std::int64_t> branchTarget;
    };

    auto consume = [&](std::size_t& pos, std::size_t n) -> bool {
        if (n > bytes.size() - pos) return false;
        pos += n;
        return true;
    };
    auto readRel8 = [&](std::size_t& pos, std::int64_t& disp) -> bool {
        if (pos >= bytes.size()) return false;
        disp = static_cast<std::int64_t>(static_cast<std::int8_t>(bytes[pos++]));
        return true;
    };
    auto readRel32 = [&](std::size_t& pos, std::int64_t& disp) -> bool {
        if (bytes.size() - pos < 4) return false;
        const std::uint32_t raw =
            static_cast<std::uint32_t>(bytes[pos]) |
            (static_cast<std::uint32_t>(bytes[pos + 1]) << 8) |
            (static_cast<std::uint32_t>(bytes[pos + 2]) << 16) |
            (static_cast<std::uint32_t>(bytes[pos + 3]) << 24);
        pos += 4;
        disp = static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
        return true;
    };
    auto decodeModRM = [&](std::size_t& pos, bool addr16, ModRMInfo& m) -> bool {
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
            if (m.mod == 0u && m.rm == 6u) return consume(pos, 2);
            m.addrReadMask = kRm16[m.rm];
            if (m.mod == 1u) return consume(pos, 1);
            if (m.mod == 2u) return consume(pos, 2);
            return true;
        }
        bool disp32 = false;
        if (m.rm == 4u) {
            if (pos >= bytes.size()) return false;
            const std::uint8_t sib = bytes[pos++];
            const std::uint8_t index = static_cast<std::uint8_t>((sib >> 3) & 7u);
            const std::uint8_t base = static_cast<std::uint8_t>(sib & 7u);
            if (index != 4u) m.addrReadMask |= bit(index);
            if (m.mod == 0u && base == 5u) disp32 = true;
            else m.addrReadMask |= bit(base);
        } else if (m.mod == 0u && m.rm == 5u) {
            disp32 = true;
        } else {
            m.addrReadMask |= bit(m.rm);
        }
        if (disp32 || m.mod == 2u) return consume(pos, 4);
        if (m.mod == 1u) return consume(pos, 1);
        return true;
    };

    std::vector<InstRW> insts;
    std::unordered_map<std::size_t, std::size_t> offsetToIndex;
    for (std::size_t pos = 0; pos < bytes.size();) {
        const std::size_t instStart = pos;
        bool hasRep = false, op16 = false, addr16 = false;
        while (pos < bytes.size()) {
            const std::uint8_t p = bytes[pos];
            if (p == 0xF0u || p == 0x26u || p == 0x2Eu || p == 0x36u || p == 0x3Eu || p == 0x64u || p == 0x65u) ++pos;
            else if (p == 0xF2u || p == 0xF3u) { hasRep = true; ++pos; }
            else if (p == 0x66u) { op16 = true; ++pos; }
            else if (p == 0x67u) { addr16 = true; ++pos; }
            else break;
        }
        if (pos >= bytes.size()) return true;
        const std::size_t opSize = op16 ? 2u : 4u;
        const std::size_t addrSize = addr16 ? 2u : 4u;
        const std::uint8_t op = bytes[pos++];
        InstRW inst{};
        inst.offset = instStart;

        if (op == 0x0Fu) {
            if (pos >= bytes.size()) return true;
            const std::uint8_t op2 = bytes[pos++];
            ModRMInfo m{};
            if (op2 == 0x1Fu) {
                if (!decodeModRM(pos, addr16, m)) return true;
            } else if (op2 == 0x31u) {
                inst.writeMask = bit(0) | bit(2); // RDTSC -> EAX, EDX
            } else if (op2 >= 0x40u && op2 <= 0x4Fu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | bit(m.reg) | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 >= 0x80u && op2 <= 0x8Fu) {
                std::int64_t disp = 0;
                if (!readRel32(pos, disp)) return true;
                inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
            } else if (op2 >= 0x90u && op2 <= 0x9Fu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask;
            } else if (op2 == 0xA2u) {
                inst.readMask = bit(0) | bit(1); // CPUID reads EAX leaf and ECX sub-leaf
                inst.writeMask = bit(0) | bit(1) | bit(2) | bit(3);
            } else if (op2 == 0xA3u || op2 == 0xABu || op2 == 0xB3u || op2 == 0xBBu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | bit(m.reg) | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 == 0xA4u || op2 == 0xACu) {
                if (!decodeModRM(pos, addr16, m) || !consume(pos, 1)) return true;
                inst.readMask = m.addrReadMask | bit(m.reg) | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 == 0xA5u || op2 == 0xADu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | bit(m.reg) | bit(1) | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 == 0xAFu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | bit(m.reg) | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 == 0xB6u || op2 == 0xB7u || op2 == 0xBEu || op2 == 0xBFu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                const bool src8 = (op2 == 0xB6u || op2 == 0xBEu);
                inst.readMask = m.addrReadMask | (m.mod == 3u ? (src8 ? bit8(m.rm) : bit(m.rm)) : 0);
                if (!op16) inst.writeMask = bit(m.reg);
            } else if (op2 == 0xBCu || op2 == 0xBDu) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | (m.mod == 3u ? bit(m.rm) : 0);
                if (!op16) inst.writeMask = bit(m.reg);
            } else if (op2 == 0xB0u || op2 == 0xB1u) {
                if (!decodeModRM(pos, addr16, m)) return true;
                const bool b8 = (op2 == 0xB0u);
                inst.readMask = m.addrReadMask | bit(0) | (b8 ? bit8(m.reg) : bit(m.reg)) |
                                (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
            } else if (op2 == 0xBAu) {
                if (!decodeModRM(pos, addr16, m) || !consume(pos, 1)) return true;
                inst.readMask = m.addrReadMask | (m.mod == 3u ? bit(m.rm) : 0);
            } else if (op2 == 0xC0u || op2 == 0xC1u) {
                if (!decodeModRM(pos, addr16, m)) return true;
                const bool b8 = (op2 == 0xC0u);
                inst.readMask = m.addrReadMask | (b8 ? bit8(m.reg) : bit(m.reg)) |
                                (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
            } else if (op2 == 0xC7u) {
                if (!decodeModRM(pos, addr16, m)) return true;
                inst.readMask = m.addrReadMask | bit(0) | bit(1) | bit(2) | bit(3);
            } else if (op2 >= 0xC8u && op2 <= 0xCFu) {
                inst.readMask = bit(op2 & 7u);
            } else {
                return true;
            }
        } else if (op < 0x40u) {
            const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
            ModRMInfo m{};
            if (low <= 3u) {
                if (!decodeModRM(pos, addr16, m)) return true;
                const bool b8 = (low == 0u || low == 2u);
                const bool selfZero = !b8 && !op16 && m.mod == 3u && m.reg == m.rm &&
                                      (op == 0x29u || op == 0x2Bu || op == 0x31u || op == 0x33u);
                if (selfZero) {
                    inst.writeMask = bit(m.reg);
                } else {
                    inst.readMask = m.addrReadMask | (b8 ? bit8(m.reg) : bit(m.reg)) |
                                    (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
                }
            } else if (low == 4u) {
                if (!consume(pos, 1)) return true;
                inst.readMask = bit(0);
            } else if (low == 5u) {
                if (!consume(pos, opSize)) return true;
                inst.readMask = bit(0);
            } else {
                inst.readMask = bit(0);
            }
        } else if (op >= 0x40u && op <= 0x4Fu) {
            inst.readMask = bit(op & 7u);
        } else if (op >= 0x50u && op <= 0x57u) {
            // Defer reading pushed register until/unless observed via pop or [esp+...];
            // this permits standard balanced callee-save prologues (push esi/edi/ebx ... pop).
            if (op16) return true;
            inst.pushReg = static_cast<std::int8_t>(op & 7u);
        } else if (op >= 0x58u && op <= 0x5Fu) {
            if (op16) return true;
            inst.popReg = static_cast<std::int8_t>(op & 7u);
        } else if (op == 0x60u) {
            if (op16) return true;
            inst.pushReg = 8; // PUSHAD
        } else if (op == 0x61u) {
            if (op16) return true;
            inst.popReg = 8; // POPAD
        } else if (op == 0x68u) {
            if (op16 || !consume(pos, opSize)) return true;
            inst.pushReg = 9; // push imm32
        } else if (op == 0x69u || op == 0x6Bu) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, op == 0x69u ? opSize : 1u)) return true;
            inst.readMask = m.addrReadMask | (m.mod == 3u ? bit(m.rm) : 0);
            if (!op16) inst.writeMask = bit(m.reg);
        } else if (op == 0x6Au) {
            if (!consume(pos, 1)) return true;
            inst.pushReg = 9; // push imm8
        } else if (op >= 0x70u && op <= 0x7Fu) {
            std::int64_t disp = 0;
            if (!readRel8(pos, disp)) return true;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        } else if (op == 0x80u || op == 0x82u || op == 0x81u || op == 0x83u) {
            ModRMInfo m{};
            const std::size_t imm = (op == 0x81u) ? opSize : 1u;
            if (!decodeModRM(pos, addr16, m) || !consume(pos, imm)) return true;
            const bool b8 = (op == 0x80u || op == 0x82u);
            inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
        } else if (op == 0x84u || op == 0x85u || op == 0x86u || op == 0x87u) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            const bool b8 = (op == 0x84u || op == 0x86u);
            inst.readMask = m.addrReadMask | (b8 ? bit8(m.reg) : bit(m.reg)) |
                            (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
        } else if (op == 0x88u || op == 0x89u) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            const bool b8 = (op == 0x88u);
            inst.readMask = m.addrReadMask | (b8 ? bit8(m.reg) : bit(m.reg));
            if (!b8 && !op16 && m.mod == 3u) inst.writeMask = bit(m.rm);
        } else if (op == 0x8Au || op == 0x8Bu) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            const bool b8 = (op == 0x8Au);
            inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
            if (!b8 && !op16) inst.writeMask = bit(m.reg);
        } else if (op == 0x8Cu) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            inst.readMask = m.addrReadMask;
            if (!op16 && m.mod == 3u) inst.writeMask = bit(m.rm);
        } else if (op == 0x8Du) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            inst.readMask = m.addrReadMask;
            if (!op16) inst.writeMask = bit(m.reg);
        } else if (op == 0x8Fu) {
            if (op16) return true;
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m) || m.reg != 0u) return true;
            inst.readMask = m.addrReadMask;
            inst.popReg = (m.mod == 3u) ? static_cast<std::int8_t>(m.rm) : static_cast<std::int8_t>(10);
        } else if (op == 0x90u) {
            // NOP
        } else if (op >= 0x91u && op <= 0x97u) {
            inst.readMask = bit(0) | bit(op & 7u);
        } else if (op == 0x98u || op == 0x99u) {
            inst.readMask = bit(0);
            if (op == 0x99u && !op16) inst.writeMask = bit(2);
        } else if (op == 0x9Cu) {
            if (op16) return true;
            inst.pushReg = 9; // PUSHFD
        } else if (op == 0x9Du) {
            if (op16) return true;
            inst.popReg = 9;  // POPFD
        } else if (op == 0x9Fu) {
            // LAHF
        } else if (op == 0x9Eu) {
            inst.readMask = bit(0);
        } else if (op == 0xA0u || op == 0xA1u) {
            if (!consume(pos, addrSize)) return true;
            if (op == 0xA1u && !op16) inst.writeMask = bit(0);
        } else if (op == 0xA2u || op == 0xA3u) {
            if (!consume(pos, addrSize)) return true;
            inst.readMask = bit(0);
        } else if (op >= 0xA4u && op <= 0xA7u) {
            inst.readMask = bit(6) | bit(7) | (hasRep ? bit(1) : 0);
        } else if (op == 0xAAu || op == 0xABu) {
            inst.readMask = bit(0) | bit(7) | (hasRep ? bit(1) : 0);
        } else if (op == 0xACu || op == 0xADu) {
            inst.readMask = bit(6) | (hasRep ? bit(1) : 0);
            // With REP, ECX==0 skips execution so EAX is not guaranteed written.
            if (op == 0xADu && !op16 && !hasRep) inst.writeMask = bit(0);
        } else if (op == 0xAEu || op == 0xAFu) {
            inst.readMask = bit(0) | bit(7) | (hasRep ? bit(1) : 0);
        } else if (op == 0xA8u || op == 0xA9u) {
            if (!consume(pos, op == 0xA8u ? 1u : opSize)) return true;
            inst.readMask = bit(0);
        } else if (op >= 0xB0u && op <= 0xB7u) {
            if (!consume(pos, 1)) return true;
        } else if (op >= 0xB8u && op <= 0xBFu) {
            if (!consume(pos, opSize)) return true;
            if (!op16) inst.writeMask = bit(op & 7u);
        } else if (op == 0xC0u || op == 0xC1u) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, 1)) return true;
            const bool b8 = (op == 0xC0u);
            inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
        } else if (op == 0xC6u || op == 0xC7u) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m) || !consume(pos, op == 0xC6u ? 1u : opSize)) return true;
            inst.readMask = m.addrReadMask;
            if (op == 0xC7u && !op16 && m.mod == 3u) inst.writeMask = bit(m.rm);
        } else if (op == 0xD0u || op == 0xD1u || op == 0xD2u || op == 0xD3u) {
            ModRMInfo m{};
            if (!decodeModRM(pos, addr16, m)) return true;
            const bool b8 = (op == 0xD0u || op == 0xD2u);
            const bool byCl = (op == 0xD2u || op == 0xD3u);
            inst.readMask = m.addrReadMask | (byCl ? bit(1) : 0) |
                            (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
        } else if (op == 0xD7u) {
            inst.readMask = bit(0) | bit(3);
        } else if (op >= 0xE0u && op <= 0xE3u) {
            std::int64_t disp = 0;
            if (!readRel8(pos, disp)) return true;
            inst.readMask = bit(1);
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
        } else if (op == 0xE9u || op == 0xEBu) {
            std::int64_t disp = 0;
            if (!(op == 0xE9u ? readRel32(pos, disp) : readRel8(pos, disp))) return true;
            inst.branchTarget = static_cast<std::int64_t>(pos) + disp;
            inst.fallsThrough = false;
        } else if (op == 0xF5u || op == 0xF8u || op == 0xF9u || op == 0xFCu || op == 0xFDu) {
            // Flag ops
        } else if (op == 0xF6u || op == 0xF7u) {
            ModRMInfo m{};
            const bool b8 = (op == 0xF6u);
            if (!decodeModRM(pos, addr16, m)) return true;
            if (m.reg <= 1u && !consume(pos, b8 ? 1u : opSize)) return true;
            inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
            if (m.reg >= 4u) {
                inst.readMask |= bit(0);
                if (!b8 && m.reg >= 6u) inst.readMask |= bit(2); // DIV/IDIV reads EDX:EAX
                if (!b8 && !op16) inst.writeMask = bit(0) | bit(2);
            }
        } else if (op == 0xFEu || op == 0xFFu) {
            ModRMInfo m{};
            const bool b8 = (op == 0xFEu);
            if (!decodeModRM(pos, addr16, m)) return true;
            inst.readMask = m.addrReadMask | (m.mod == 3u ? (b8 ? bit8(m.rm) : bit(m.rm)) : 0);
            if (!b8 && m.reg == 6u) {
                if (op16) return true;
                inst.pushReg = 9; // PUSH r/m32
            }
        } else {
            return true;
        }
        if ((inst.readMask & bit(4)) != 0u) inst.readsEspMem = true;
        offsetToIndex.emplace(inst.offset, insts.size());
        insts.push_back(inst);
    }

    const std::size_t exitIndex = insts.size();
    offsetToIndex.emplace(bytes.size(), exitIndex);
    std::vector<std::optional<std::size_t>> targetIndices(insts.size());
    for (std::size_t i = 0; i < insts.size(); ++i) {
        if (!insts[i].branchTarget) continue;
        const auto it = offsetToIndex.find(static_cast<std::size_t>(*insts[i].branchTarget));
        if (it == offsetToIndex.end()) return true;
        targetIndices[i] = it->second;
    }

    // Must-be-defined forward dataflow (intersection at CFG joins), tracking
    // definedness of pushed stack slots so balanced callee-save push/pop
    // prologues are allowed while leaking an undefined reg via push+pop or
    // [esp+...] is rejected.
    struct State {
        std::uint8_t regs = 0;
        std::vector<bool> stackDef;
    };
    std::vector<bool> visited(insts.size(), false);
    std::vector<State> stateIn(insts.size());
    std::vector<std::size_t> worklist;
    visited[0] = true;
    stateIn[0].regs = kEntryDefined;
    worklist.push_back(0);
    while (!worklist.empty()) {
        const std::size_t cur = worklist.back();
        worklist.pop_back();
        const auto& ins = insts[cur];
        State st = stateIn[cur];
        if ((ins.readMask & ~st.regs) != 0u) return true;
        if (ins.readsEspMem) {
            for (bool slotDef : st.stackDef)
                if (!slotDef) return true;
        }
        if (ins.pushReg >= 0) {
            if (ins.pushReg <= 7) {
                st.stackDef.push_back((st.regs & bit(static_cast<std::uint8_t>(ins.pushReg))) != 0u);
            } else if (ins.pushReg == 8) {
                // PUSHAD pushes EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI in order.
                for (std::uint8_t r = 0; r < 8u; ++r)
                    st.stackDef.push_back((st.regs & bit(r)) != 0u);
            } else {
                st.stackDef.push_back(true);
            }
        }
        if (ins.popReg >= 0) {
            if (ins.popReg <= 7) {
                if (st.stackDef.empty()) return true;
                const bool slotDef = st.stackDef.back();
                st.stackDef.pop_back();
                const std::uint8_t b = bit(static_cast<std::uint8_t>(ins.popReg));
                if (slotDef) st.regs |= b;
                else st.regs &= static_cast<std::uint8_t>(~b);
            } else if (ins.popReg == 8) {
                if (st.stackDef.size() < 8u) return true;
                for (int r = 7; r >= 0; --r) {
                    const bool slotDef = st.stackDef.back();
                    st.stackDef.pop_back();
                    if (r == 4) continue; // POPAD discards popped ESP
                    const std::uint8_t b = bit(static_cast<std::uint8_t>(r));
                    if (slotDef) st.regs |= b;
                    else st.regs &= static_cast<std::uint8_t>(~b);
                }
            } else {
                // POPFD (9) or POP m32 (10): popped slot is observed immediately (flags/memory).
                if (st.stackDef.empty() || !st.stackDef.back()) return true;
                st.stackDef.pop_back();
            }
        }
        st.regs = static_cast<std::uint8_t>(st.regs | ins.writeMask | kEntryDefined);
        auto propagate = [&](std::size_t next) {
            if (next >= exitIndex) return;
            if (!visited[next]) {
                visited[next] = true;
                stateIn[next] = st;
                worklist.push_back(next);
            } else {
                auto& dst = stateIn[next];
                if (dst.stackDef.size() != st.stackDef.size()) {
                    // Unbalanced stack depth at join — fail closed.
                    dst.regs = 0;
                    worklist.push_back(next);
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
            }
        };
        if (ins.fallsThrough) propagate(cur + 1u);
        if (targetIndices[cur]) propagate(*targetIndices[cur]);
    }
    return false;
}

// Returns true for a pure register-loading fragment like `mov ecx, [ebp+8]`
// (8B 4D 08) that reads EBP-relative frame words into clobbered registers
// without performing any memory store — which can only be relying on UB
// register carryover across LLVM statements.
inline bool isDeadFrameLoadOnly(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return false;
    bool sawFrameLoad = false;
    for (std::size_t i = 0; i < bytes.size();) {
        if (bytes[i] == 0x8Bu && i + 2 < bytes.size() && (bytes[i + 1] & 0xC7u) == 0x45u) {
            sawFrameLoad = true;
            i += 3;
        } else if (bytes[i] == 0x8Bu && i + 1 < bytes.size() && (bytes[i + 1] & 0xC0u) == 0x00u &&
                   (bytes[i + 1] & 7u) != 4u && (bytes[i + 1] & 7u) != 5u) {
            i += 2;
        } else if (bytes[i] == 0x90u) {
            ++i;
        } else {
            return false;
        }
    }
    return sawFrameLoad;
}

enum class NativeFrameMode {
    Trampoline,  // Standard calll 1f wrapper (copies declared args; preserves EAX/EDX/ECX, restores EBX/ESI/EDI/ESP)
    Direct,      // Direct single EBP frame (Easy-ABI tail-jmp thunks, SEH, hidden-arg, private short-ret)
    Unsupported, // Reserved for patterns that cannot safely run in either frame mode -> fail closed
};

// Instruction-boundary scanner checking whether an x86-32 chunk contains a
// ModRM memory access to caller stack arguments (`[ebp + disp8/disp32]` with
// positive disp in [8..0x7F]/[8..0x1000], or `[esp + disp8/disp32]` with
// positive disp in [4..0x7F]/[4..0x1000] when allowEspArgRead is true). Walks
// true instruction boundaries so immediates and multi-byte opcodes (e.g.
// `0F 45 08` cmovne vs `0F B6 45 08` movzx) are never misclassified.
inline bool chunkReadsCallerStackArgs(std::span<const std::uint8_t> c, bool allowEspArgRead) {
    auto consume = [&](std::size_t& pos, std::size_t n) -> bool {
        if (n > c.size() - pos) return false;
        pos += n;
        return true;
    };
    bool hit = false;
    auto checkModRM = [&](std::size_t& pos, bool addr16, std::uint8_t& modrmOut) -> bool {
        if (pos >= c.size()) return false;
        const std::uint8_t modrm = c[pos++];
        modrmOut = modrm;
        const std::uint8_t mod = static_cast<std::uint8_t>(modrm >> 6);
        const std::uint8_t rm = static_cast<std::uint8_t>(modrm & 7u);
        if (mod == 3u) return true;
        if (addr16) {
            if (mod == 0u && rm == 6u) return consume(pos, 2);
            if (mod == 1u) return consume(pos, 1);
            if (mod == 2u) return consume(pos, 2);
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
        if (disp32) return consume(pos, 4);
        return true;
    };

    for (std::size_t pos = 0; pos < c.size() && !hit;) {
        bool op16 = false, addr16 = false;
        while (pos < c.size()) {
            const std::uint8_t p = c[pos];
            if (p == 0xF0u || p == 0xF2u || p == 0xF3u ||
                p == 0x26u || p == 0x2Eu || p == 0x36u || p == 0x3Eu || p == 0x64u || p == 0x65u) ++pos;
            else if (p == 0x66u) { op16 = true; ++pos; }
            else if (p == 0x67u) { addr16 = true; ++pos; }
            else break;
        }
        if (pos >= c.size()) break;
        const std::size_t opSize = op16 ? 2u : 4u;
        const std::size_t addrSize = addr16 ? 2u : 4u;
        const std::uint8_t op = c[pos++];
        std::uint8_t modrm = 0;

        if (op == 0x0Fu) {
            if (pos >= c.size()) break;
            const std::uint8_t op2 = c[pos++];
            if (op2 == 0x38u || op2 == 0x3Au) {
                if (pos >= c.size()) break;
                ++pos; // op3
                if (!checkModRM(pos, addr16, modrm)) break;
                if (op2 == 0x3Au && !consume(pos, 1)) break;
            } else if (op2 >= 0x80u && op2 <= 0x8Fu) {
                if (!consume(pos, opSize)) break;
            } else if (op2 == 0x31u || op2 == 0x77u || op2 == 0xA2u ||
                       op2 == 0xA0u || op2 == 0xA1u || op2 == 0xA8u || op2 == 0xA9u ||
                       (op2 >= 0xC8u && op2 <= 0xCFu)) {
                // no ModRM / no imm
            } else if (op2 == 0x70u || op2 == 0x71u || op2 == 0x72u || op2 == 0x73u ||
                       op2 == 0xA4u || op2 == 0xACu || op2 == 0xBAu || op2 == 0xC2u ||
                       op2 == 0xC4u || op2 == 0xC5u || op2 == 0xC6u) {
                if (!checkModRM(pos, addr16, modrm) || !consume(pos, 1)) break;
            } else {
                // Covers 0F 10..1F, 0F 28..2F, 0F 40..6F, 0F 7E/7F, 0F 90..9F,
                // 0F A3/A5/AB/AD/AF, 0F B0..BF (incl. movzx/movsx), 0F C0/C1/C7, 0F D0..FF
                if (!checkModRM(pos, addr16, modrm)) break;
            }
        } else if (op < 0x40u) {
            const std::uint8_t low = static_cast<std::uint8_t>(op & 7u);
            if (low <= 3u) { if (!checkModRM(pos, addr16, modrm)) break; }
            else if (low == 4u) { if (!consume(pos, 1)) break; }
            else if (low == 5u) { if (!consume(pos, opSize)) break; }
        } else if ((op >= 0x40u && op <= 0x61u) || (op >= 0x90u && op <= 0x9Fu) ||
                   (op >= 0xA4u && op <= 0xA7u) || (op >= 0xAAu && op <= 0xAFu) ||
                   op == 0xC3u || op == 0xC9u || op == 0xCBu || op == 0xCCu || op == 0xCFu ||
                   op == 0xD7u || (op >= 0xF4u && op <= 0xF5u) || (op >= 0xF8u && op <= 0xFDu)) {
            // 1-byte opcodes
        } else if (op == 0x62u || op == 0x63u || (op >= 0x84u && op <= 0x8Fu) ||
                   (op >= 0xD0u && op <= 0xD3u) || (op >= 0xD8u && op <= 0xDFu)) {
            if (!checkModRM(pos, addr16, modrm)) break;
        } else if (op == 0x68u || op == 0xE8u || op == 0xE9u) {
            if (!consume(pos, opSize)) break;
        } else if (op == 0x69u || op == 0x6Bu) {
            if (!checkModRM(pos, addr16, modrm) || !consume(pos, op == 0x69u ? opSize : 1u)) break;
        } else if (op == 0x6Au || (op >= 0x70u && op <= 0x7Fu) || op == 0xA8u ||
                   (op >= 0xB0u && op <= 0xB7u) || op == 0xCDu ||
                   (op >= 0xE0u && op <= 0xE7u) || op == 0xEBu) {
            if (!consume(pos, 1)) break;
        } else if (op == 0x80u || op == 0x82u || op == 0x83u || op == 0xC0u || op == 0xC1u || op == 0xC6u) {
            if (!checkModRM(pos, addr16, modrm) || !consume(pos, 1)) break;
        } else if (op == 0x81u || op == 0xC7u) {
            if (!checkModRM(pos, addr16, modrm) || !consume(pos, opSize)) break;
        } else if (op >= 0xA0u && op <= 0xA3u) {
            if (!consume(pos, addrSize)) break;
        } else if (op == 0xA9u || (op >= 0xB8u && op <= 0xBFu)) {
            if (!consume(pos, opSize)) break;
        } else if (op == 0xC2u || op == 0xCAu) {
            if (!consume(pos, 2)) break;
        } else if (op == 0xC8u) {
            if (!consume(pos, 3)) break;
        } else if (op == 0xF6u || op == 0xF7u) {
            if (!checkModRM(pos, addr16, modrm)) break;
            const std::uint8_t reg = static_cast<std::uint8_t>((modrm >> 3) & 7u);
            if (reg <= 1u && !consume(pos, op == 0xF6u ? 1u : opSize)) break;
        } else if (op == 0xFEu || op == 0xFFu) {
            if (!checkModRM(pos, addr16, modrm)) break;
        } else {
            break;
        }
    }
    return hit;
}

// Classifies whole-function native x86 置入代码 into Trampoline / Direct / Unsupported.
// Under Easy's Win32 x86 register-return ABI (EAX for i32/ptr/float, EDX:EAX for i64/double/DateTime),
// neither Trampoline nor Direct touches x87 st(0), so FP and integer handlers share the same rules:
//  1. Indirect tail-jump thunks (leave/frame-teardown + jmp [eax+off]/jmp reg to an Easy-ABI target)
//     and SEH fs:[0] stack-node installers/uninstallers: Direct.
//  2. Hidden stack arguments (ret imm16 > declared pop): Direct.
//  3. Private class raw helpers (ret imm16 < declared pop, e.g. AddRef/Release): Direct.
//  4. Declared-0-param non-class functions reading caller stack args via leading `leave`
//     or decoded `[ebp+disp8>=8]` / `[esp+disp8]`: Direct.
inline NativeFrameMode classifyNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                                           unsigned declaredPop, bool isClassMethod,
                                           bool isPublic, bool isFpReturn) {
    (void)isFpReturn;
    if (chunks.empty()) return NativeFrameMode::Trampoline;

    auto readU16 = [](const std::vector<std::uint8_t>& c, std::size_t at) -> unsigned {
        return static_cast<unsigned>(c[at]) | (static_cast<unsigned>(c[at + 1]) << 8);
    };
    auto containsPattern = [](const std::vector<std::uint8_t>& c, std::initializer_list<std::uint8_t> pat) -> bool {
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
    };

    const auto& first = chunks.front();
    const auto& last = chunks.back();

    // 1. Tail indirect jump (Easy-ABI target) or fs:[0] SEH.
    auto endsWithTailJmp = [](const std::vector<std::uint8_t>& c, bool& isSeh) -> bool {
        isSeh = false;
        if (c.size() < 2 || c.size() > 128) return false;
        const std::size_t n = c.size();
        const bool jmp2 = c[n - 2] == 0xFFu && (c[n - 1] == 0x20u || c[n - 1] == 0xE0u || c[n - 1] == 0xE1u);
        const bool jmp3 = n >= 3 && c[n - 3] == 0xFFu && (c[n - 2] == 0x60u || c[n - 2] == 0x61u);
        const bool jmp6 = n >= 6 && c[n - 6] == 0xFFu && (c[n - 5] == 0xA0u || c[n - 5] == 0xA1u);
        if (!jmp2 && !jmp3 && !jmp6) return false;
        const std::size_t jmpLen = jmp2 ? 2u : (jmp3 ? 3u : 6u);
        const std::size_t scanFrom = n > jmpLen + 16u ? n - jmpLen - 16u : 0u;
        bool matched = false;
        for (std::size_t i = scanFrom; i + jmpLen <= n; ++i) {
            if (c[i] == 0xC9u) matched = true; // leave before tail jmp
            if (i + 1 < n && c[i] == 0x89u && c[i + 1] == 0xCDu) matched = true; // mov ebp, ecx (k32_* thunk)
            if (i + 2 < n && c[i] == 0x83u && c[i + 1] == 0xC4u) { matched = true; isSeh = true; }
            if (i + 5 < n && c[i] == 0x64u && (c[i + 1] == 0xA3u || c[i + 1] == 0x89u)) { matched = true; isSeh = true; }
        }
        return matched;
    };
    bool lastIsSeh = false;
    if (endsWithTailJmp(last, lastIsSeh)) {
        return NativeFrameMode::Direct;
    }
    for (const auto& c : chunks) {
        bool chunkIsSeh = false;
        if (c.size() <= 128 &&
            (containsPattern(c, {0x64, 0x89, 0x0D, 0x00, 0x00, 0x00, 0x00}) ||
             containsPattern(c, {0x64, 0xA3, 0x00, 0x00, 0x00, 0x00})) &&
            endsWithTailJmp(c, chunkIsSeh))
            return NativeFrameMode::Direct;
    }

    // 2 & 3. Trailing `ret imm16` mismatching declared pop.
    for (const auto& c : chunks) {
        if (c.size() >= 3 && c[c.size() - 3] == 0xC2u) {
            const unsigned imm = readU16(c, c.size() - 2);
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
        const bool hasLeadingLeave = !first.empty() && first[0] == 0xC9u;
        const bool hasProloguePushBsi = first.size() >= 3 &&
            ((first[0] == 0x57u && first[1] == 0x56u && first[2] == 0x53u) ||
             (first[0] == 0x53u && first[1] == 0x56u && first[2] == 0x57u) ||
             (first[0] == 0x56u && first[1] == 0x53u && first[2] == 0x57u));
        const bool allowEspArgRead = hasLeadingLeave || hasProloguePushBsi;
        for (const auto& c : chunks) {
            if (chunkReadsCallerStackArgs(c, allowEspArgRead))
                return NativeFrameMode::Direct;
        }
    }
    return NativeFrameMode::Trampoline;
}

inline bool needsDirectNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                                   unsigned declaredPop, bool isClassMethod,
                                   bool isPublic, bool isFpReturn) {
    return classifyNativeFrame(chunks, declaredPop, isClassMethod, isPublic, isFpReturn) ==
           NativeFrameMode::Direct;
}

} // namespace easyc::codegen::llvm_ir::x86
