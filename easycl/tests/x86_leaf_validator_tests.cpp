// x86-32 叶子置入代码校验器单元测试与确定性随机字节流压力测试

#include "llvm/x86_leaf_validator.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

using u8 = std::uint8_t;
using u64 = std::uint64_t;
namespace x86 = easyc::codegen::llvm_ir::x86;

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';       \
        }                                                                    \
    } while (false)

struct SplitMix64 {
    u64 state;
    explicit SplitMix64(u64 seed) : state(seed) {}
    u64 next() {
        u64 z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    u8 nextByte() { return static_cast<u8>(next() & 0xFFu); }
};

// 1. 合法整数叶子片段、特权/控制流退出指令、直接改写 ESP 与非法 LOCK 拦截
void TestValidAndForbiddenLeafOps() {
    const std::vector<std::vector<u8>> valid = {
        {0x90},                                           // nop
        {0x31, 0xC0},                                     // xor eax, eax
        {0x01, 0xD8},                                     // add eax, ebx
        {0x29, 0xCA},                                     // sub edx, ecx
        {0x83, 0xC0, 0x05},                               // add eax, 5
        {0x81, 0xC1, 0x78, 0x56, 0x34, 0x12},             // add ecx, 0x12345678
        {0x80, 0xC4, 0x01},                               // add ah, 1 (byte reg 4 = AH, not ESP)
        {0x69, 0xC1, 0x03, 0x00, 0x00, 0x00},             // imul eax, ecx, 3
        {0x6B, 0xC1, 0x07},                               // imul eax, ecx, 7
        {0x0F, 0xAF, 0xC1},                               // imul eax, ecx
        {0x0F, 0x1F, 0x40, 0x00},                         // multi-byte nop
        {0x0F, 0x31},                                     // rdtsc
        {0x0F, 0xA2},                                     // cpuid
        {0x0F, 0x44, 0xC1},                               // cmove eax, ecx
        {0x0F, 0x94, 0xC0},                               // sete al
        {0x0F, 0xA3, 0xC8},                               // bt eax, ecx
        {0x0F, 0xA4, 0xC8, 0x04},                         // shld eax, ecx, 4
        {0x0F, 0xA5, 0xC8},                               // shld eax, ecx, cl
        {0x0F, 0xAB, 0xC8},                               // bts eax, ecx
        {0x0F, 0xB6, 0x45, 0x08},                         // movzx eax, byte ptr [ebp+8]
        {0x0F, 0xBF, 0x45, 0x08},                         // movsx eax, word ptr [ebp+8]
        {0x0F, 0xBC, 0xC1},                               // bsf eax, ecx
        {0x0F, 0xBD, 0xC1},                               // bsr eax, ecx
        {0x0F, 0xBA, 0xE0, 0x03},                         // bt eax, 3
        {0x0F, 0xBA, 0xE8, 0x03},                         // bts eax, 3
        {0x0F, 0xC8},                                     // bswap eax
        {0xF0, 0x0F, 0xB1, 0x4D, 0xFC},                   // lock cmpxchg [ebp-4], ecx
        {0xF0, 0x0F, 0xC1, 0x45, 0xFC},                   // lock xadd [ebp-4], eax
        {0xF0, 0x0F, 0xC7, 0x4D, 0xF8},                   // lock cmpxchg8b [ebp-8]
        {0xF0, 0x83, 0x45, 0xFC, 0x01},                   // lock add dword ptr [ebp-4], 1
        {0xF0, 0xFF, 0x45, 0xFC},                         // lock inc dword ptr [ebp-4]
        {0xF0, 0xF7, 0x55, 0xFC},                         // lock not dword ptr [ebp-4]
        {0xF0, 0x87, 0x45, 0xFC},                         // lock xchg [ebp-4], eax
        {0xF3, 0xA4},                                     // rep movsb
        {0xF2, 0xAE},                                     // repne scasb
        {0x98, 0x99, 0x9F, 0x9E},                         // cwde; cdq; lahf; sahf
        {0xF5, 0xF8, 0xF9, 0xFC, 0xFD},                   // cmc; clc; stc; cld; std
        {0xD7},                                           // xlatb
        {0x27, 0x2F, 0x37, 0x3F},                         // daa; das; aaa; aas
        {0x60, 0x61},                                     // pushad; popad
        {0x9C, 0x9D},                                     // pushfd; popfd
        {0x6A, 0x00, 0x8F, 0x45, 0xFC},                   // push 0; pop dword ptr [ebp-4]
        {0x68, 0x01, 0x02, 0x03, 0x04, 0x58},             // push imm32; pop eax
        {0xFF, 0x75, 0x08, 0x58},                         // push dword ptr [ebp+8]; pop eax
        {0x67, 0x8B, 0x06, 0x34, 0x12},                   // addr16 mov eax, [0x1234]
        {0x67, 0x8B, 0x46, 0x04},                         // addr16 mov eax, [bp+4]
        {0x67, 0x8B, 0x86, 0x04, 0x00},                   // addr16 mov eax, [bp+0x0004]
    };
    for (const auto& frag : valid) {
        CHECK(x86::isSafeLeafFragment(frag));
    }

    const std::vector<std::vector<u8>> forbidden = {
        {},                                               // empty
        // Privileged / control-flow exit / system / FPU / segment ops
        {0xC3},                                           // ret
        {0xC2, 0x04, 0x00},                               // ret 4
        {0xCB},                                           // retf
        {0xCA, 0x04, 0x00},                               // retf 4
        {0xCF},                                           // iret
        {0xC9},                                           // leave
        {0xC8, 0x08, 0x00, 0x00},                         // enter 8, 0
        {0xE8, 0x00, 0x00, 0x00, 0x00},                   // call rel32
        {0xFF, 0xD0},                                     // call eax
        {0xFF, 0x18},                                     // call far [eax]
        {0xFF, 0xE0},                                     // jmp eax
        {0xFF, 0x28},                                     // jmp far [eax]
        {0xFF, 0xF8},                                     // FF /7 undefined
        {0xEA, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00},       // jmp far ptr16:32
        {0xCC},                                           // int3
        {0xCD, 0x80},                                     // int 0x80
        {0xCE},                                           // into
        {0xF4},                                           // hlt
        {0xFA},                                           // cli
        {0xFB},                                           // sti
        {0xE4, 0x60},                                     // in al, 0x60
        {0xE6, 0x60},                                     // out 0x60, al
        {0xEC},                                           // in al, dx
        {0xEE},                                           // out dx, al
        {0x06}, {0x07}, {0x0E}, {0x16}, {0x17}, {0x1E}, {0x1F}, // push/pop seg
        {0x8E, 0xD8},                                     // mov ds, ax
        {0xD9, 0xE0},                                     // fchs (x87 FPU)
        {0x0F, 0x01, 0xD0},                               // xgetbv / priv 0F
        {0x0F, 0x20, 0xC0},                               // mov eax, cr0
        {0x0F, 0x30},                                     // wrmsr
        {0x0F, 0x32},                                     // rdmsr
        {0x0F, 0x34},                                     // sysenter
        {0x0F, 0x05},                                     // syscall
        {0xF3, 0x0F, 0x10, 0x00},                         // F3 0F SSE movss
        {0xF2, 0x0F, 0x10, 0x00},                         // F2 0F SSE movsd
        {0x66, 0x0F, 0x31},                               // 66 rdtsc
        {0x66, 0x0F, 0xC7, 0x4D, 0xF8},                   // 66 cmpxchg8b
        {0x0F, 0xC7, 0xC8},                               // cmpxchg8b reg (mod==3)
        {0x0F, 0xC7, 0x75, 0xF8},                         // 0F C7 /6 (not /1)
        {0x0F, 0xBA, 0xC0, 0x01},                         // 0F BA /0 (< 4)
        {0xC0, 0xF0, 0x01},                               // C0 /6 invalid shift
        {0xC1, 0xF0, 0x01},                               // C1 /6 invalid shift
        {0xD0, 0xF0},                                     // D0 /6 invalid shift
        {0xD1, 0xF0},                                     // D1 /6 invalid shift
        {0xC6, 0xC8, 0x01},                               // C6 /1 invalid
        {0xC7, 0xC8, 0x01, 0x00, 0x00, 0x00},             // C7 /1 invalid
        {0xFE, 0xD0},                                     // FE /2 invalid
        {0x8F, 0x4D, 0xFC},                               // 8F /1 invalid
        // Invalid LOCK prefix usage
        {0xF0, 0x90},                                     // lock nop
        {0xF0, 0x01, 0xC0},                               // lock add reg, reg (mod==3)
        {0xF0, 0x39, 0x45, 0xFC},                         // lock cmp [ebp-4], eax
        {0xF0, 0x89, 0x45, 0xFC},                         // lock mov [ebp-4], eax
        {0xF0, 0x83, 0x7D, 0xFC, 0x00},                   // lock cmp [ebp-4], 0 (reg==7)
        {0xF0, 0x0F, 0xBA, 0x65, 0xFC, 0x01},             // lock bt [ebp-4], 1 (reg==4)
        // Direct ESP modification across encodings
        {0x44}, {0x4C},                                   // inc/dec esp
        {0x5C},                                           // pop esp
        {0x94},                                           // xchg eax, esp
        {0xBC, 0x00, 0x00, 0x00, 0x00},                   // mov esp, imm32
        {0x89, 0xC4},                                     // mov esp, eax
        {0x8B, 0xE0},                                     // mov esp, eax
        {0x8D, 0x65, 0x00},                               // lea esp, [ebp]
        {0x83, 0xEC, 0x10},                               // sub esp, 16
        {0x81, 0xEC, 0x10, 0x00, 0x00, 0x00},             // sub esp, 16
        {0x87, 0xE0},                                     // xchg esp, eax
        {0x8F, 0xC4},                                     // pop esp (8F /0)
        {0xC1, 0xE4, 0x01},                               // shl esp, 1
        {0xD1, 0xE4},                                     // shl esp, 1
        {0xC7, 0xC4, 0x00, 0x00, 0x00, 0x00},             // mov esp, 0
        {0xF7, 0xDC},                                     // neg esp
        {0xFF, 0xC4},                                     // inc esp
        {0x69, 0xE0, 0x02, 0x00, 0x00, 0x00},             // imul esp, eax, 2
        {0x6B, 0xE0, 0x02},                               // imul esp, eax, 2
        {0x0F, 0x44, 0xE0},                               // cmove esp, eax
        {0x0F, 0xAF, 0xE0},                               // imul esp, eax
        {0x0F, 0xB6, 0xE0},                               // movzx esp, al
        {0x0F, 0xCC},                                     // bswap esp
        {0x0F, 0xA4, 0xC4, 0x01},                         // shld esp, eax, 1
        {0x0F, 0xA5, 0xC4},                               // shld esp, eax, cl
        {0x0F, 0xAB, 0xC4},                               // bts esp, eax
        {0x0F, 0xB1, 0xC4},                               // cmpxchg esp, eax
        {0x0F, 0xBA, 0xEC, 0x01},                         // bts esp, 1
        {0x0F, 0xC1, 0xE0},                               // xadd eax, esp
        {0x0F, 0xC1, 0xC4},                               // xadd esp, eax
    };
    for (const auto& frag : forbidden) {
        CHECK(!x86::isSafeLeafFragment(frag));
    }
}

// 2. 指令截断、前缀链超长（>15 字节）、16 位操作数跳转拦截、SIB/addr16 边界
void TestTruncationAndPrefixChains() {
    // 任意合法多字节指令的所有真前缀（截断）都必须被拒绝
    const std::vector<std::vector<u8>> multiByteValid = {
        {0x8B, 0x45, 0x08},                               // mov eax, [ebp+8]
        {0x8B, 0x85, 0x08, 0x00, 0x00, 0x00},             // mov eax, [ebp+disp32]
        {0x8B, 0x44, 0x24, 0x04},                         // mov eax, [esp+4]
        {0x8B, 0x84, 0x85, 0x10, 0x00, 0x00, 0x00},       // mov eax, [ebp+eax*4+disp32]
        {0x8B, 0x04, 0x25, 0x00, 0x10, 0x40, 0x00},       // mov eax, [disp32] via SIB
        {0xC7, 0x45, 0xFC, 0x01, 0x02, 0x03, 0x04},       // mov dword ptr [ebp-4], imm32
        {0x0F, 0xB6, 0x45, 0x08},                         // movzx eax, byte ptr [ebp+8]
        {0x0F, 0xA4, 0x45, 0xFC, 0x04},                   // shld [ebp-4], eax, 4
        {0x0F, 0x84, 0x00, 0x00, 0x00, 0x00},             // je +0 (to exit)
        {0xE9, 0x00, 0x00, 0x00, 0x00},                   // jmp +0 (to exit)
        {0x67, 0x8B, 0x06, 0x34, 0x12},                   // addr16 disp16
        {0x67, 0x8B, 0x86, 0x34, 0x12},                   // addr16 mod=2 disp16
        {0xA1, 0x00, 0x10, 0x40, 0x00},                   // mov eax, moffs32
        {0x67, 0xA1, 0x34, 0x12},                         // mov eax, moffs16
        {0xB8, 0x01, 0x02, 0x03, 0x04},                   // mov eax, imm32
        {0x66, 0xB8, 0x01, 0x02},                         // mov ax, imm16
    };
    for (const auto& inst : multiByteValid) {
        CHECK(x86::isSafeLeafFragment(inst));
        for (std::size_t cut = 1; cut < inst.size(); ++cut) {
            const std::span<const u8> prefix(inst.data(), cut);
            CHECK(!x86::isSafeLeafFragment(prefix));
            CHECK(x86::readsUndefinedEntryRegister(prefix));
        }
    }

    // 孤立前缀 / 纯前缀链必须被拒绝
    for (u8 p : {u8{0x26}, u8{0x2E}, u8{0x36}, u8{0x3E}, u8{0x64}, u8{0x65},
                 u8{0x66}, u8{0x67}, u8{0xF0}, u8{0xF2}, u8{0xF3}}) {
        const std::vector<u8> single{p};
        CHECK(!x86::isSafeLeafFragment(single));
        CHECK(x86::readsUndefinedEntryRegister(single));
    }

    // 15 字节指令上限边界：14 个前缀 + 1 字节 NOP (总 15B) 合法；15 个前缀 + NOP (总 16B) 拒绝
    std::vector<u8> maxLen(14, 0x2Eu);
    maxLen.push_back(0x90u);
    CHECK(maxLen.size() == 15u);
    CHECK(x86::isSafeLeafFragment(maxLen));

    std::vector<u8> overLen(15, 0x2Eu);
    overLen.push_back(0x90u);
    CHECK(overLen.size() == 16u);
    CHECK(!x86::isSafeLeafFragment(overLen));

    // 16 位跳转前缀拦截
    const std::vector<std::vector<u8>> op16Branches = {
        {0x66, 0x74, 0x00},
        {0x66, 0xEB, 0x00},
        {0x66, 0xE9, 0x00, 0x00},
        {0x66, 0xE2, 0x00},
        {0x66, 0x0F, 0x84, 0x00, 0x00, 0x00, 0x00},
    };
    for (const auto& b : op16Branches) {
        CHECK(!x86::isSafeLeafFragment(b));
    }
}

// 3. 跳转边界（负偏移/越界/跳入指令中间/出口边界）与栈平衡（含 CFG 汇聚与 2-cycle 环）
void TestJumpBoundariesAndStackBalance() {
    // 合法内部循环与跳至末尾（target == bytes.size()）
    CHECK(x86::isSafeLeafFragment(std::vector<u8>{0xEB, 0x00}));                         // jmp +0 -> exit
    CHECK(x86::isSafeLeafFragment(std::vector<u8>{0x74, 0x01, 0x90}));                   // je +1 -> exit
    CHECK(x86::isSafeLeafFragment(std::vector<u8>{0x0F, 0x85, 0x01, 0x00, 0x00, 0x00, 0x90})); // jne +1 -> exit
    CHECK(x86::isSafeLeafFragment(std::vector<u8>{0xE2, 0xFE}));                         // loop self
    CHECK(x86::isSafeLeafFragment(std::vector<u8>{0x50, 0x74, 0x01, 0x90, 0x58}));       // push; je +1; nop; pop

    // 越界跳转 / 负偏移 / 跳入指令中部
    const std::vector<std::vector<u8>> badJumps = {
        {0xEB, 0x01},                                     // target = 3 > 2
        {0xEB, 0xFD},                                     // target = -1 < 0
        {0x74, 0x05, 0x90},                               // target = 7 > 3
        {0xE9, 0xFF, 0xFF, 0xFF, 0x7F},                   // rel32 huge positive
        {0xE9, 0x00, 0x00, 0x00, 0x80},                   // rel32 INT32_MIN
        {0x89, 0xC8, 0xEB, 0xFD},                         // lands at offset 1 (middle of 89 C8)
        {0x0F, 0x84, 0x02, 0x00, 0x00, 0x00, 0x90},       // target = 8 > 7
    };
    for (const auto& j : badJumps) {
        CHECK(!x86::isSafeLeafFragment(j));
        CHECK(x86::readsUndefinedEntryRegister(j));
    }

    // 栈失衡：退出深度非 0 / 栈下溢 / 循环栈增长 / 汇聚深度不一致 / 16-32 混用
    const std::vector<std::vector<u8>> badStack = {
        {0x50},                                           // push eax (exit depth 4)
        {0x58},                                           // pop eax (underflow)
        {0x50, 0x50, 0x58},                               // exit depth 4
        {0x50, 0xEB, 0xFD},                               // push eax; jmp 0 (growing loop)
        {0x74, 0x01, 0x50, 0x58},                         // je +1 (depth 0 -> pop underflow)
        {0x50, 0x74, 0x01, 0x58},                         // je +1 -> exit with depth 4
        {0x74, 0x02, 0x6A, 0x00, 0x90},                   // diamond join depth 0 vs 4
        {0x66, 0x50, 0x58},                               // push ax (+2); pop eax (-4 -> underflow)
        {0x60, 0x58},                                     // pushad (+32); pop eax (-4 -> exit 28)
        {0x9C},                                           // pushfd without popfd
    };
    for (const auto& s : badStack) {
        CHECK(!x86::isSafeLeafFragment(s));
    }

    // 2-cycle 不平衡栈 CFG 直接传入 readsUndefinedEntryRegister：必须立刻 fail-closed 返回 true，绝不死循环！
    // 0: 74 04 (je 6)
    // 2: EB 00 (jmp 4)
    // 4: EB FC (jmp 2)
    // 6: 6A 00 (push 0)
    // 8: EB FA (jmp 4)
    const std::vector<u8> twoCycleUnbalanced = {
        0x74, 0x04,
        0xEB, 0x00,
        0xEB, 0xFC,
        0x6A, 0x00,
        0xEB, 0xFA,
    };
    CHECK(!x86::isSafeLeafFragment(twoCycleUnbalanced));
    CHECK(x86::readsUndefinedEntryRegister(twoCycleUnbalanced));
}

// 4. EBP 影子帧写追踪（对齐/跨槽位/8字节/SIB/addr16/只读/直接写 EBP）
void TestEbpShadowWrites() {
    auto checkWrites = [](const std::vector<u8>& code, bool expectUnknown, std::vector<int> expectOffsets) {
        x86::EbpWriteSummary sum{};
        CHECK(x86::isSafeLeafFragment(code, &sum));
        CHECK(sum.unknown == expectUnknown);
        if (!expectUnknown) CHECK(sum.offsets == expectOffsets);
    };

    // 简单 EBP+disp8 / disp32 写
    checkWrites({0x89, 0x45, 0xFC}, false, {-4});                            // mov [ebp-4], eax
    checkWrites({0x89, 0x45, 0x08}, false, {8});                             // mov [ebp+8], eax
    checkWrites({0x89, 0x85, 0x00, 0x01, 0x00, 0x00}, false, {256});         // mov [ebp+256], eax
    checkWrites({0x89, 0x44, 0x25, 0xFC}, false, {-4});                      // SIB [ebp+none-4]

    // 字节写、非对齐跨 4 字节槽位写、8 字节 CMPXCHG8B
    checkWrites({0x88, 0x45, 0xFF}, false, {-4});                            // mov byte [ebp-1], al -> floor4(-1)=-4
    checkWrites({0x89, 0x45, 0x02}, false, {0, 4});                          // mov dword [ebp+2], eax -> slots 0, 4
    checkWrites({0x89, 0x45, 0xFA}, false, {-8, -4});                        // mov dword [ebp-6], eax -> slots -8, -4
    checkWrites({0x66, 0x89, 0x45, 0xFE}, false, {-4});                      // mov word [ebp-2], ax -> slot -4
    checkWrites({0x66, 0x89, 0x45, 0xFF}, false, {-4, 0});                   // mov word [ebp-1], ax -> slots -4, 0
    checkWrites({0x0F, 0xC7, 0x4D, 0xF8}, false, {-8, -4});                  // cmpxchg8b [ebp-8] -> slots -8, -4
    checkWrites({0x0F, 0x94, 0x45, 0xFC}, false, {-4});                      // sete byte [ebp-4]

    // 只读 EBP 帧不产生写记录
    checkWrites({0x8B, 0x45, 0x08, 0x39, 0x45, 0x0C, 0x85, 0x45, 0xFC}, false, {});

    // 复杂寻址（带索引的 SIB / 16 位 [bp+disp]）或修改/暴露 EBP 必须标记 unknown=true
    checkWrites({0x89, 0x44, 0x85, 0xFC}, true, {});                         // mov [ebp+eax*4-4], eax
    checkWrites({0x67, 0x89, 0x46, 0xFC}, true, {});                         // addr16 mov [bp-4], eax
    checkWrites({0x8D, 0x45, 0xFC}, true, {});                               // lea eax, [ebp-4]
    checkWrites({0x55, 0x5D}, true, {});                                     // push ebp; pop ebp
    checkWrites({0x60, 0x61}, true, {});                                     // pushad; popad
    checkWrites({0x89, 0xC5}, true, {});                                     // mov ebp, eax
    checkWrites({0x8B, 0xE8}, true, {});                                     // mov ebp, eax
    checkWrites({0x95}, true, {});                                           // xchg eax, ebp
    checkWrites({0x45}, true, {});                                           // inc ebp
    checkWrites({0xBD, 0x00, 0x00, 0x00, 0x00}, true, {});                   // mov ebp, 0
    checkWrites({0x0F, 0xCD}, true, {});                                     // bswap ebp
    checkWrites({0x0F, 0x44, 0xE8}, true, {});                               // cmove ebp, eax
    checkWrites({0x89, 0x6D, 0xFC}, true, {});                               // mov [ebp-4], ebp (reg==5)
}

// 5. 入口寄存器活跃性数据流（部分写/分支交集/栈偷渡/隐式读）与栈帧模式分类
void TestLivenessAndFrameClassification() {
    // 读未定义寄存器 -> true
    const std::vector<std::vector<u8>> undefCases = {
        {0x89, 0x45, 0xFC},                                     // mov [ebp-4], eax
        {0xB0, 0x01, 0x89, 0x45, 0xFC},                         // mov al, 1 (partial); mov [ebp-4], eax
        {0x66, 0xB8, 0x01, 0x00, 0x89, 0x45, 0xFC},             // mov ax, 1 (partial); mov [ebp-4], eax
        {0x31, 0xC0, 0x74, 0x02, 0x31, 0xC9, 0x89, 0x4D, 0xFC}, // ecx defined only on fallthrough, read at join
        {0x51, 0x58, 0x89, 0x45, 0xFC},                         // push ecx; pop eax; store eax
        {0x51, 0x8B, 0x04, 0x24, 0x59},                         // push ecx; mov eax, [esp]; pop ecx
        {0x51, 0x9D},                                           // push ecx; popfd
        {0x51, 0x8F, 0x45, 0xFC},                               // push ecx; pop [ebp-4]
        {0x31, 0xC0, 0x0F, 0xA2},                               // cpuid without ecx defined
        {0x99},                                                 // cdq reads eax
        {0xD7},                                                 // xlatb reads eax, ebx
        {0xE2, 0xFE},                                           // loop reads ecx
        {0x31, 0xC0, 0xF7, 0xF1},                               // div ecx (reads eax, edx, ecx)
        {0x8B, 0x75, 0x08, 0x8B, 0x4D, 0x0C, 0xF3, 0xAD, 0x89, 0x45, 0xFC}, // rep lodsd may skip on ecx==0
    };
    for (const auto& c : undefCases) {
        CHECK(x86::readsUndefinedEntryRegister(c));
    }

    // 所有读前均已完整定义 -> false
    const std::vector<std::vector<u8>> definedCases = {
        {},                                                     // empty -> false
        {0x31, 0xC0, 0x89, 0x45, 0xFC},                         // xor eax, eax; mov [ebp-4], eax
        {0x29, 0xC9, 0x89, 0x4D, 0xFC},                         // sub ecx, ecx; mov [ebp-4], ecx
        {0x0F, 0x31, 0x89, 0x45, 0xFC, 0x89, 0x55, 0xF8},       // rdtsc defines eax, edx
        {0x31, 0xC0, 0x99, 0x89, 0x55, 0xFC},                   // xor eax, eax; cdq; store edx
        {0x31, 0xC0, 0x31, 0xC9, 0x0F, 0xA2, 0x89, 0x5D, 0xFC}, // cpuid defines eax/ebx/ecx/edx
        {0x53, 0x56, 0x57, 0x8B, 0x75, 0x08, 0x8B, 0x7D, 0x0C, 0x8B, 0x4D, 0x10, 0xF3, 0xA4, 0x5F, 0x5E, 0x5B},
        {0x60, 0x31, 0xC0, 0x61},                               // pushad; xor eax, eax; popad
        {0x6A, 0x2A, 0x58, 0x89, 0x45, 0xFC},                   // push 42; pop eax; store eax
        {0x8B, 0x45, 0x08, 0x85, 0xC0, 0x74, 0x04, 0x31, 0xC9, 0xEB, 0x02, 0x29, 0xC9, 0x89, 0x4D, 0xFC}, // both branches def ecx
    };
    for (const auto& c : definedCases) {
        CHECK(!x86::readsUndefinedEntryRegister(c));
    }

    // isDeadFrameLoadOnly
    CHECK(!x86::isDeadFrameLoadOnly({}));
    CHECK(x86::isDeadFrameLoadOnly(std::vector<u8>{0x8B, 0x4D, 0x08}));
    CHECK(x86::isDeadFrameLoadOnly(std::vector<u8>{0x90, 0x8B, 0x45, 0x08, 0x8B, 0x00, 0x90}));
    CHECK(!x86::isDeadFrameLoadOnly(std::vector<u8>{0x90, 0x90}));
    CHECK(!x86::isDeadFrameLoadOnly(std::vector<u8>{0x8B, 0x45, 0x08, 0x89, 0x45, 0xFC}));

    // chunkReadsCallerStackArgs + classifyNativeFrame + needsDirectNativeFrame
    CHECK(x86::chunkReadsCallerStackArgs(std::vector<u8>{0x8B, 0x45, 0x08}, false));
    CHECK(!x86::chunkReadsCallerStackArgs(std::vector<u8>{0x8B, 0x45, 0xFC}, false)); // negative disp8
    CHECK(x86::chunkReadsCallerStackArgs(std::vector<u8>{0x8B, 0x85, 0x08, 0x00, 0x00, 0x00}, false));
    CHECK(!x86::chunkReadsCallerStackArgs(std::vector<u8>{0x8B, 0x44, 0x24, 0x04}, false));
    CHECK(x86::chunkReadsCallerStackArgs(std::vector<u8>{0x8B, 0x44, 0x24, 0x04}, true));
    CHECK(!x86::chunkReadsCallerStackArgs(std::vector<u8>{0xB8, 0x8B, 0x45, 0x08, 0x00}, false)); // inside imm32

    CHECK(x86::classifyNativeFrame({}, 0, false, true, false) == x86::NativeFrameMode::Trampoline);
    CHECK(!x86::needsDirectNativeFrame({{0x31, 0xC0, 0xC3}}, 0, false, true, false));
    CHECK(x86::needsDirectNativeFrame({{0xC9, 0xFF, 0x60, 0x04}}, 8, false, false, false)); // leave + tail jmp
    CHECK(x86::needsDirectNativeFrame({{0x8B, 0x45, 0x08, 0xC2, 0x08, 0x00}}, 4, false, true, false)); // hidden arg ret 8 > 4
    CHECK(x86::needsDirectNativeFrame({{0x31, 0xC0, 0xC2, 0x04, 0x00}}, 8, true, false, false)); // private class ret 4 < 8
    CHECK(!x86::needsDirectNativeFrame({{0x31, 0xC0, 0xC2, 0x04, 0x00}}, 8, true, true, false)); // public class stays trampoline
    CHECK(x86::needsDirectNativeFrame({{0x57, 0x56, 0x53, 0x8B, 0x44, 0x24, 0x10, 0x5B, 0x5E, 0x5F, 0xC3}}, 0, false, true, false));
}

// 6. 确定性伪随机字节流压力测试（全均匀随机 + 高密度 x86 偏置字节流）
void TestDeterministicRandomByteStreamStress() {
    SplitMix64 rng(0x20270101CAFEBABEull);
    std::vector<u8> buf;
    buf.reserve(96);

    std::size_t safeUniformCount = 0;
    std::size_t safeBiasedCount = 0;
    std::size_t undefBiasedCount = 0;

    auto verifyInvariants = [&](const std::vector<u8>& bytes, std::size_t& safeCounter, std::size_t* undefCounter) {
        x86::EbpWriteSummary sum1{};
        const bool safe1 = x86::isSafeLeafFragment(bytes, &sum1);
        const bool safe2 = x86::isSafeLeafFragment(bytes, nullptr);
        CHECK(safe1 == safe2);

        x86::EbpWriteSummary sum2{};
        const bool safe3 = x86::isSafeLeafFragment(bytes, &sum2);
        CHECK(safe1 == safe3 && sum1.unknown == sum2.unknown && sum1.offsets == sum2.offsets);

        if (safe1) {
            ++safeCounter;
            if (!sum1.unknown) {
                for (int off : sum1.offsets) {
                    CHECK((off & 3) == 0);
                }
            }
        }

        const bool undef1 = x86::readsUndefinedEntryRegister(bytes);
        const bool undef2 = x86::readsUndefinedEntryRegister(bytes);
        CHECK(undef1 == undef2);
        if (undefCounter && undef1) ++(*undefCounter);

        const bool dead1 = x86::isDeadFrameLoadOnly(bytes);
        const bool dead2 = x86::isDeadFrameLoadOnly(bytes);
        CHECK(dead1 == dead2);

        (void)x86::chunkReadsCallerStackArgs(bytes, false);
        (void)x86::chunkReadsCallerStackArgs(bytes, true);
        (void)x86::classifyNativeFrame({bytes}, 0, false, true, false);
    };

    // (a) 20,000 条全均匀随机字节流（长度 0..64）
    for (int iter = 0; iter < 20000; ++iter) {
        const std::size_t len = static_cast<std::size_t>(rng.next() % 65ull);
        buf.resize(len);
        for (std::size_t i = 0; i < len; ++i) buf[i] = rng.nextByte();
        verifyInvariants(buf, safeUniformCount, nullptr);
    }

    // (b) 10,000 条面向 x86 关键操作码/前缀/分支/栈/EBP 寻址的高密度偏置字节流（长度 1..64）
    static constexpr u8 kHotAlphabet[] = {
        0x00, 0x01, 0x04, 0x08, 0x0F, 0x1F, 0x24, 0x25, 0x26, 0x29, 0x2E, 0x31,
        0x39, 0x40, 0x44, 0x45, 0x4C, 0x4D, 0x50, 0x51, 0x55, 0x58, 0x5C, 0x5D,
        0x60, 0x61, 0x64, 0x66, 0x67, 0x68, 0x6A, 0x74, 0x75, 0x80, 0x81, 0x83,
        0x84, 0x85, 0x87, 0x88, 0x89, 0x8B, 0x8D, 0x8F, 0x90, 0x94, 0x95, 0x9C,
        0x9D, 0xA2, 0xA4, 0xAD, 0xB0, 0xB6, 0xB8, 0xBC, 0xBD, 0xC0, 0xC1, 0xC2,
        0xC3, 0xC6, 0xC7, 0xC8, 0xC9, 0xCC, 0xD0, 0xD1, 0xE2, 0xE8, 0xE9, 0xEB,
        0xF0, 0xF2, 0xF3, 0xF6, 0xF7, 0xFA, 0xFC, 0xFD, 0xFE, 0xFF,
    };
    for (int iter = 0; iter < 10000; ++iter) {
        const std::size_t len = 1u + static_cast<std::size_t>(rng.next() % 64ull);
        buf.resize(len);
        for (std::size_t i = 0; i < len; ++i) {
            if ((rng.next() & 7ull) == 0ull)
                buf[i] = rng.nextByte();
            else
                buf[i] = kHotAlphabet[rng.next() % std::size(kHotAlphabet)];
        }
        verifyInvariants(buf, safeBiasedCount, &undefBiasedCount);
    }

    // 压力语料应实际命中合法片段与未定义读分支（确保覆盖度非空）
    CHECK(safeUniformCount > 0u);
    CHECK(safeBiasedCount > 0u);
    CHECK(undefBiasedCount > 0u);
}

}  // namespace

int main() {
    TestValidAndForbiddenLeafOps();
    TestTruncationAndPrefixChains();
    TestJumpBoundariesAndStackBalance();
    TestEbpShadowWrites();
    TestLivenessAndFrameClassification();
    TestDeterministicRandomByteStreamStress();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": "
              << (g_checks - g_failures) << '/' << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
