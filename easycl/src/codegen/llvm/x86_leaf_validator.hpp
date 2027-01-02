#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace easyc::codegen::llvm_ir::x86 {

struct EbpWriteSummary {
    std::vector<int> offsets;
    bool unknown = false;
};

enum class NativeFrameMode {
    Trampoline,  // Standard calll 1f wrapper (copies declared args; preserves EAX/EDX/ECX, restores EBX/ESI/EDI/ESP)
    Direct,      // Direct single EBP frame (Easy-ABI tail-jmp thunks, SEH, hidden-arg, private short-ret)
    Unsupported, // Reserved for patterns that cannot safely run in either frame mode -> fail closed
};

// x86-32 叶子置入代码校验器（影子 EBP 帧路径）：
// 仅放行整数指令且禁止控制流退出/特权指令/直接改 ESP/越界跳转/栈失衡，未知指令一律保守拒绝。
bool isSafeLeafFragment(std::span<const std::uint8_t> bytes,
                        EbpWriteSummary* ebpWrites = nullptr);

// Conservative entry-register liveness check for leaf fragments wrapped in
// sourceFragmentShadow(). At fragment entry, only ESP (reg 4) and EBP (reg 5)
// hold defined values; EAX/ECX/EDX/EBX/ESI/EDI hold arbitrary LLVM state.
// Returns true if any reachable instruction may read a GPR before defining it
// (e.g. fastcall `mov [ebp-4], ecx` = 89 4D FC), so the caller fails closed.
bool readsUndefinedEntryRegister(std::span<const std::uint8_t> bytes);

// Returns true for a pure register-loading fragment like `mov ecx, [ebp+8]`
// (8B 4D 08) that reads EBP-relative frame words into clobbered registers
// without performing any memory store — which can only be relying on UB
// register carryover across LLVM statements.
bool isDeadFrameLoadOnly(std::span<const std::uint8_t> bytes);

// Instruction-boundary scanner checking whether an x86-32 chunk contains a
// ModRM memory access to caller stack arguments (`[ebp + disp8/disp32]` with
// positive disp in [8..0x7F]/[8..0x1000], or `[esp + disp8/disp32]` with
// positive disp in [4..0x7F]/[4..0x1000] when allowEspArgRead is true). Walks
// true instruction boundaries so immediates and multi-byte opcodes (e.g.
// `0F 45 08` cmovne vs `0F B6 45 08` movzx) are never misclassified.
bool chunkReadsCallerStackArgs(std::span<const std::uint8_t> c, bool allowEspArgRead);

// Classifies whole-function native x86 置入代码 into Trampoline / Direct / Unsupported.
NativeFrameMode classifyNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                                    unsigned declaredPop, bool isClassMethod,
                                    bool isPublic, bool isFpReturn);

bool needsDirectNativeFrame(const std::vector<std::vector<std::uint8_t>>& chunks,
                            unsigned declaredPop, bool isClassMethod,
                            bool isPublic, bool isFpReturn);

} // namespace easyc::codegen::llvm_ir::x86
