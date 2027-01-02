// 代码生成回归测试：x86 置入代码校验器、影子帧/MOV-only、整函数汇编、浮点寄存器返回 ABI 与混合原生栈帧。

#include "codegen_test_helpers.hpp"

namespace easyc::tests::codegen {

// x86 叶子置入代码校验器（合法指令放行，改 ESP/非平衡栈/跳转出界/特权/16 位跳转拦截）
void TestX86LeafValidator() {
    using easyc::codegen::llvm_ir::x86::isSafeLeafFragment;
    const std::vector<std::vector<u8>> valid = {
        {0x31, 0xC9}, {0x85, 0xC9}, {0x89, 0xC8}, {0x89, 0xC2}, {0x89, 0xC3},
        {0x83, 0xC2, 0x01}, {0x83, 0xE8, 0x01}, {0x83, 0xE9, 0x01},
        {0xC1, 0xE8, 0x08}, {0xC1, 0xE9, 0x08}, {0xB8, 0xFF, 0xFF, 0xFF, 0xFF},
        {0x8B, 0x45, 0xE8}, {0x8B, 0x45, 0xCC}, {0x80, 0xC4, 0x01}, // add ah,1 非 ESP
        {0x0F, 0xB6, 0x04, 0x0E}, {0xF3, 0xA4},
        {0x31, 0xC9, 0x41, 0x83, 0xF9, 0x0A, 0x75, 0xFA}, // 片段内后跳循环
        {0xE9, 0x02, 0x00, 0x00, 0x00, 0x90, 0x90},       // rel32 跳到末尾
        {0x50, 0x89, 0xC1, 0x58},                         // 平衡 push/pop
        {0x50, 0x74, 0x02, 0x89, 0xC1, 0x58},             // 跨分支平衡 push/pop
    };
    for (const auto& v : valid) CHECK(isSafeLeafFragment(v));

    const std::vector<std::vector<u8>> invalid = {
        {}, {0x89, 0xEC}, {0x8B, 0xE5}, {0x83, 0xC4, 0x04}, {0x83, 0xEC, 0x10},
        {0x8D, 0x65, 0x00}, {0x94}, {0x44}, {0x4C}, {0xBC, 0, 0, 0, 0}, {0x5C},
        {0x50}, {0x58}, {0x50, 0xEB, 0xFD}, {0x50, 0x74, 0x01, 0x58},
        {0xC3}, {0xC2, 0x04, 0x00}, {0xCB}, {0xCA, 0x04, 0x00}, {0xCF},
        {0xC9}, {0xC8, 0, 0, 0}, {0xE8, 0, 0, 0, 0}, {0xFF, 0xD0}, {0xFF, 0xE0},
        {0xEA, 0, 0, 0, 0, 0, 0}, {0xCC}, {0xCD, 0x80}, {0xFA}, {0xF4},
        {0xEB, 0x05}, {0xEB, 0xF0}, {0x89, 0xC8, 0xEB, 0xFD},
        {0x0F, 0x84, 0x10, 0, 0, 0},
        {0x66, 0xEB, 0}, {0x66, 0x74, 0}, {0x66, 0xE2, 0xFE}, {0x66, 0xE9, 0, 0}, {0x8B},
    };
    for (const auto& v : invalid) CHECK(!isSafeLeafFragment(v));
}

// 置入代码影子叶片段 clobber、MOV-only 优先、不安全改 ESP 转混合原生帧、通用型/具名参考字面量校验
void TestInlineAsmShadowMovAndByRefStrictness() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    const u32 mainId = m.handlers[0].id, asmId = m.assemblies[0].id;
    constexpr u32 leafId = 0x04010002u, movId = 0x04010003u;
    const u8 xorCode[] = {0x31, 0xC9};
    const u8 movCode[] = {0x8B, 0x45, 0x08, 0x89, 0x45, 0xFC};

    auto& leaf = AddHandler(m, leafId, asmId, "leaf_xor", abi::sdt_int, 0,
                            {MakeVar(0x05020001u, "x", abi::sdt_int)}, {MakeVar(0x05020002u, "s", abi::sdt_text)});
    SetStatements(leaf, {CallStmt(2, 0, {ByteArrayArg(xorCode)})});

    auto& mov = AddHandler(m, movId, asmId, "mov_only", abi::sdt_int, 0,
                           {MakeVar(0x05030001u, "x", abi::sdt_int)},
                           {MakeVar(0x05030002u, "y", abi::sdt_int), MakeVar(0x05030003u, "s", abi::sdt_text)});
    SetStatements(mov, {CallStmt(2, 0, {ByteArrayArg(movCode)})});

    m.handlers[0].localVariables = {MakeVar(0x05010001u, "n", abi::sdt_int)};
    SetStatements(m.handlers[0], {
        CallStmt(leafId, 0xFFFEu, {VarRef(0x05010001u)}),
        CallStmt(movId, 0xFFFEu, {VarRef(0x05010001u)}),
    });

    const auto ir = Emit(m, env.libs(), {mainId, leafId, movId}).llvmModule;
    CHECK(Has(ir, ".byte 49,201\\0Acld\\0Apopl %ebp"));
    CHECK(Has(ir, "\"r,~{eax},~{ebx},~{ecx},~{edx},~{dirflag},~{fpsr},~{flags},~{memory}\""));
    CHECK(Has(ir, "\"pushl %ebp\\0Amovl $0,%ebp\\0A.byte 139,69,8,137,69,252\\0Apopl %ebp\""));

    // mov esp, ebp 转真 EBP 裸帧，不走 source_frame
    const u8 badCode[] = {0x89, 0xEC};
    SetStatements(m.handlers[1], {CallStmt(2, 0, {ByteArrayArg(badCode)})});
    const auto mixedIr = Emit(m, env.libs(), {mainId, leafId}).llvmModule;
    const auto body = FnBody(mixedIr, "@easy_method_04010002(");
    CHECK(Has(body, "noinline naked") && Has(body, ".byte 137,236") && !Has(body, "source_frame"));

    // 严格模式下：字面量传 通用型,参考 允许；字面量传 整数型,参考 仍报 10165
    auto m2 = env.makeBaseModel();
    constexpr u32 anyRefId = 0x04020001u, intRefId = 0x04020002u;
    SetStatements(AddHandler(m2, anyRefId, asmId, "any_ref", abi::sdt_int, 0,
                             {MakeVar(0x25020001u, "v", abi::sdt_all, 2)}), {CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m2, intRefId, asmId, "int_ref", abi::sdt_int, 0,
                             {MakeVar(0x25020002u, "v", abi::sdt_int, 2)}), {CallStmt(1, 0, {NumArg(0)})});
    SetStatements(m2.handlers[0], {
        CallStmt(anyRefId, 0xFFFEu, {TextArg("ucrtbase.dll")}),
        CallStmt(anyRefId, 0xFFFEu, {NumArg(42)}),
    });
    const auto okOut = Emit(m2, env.libs(), {mainId, anyRefId});
    CHECK(okOut.diagnostics.empty() && Has(okOut.llvmModule, "call x86_stdcallcc i32 @easy_method_04020001(ptr"));

    SetStatements(m2.handlers[0], {CallStmt(intRefId, 0xFFFEu, {NumArg(42)})});
    bool saw10165 = false;
    try {
        const auto bad = Emit(m2, env.libs(), {mainId, intRefId});
        saw10165 = std::ranges::any_of(bad.diagnostics, [](const auto& d) { return Has(d, "10165"); });
    } catch (const std::exception& e) {
        saw10165 = Has(e.what(), "10165");
    }
    CHECK(saw10165);
}

// 整函数汇编直通/跳板帧、原版寄存器浮点返回、内联调用、rawAny 8 字节可空参、fastcall 与未定义入口寄存器
void TestSourceAssemblyRawAnyAndFastcall() {
    namespace x86 = easyc::codegen::llvm_ir::x86;
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id, mainId = m.handlers[0].id;

    // 1. DirectFrame vs Trampoline + Easy 浮点寄存器返回 + 内联 UserCall + E_Alloc 模式 + 私有类短返回
    const u8 sehCode[] = {201, 131, 236, 20, 137, 225, 100, 161, 0, 0, 0, 0, 62, 137, 1, 100, 137, 13, 0, 0, 0, 0, 62, 255, 97, 20};
    const u8 ret4Code[] = {0x8B, 0x45, 0x08, 0xC9, 0xC2, 0x04, 0x00};
    const u8 tailCode[] = {0xC9, 0xFF, 0x60, 0x04};
    const u8 fpRetCode[] = {0x8B, 0x45, 0x08, 0x31, 0xD2, 0xC9, 0xC2, 0x04, 0x00};
    const u8 ret1Code[] = {0xB8, 1, 0, 0, 0, 0xC9, 0xC3};
    const u8 preCode[] = {0xB9, 0x10, 0, 0, 0}, postCode[] = {0xC9, 0xC3}, movLocalCode[] = {0x89, 0x4D, 0xFC};

    SetStatements(AddHandler(m, 0x04030001u, asmId, "seh", abi::sdt_bool), {CallStmt(2, 0, {ByteArrayArg(sehCode)}), CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m, 0x04030002u, asmId, "hidden_arg", abi::sdt_int), {CallStmt(2, 0, {ByteArrayArg(ret4Code)}), CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m, 0x04030003u, asmId, "tail_thunk", abi::sdt_int), {CallStmt(2, 0, {ByteArrayArg(tailCode)})});
    SetStatements(AddHandler(m, 0x04030004u, asmId, "normal_asm", abi::sdt_int, 0, {MakeVar(0x25030001u, "x", abi::sdt_int)}),
                  {CallStmt(2, 0, {ByteArrayArg(ret4Code)}), CallStmt(1, 0, {NumArg(0)})});
    for (auto [id, nm, ty] : std::vector<std::tuple<u32, const char*, u32>>{
             {0x04030005u, "f32", abi::sdt_float}, {0x04030006u, "f64", abi::sdt_double}, {0x04030007u, "dt", abi::sdt_date_time}})
        SetStatements(AddHandler(m, id, asmId, nm, ty, 0, {MakeVar(0x25030010u + (id & 0xFFu), "x", abi::sdt_int)}),
                      {CallStmt(2, 0, {ByteArrayArg(fpRetCode)}), CallStmt(1, 0, {NumArg(0.0)})});
    SetStatements(AddHandler(m, 0x04030008u, asmId, "callee0", abi::sdt_int), {CallStmt(2, 0, {ByteArrayArg(ret1Code)}), CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m, 0x04030009u, asmId, "inline_caller", abi::sdt_text), {
        CallStmt(2, 0, {ByteArrayArg(preCode)}), CallStmt(0x04030008u, 0xFFFEu),
        CallStmt(2, 0, {ByteArrayArg(postCode)}), CallStmt(1, 0, {TextArg("")}),
    });
    SetStatements(AddHandler(m, 0x0403000Au, asmId, "alloc_helper", abi::sdt_int, 0, {MakeVar(0x25030030u, "sz", abi::sdt_int)}),
                  {CallStmt(1, 0, {VarRef(0x25030030u)})});
    SetStatements(AddHandler(m, 0x0403000Bu, asmId, "e_alloc", abi::sdt_int, 0, {}, {MakeVar(0x05030040u, "sz", abi::sdt_int)}), {
        CallStmt(2, 0, {ByteArrayArg(movLocalCode)}), CallStmt(1, 0, {CallExpr(0x0403000Au, 0xFFFEu, {VarRef(0x05030040u)})}),
    });
    auto& ca = m.assemblies.emplace_back();
    ca.id = 0x49030020u; ca.name = "PrivCls"; ca.baseClass = 0xFFFFFFFFu;
    SetStatements(AddHandler(m, 0x0403000Cu, ca.id, "Release", abi::sdt_int, 0, {MakeVar(0x25030050u, "u", abi::sdt_int)}),
                  {CallStmt(2, 0, {ByteArrayArg(ret4Code)}), CallStmt(1, 0, {NumArg(0)})});

    const auto ir = Emit(m, env.libs(), {mainId, 0x04030001u, 0x04030002u, 0x04030003u, 0x04030004u,
                                         0x04030005u, 0x04030006u, 0x04030007u, 0x04030008u, 0x04030009u,
                                         0x0403000Au, 0x0403000Bu, 0x0403000Cu}).llvmModule;
    for (const char* sym : {"@easy_method_04030001(", "@easy_method_04030002(", "@easy_method_04030003(", "@easy_method_0403000C("}) {
        const auto b = FnBody(ir, sym);
        CHECK(Has(b, "noinline naked") && !Has(b, "calll 1f"));
    }
    CHECK(Has(FnBody(ir, "@easy_method_04030004("), "calll 1f") && Has(FnBody(ir, "@easy_method_04030004("), "\\0Acld\\0A"));
    CHECK(Has(ir, "define internal x86_stdcallcc i32 @easy_method_04030005(") && !Has(FnBody(ir, "@easy_method_04030005("), "flds"));
    CHECK(Has(ir, "define internal x86_stdcallcc i64 @easy_method_04030006(") && !Has(FnBody(ir, "@easy_method_04030006("), "fldl"));
    CHECK(Has(ir, "define internal x86_stdcallcc i64 @easy_method_04030007(") && !Has(FnBody(ir, "@easy_method_04030007("), "fldl"));
    CHECK(Has(FnBody(ir, "@easy_method_04030009("), "calll ${0:c}") && Has(FnBody(ir, "@easy_method_04030009("), "@easy_method_04030008"));
    CHECK(Has(FnBody(ir, "@easy_method_0403000B("), "noinline naked") && Has(FnBody(ir, "@easy_method_0403000B("), "@easy_method_0403000A"));

    // 2. 可空按值 通用型 8 字节拆分为 [lo32, hi32]；非可空 通用型 保持 4 字节 i32
    {
        auto m2 = env.makeBaseModel();
        const u8 hi8Code[] = {0xC9, 0x36, 0x8B, 0x44, 0x24, 0x08, 0xC2, 0x08, 0x00};
        const u8 lo4Code[] = {0xC9, 0x0F, 0xB7, 0x44, 0x24, 0x04, 0xC2, 0x04, 0x00};
        SetStatements(AddHandler(m2, 0x04040001u, asmId, "hi8", abi::sdt_int, 0, {MakeVar(0x25040001u, "v", abi::sdt_all, 4)}),
                      {CallStmt(2, 0, {ByteArrayArg(hi8Code)}), CallStmt(1, 0, {NumArg(0)})});
        SetStatements(AddHandler(m2, 0x04040002u, asmId, "lo4", abi::sdt_int, 0, {MakeVar(0x25040002u, "v", abi::sdt_all, 0)}),
                      {CallStmt(2, 0, {ByteArrayArg(lo4Code)}), CallStmt(1, 0, {NumArg(0)})});
        m2.handlers[0].localVariables = {MakeVar(0x05040001u, "v64", abi::sdt_int64),
                                         MakeVar(0x05040002u, "vd", abi::sdt_double),
                                         MakeVar(0x05040003u, "v32", abi::sdt_int)};
        SetStatements(m2.handlers[0], {
            CallStmt(0x04040001u, 0xFFFEu, {VarRef(0x05040001u)}),
            CallStmt(0x04040001u, 0xFFFEu, {VarRef(0x05040002u)}),
            CallStmt(0x04040002u, 0xFFFEu, {VarRef(0x05040003u)}),
        });
        const auto ir2 = Emit(m2, env.libs(), {mainId, 0x04040001u, 0x04040002u}).llvmModule;
        CHECK(Has(ir2, "lshr i64") && Has(ir2, "bitcast double"));
        CHECK(Has(ir2, "@easy_method_04040001(i32") && !Has(ir2, "@easy_method_04040001(i32 %v1, i32 1)"));
        CHECK(Has(ir2, "call x86_stdcallcc i32 @easy_method_04040002(i32"));
    }

    // 3. 未定义入口寄存器检测（含栈偷渡/cpuid/rep lodsd/0x8F/POPFD）、classifyNativeFrame 与 fastcall 降级
    {
        const std::vector<std::vector<u8>> undefReads = {
            {0x89, 0x4D, 0xFC},                                         // mov [ebp-4], ecx
            {0x51, 0x58, 0x89, 0x45, 0xFC},                             // push ecx; pop eax; mov [ebp-4], eax
            {0x51, 0x8B, 0x04, 0x24, 0x89, 0x45, 0xFC, 0x59},           // 通过 [esp] 读未定义 ecx
            {0x31, 0xC0, 0x0F, 0xA2},                                   // cpuid 缺 ecx 子叶
            {0x8B, 0x75, 0x08, 0x8B, 0x4D, 0x0C, 0xF3, 0xAD, 0x89, 0x45, 0xFC}, // rep lodsd 在 ecx==0 时 eax 未定义
            {0x51, 0x8F, 0x45, 0xFC},                                   // push ecx; pop [ebp-4]
            {0x51, 0x8F, 0xC0, 0x89, 0x45, 0xFC},                       // 8F /0 pop eax
            {0x51, 0x9D},                                               // push ecx; popfd
            {0x31, 0xC9, 0x51, 0x8F, 0x4D, 0xFC},                       // 非法 8F /1
        };
        for (const auto& c : undefReads) CHECK(x86::readsUndefinedEntryRegister(c));

        const std::vector<std::vector<u8>> okReads = {
            {0x31, 0xC9, 0x89, 0x4D, 0xFC},
            {0x56, 0x57, 0x8B, 0x75, 0x08, 0x8B, 0x7D, 0x0C, 0x8B, 0x4D, 0x10, 0xF3, 0xA4, 0x5F, 0x5E},
            {0x31, 0xC0, 0x31, 0xC9, 0x0F, 0xA2},
            {0x9C, 0x9D},
            {0x31, 0xC9, 0x51, 0x8F, 0x45, 0xFC},
            {0x31, 0xC0, 0x50, 0x8F, 0xC1, 0x89, 0x4D, 0xFC},
        };
        for (const auto& c : okReads) CHECK(!x86::readsUndefinedEntryRegister(c));

        const u8 deadLoad[] = {0x8B, 0x4D, 0x08};
        CHECK(x86::isDeadFrameLoadOnly(deadLoad) && !x86::isDeadFrameLoadOnly(okReads[0]));

        CHECK(x86::classifyNativeFrame({{0xC9, 0xFF, 0x60, 0x04}}, 8, false, false, true) == x86::NativeFrameMode::Direct);
        CHECK(x86::classifyNativeFrame({{0x8B, 0x45, 0x08, 0xC9, 0xC2, 0x04, 0x00}}, 0, false, false, true) == x86::NativeFrameMode::Direct);
        CHECK(x86::classifyNativeFrame({{0x0F, 0xB6, 0x45, 0x08, 0xC9, 0xC3}}, 0, false, false, false) == x86::NativeFrameMode::Direct);
        CHECK(x86::classifyNativeFrame({{0x0F, 0x45, 0x08, 0xC9, 0xC3}}, 0, false, false, false) == x86::NativeFrameMode::Trampoline);
        CHECK(x86::classifyNativeFrame({{0xB8, 0x8B, 0x45, 0x08, 0x00, 0xC9, 0xC3}}, 0, false, false, false) == x86::NativeFrameMode::Trampoline);
        // 0 参开头 leave 无栈参读取（CPU::hasSSE2）保持 Trampoline 以保护 EBX/ESI/EDI；读 [esp+disp8/32] 走 Direct
        CHECK(x86::classifyNativeFrame({{0xC9, 0xB8, 1, 0, 0, 0, 0x0F, 0xA2, 0x0F, 0xBA, 0xE2, 0x1A, 0x0F, 0x92, 0xC0, 0x0F, 0xB6, 0xC0, 0xC3}},
                                       0, false, true, false) == x86::NativeFrameMode::Trampoline);
        CHECK(x86::classifyNativeFrame({{0xC9, 0x83, 0xEC, 0x10, 0x8B, 0x4C, 0x24, 0x1C, 0xC3}}, 0, false, false, false) == x86::NativeFrameMode::Direct);
        CHECK(x86::classifyNativeFrame({{0xC9, 0x81, 0xEC, 0x88, 0, 0, 0, 0x8B, 0x84, 0x24, 0x90, 0, 0, 0, 0xC3}}, 0, false, false, false) == x86::NativeFrameMode::Direct);
    }

    // 4. fastcall 显式 "{ecx}" 内联调用 + 读未定义 ECX 转混合真栈帧 + 边界回归（FP/文本丢弃/借用转发/IsMissing/zext/movzwl）
    {
        abi::cmd_info cmds6[6]{};
        for (int i = 0; i < 3; ++i) cmds6[i] = env.coreCmds[i];
        cmds6[3].m_szName = "是否为空"; cmds6[3].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::IsMissing); cmds6[3].m_nArgCount = 1;
        cmds6[4].m_szName = "取反";     cmds6[4].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Not);       cmds6[4].m_nArgCount = 1;
        cmds6[5].m_szName = "等于";     cmds6[5].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Equal);     cmds6[5].m_nArgCount = 2;
        env.ertLib.m_nCmdCount = 6;
        env.ertLib.m_pBeginCmdInfo = cmds6;

        auto m3 = env.makeBaseModel();
        const u8 wcslenCode[] = {0x89, 0xC8, 0xC9, 0xC3}, movEcx[] = {0x8B, 0x4D, 0x08};
        const u8 ret0Code[] = {0x31, 0xC0, 0xC9, 0xC3}, ret0Dbl[] = {0x31, 0xC0, 0x31, 0xD2, 0xC9, 0xC3};
        const u8 nopCode[] = {0x90}, hi8Code[] = {0xC9, 0x8B, 0x44, 0x24, 0x08, 0xC2, 0x08, 0x00};
        const u8 sse2Code[] = {0xC9, 0xB8, 1, 0, 0, 0, 0x0F, 0xA2, 0x0F, 0xBA, 0xE2, 0x1A, 0x0F, 0x92, 0xC0, 0x0F, 0xB6, 0xC0, 0xC3};
        const u8 loadRet[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC3};

        AddDataType(m3, 0x41070001u, "Pair16", {MakeVar(0x15070001u, "u", abi::sdt_uint16), MakeVar(0x15070002u, "s", abi::sdt_short)});
        m3.globals.push_back(MakeVar(0x05070001u, "gPair", 0x41070001u));

        SetStatements(AddHandler(m3, 0x04050001u, asmId, "E_WCSLEN", abi::sdt_int), {CallStmt(2, 0, {ByteArrayArg(wcslenCode)}), CallStmt(1, 0, {NumArg(0)})});
        SetStatements(AddHandler(m3, 0x04050002u, asmId, "utf16_caller", abi::sdt_int, 0, {MakeVar(0x25050001u, "ptr", abi::sdt_int)},
                                 {MakeVar(0x05050002u, "len", abi::sdt_int), MakeVar(0x05050003u, "s", abi::sdt_text)}), {
            CallStmt(2, 0, {ByteArrayArg(movEcx)}), CallStmt(0, 0, {VarRef(0x05050002u), CallExpr(0x04050001u, 0xFFFEu)}), CallStmt(1, 0, {VarRef(0x05050002u)}),
        });
        SetStatements(AddHandler(m3, 0x04050003u, asmId, "bad_ecx", abi::sdt_int, 0, {},
                                 {MakeVar(0x05050010u, "p", abi::sdt_int), MakeVar(0x05050011u, "s", abi::sdt_text)}), {
            CallStmt(2, 0, {ByteArrayArg(movLocalCode)}), CallStmt(1, 0, {NumArg(0)}),
        });
        SetStatements(AddHandler(m3, 0x04060001u, asmId, "fp_thunk", abi::sdt_double, 0, {MakeVar(0x25060001u, "x", abi::sdt_double)}), {CallStmt(2, 0, {ByteArrayArg(tailCode)})});
        SetStatements(AddHandler(m3, 0x04060002u, asmId, "fp_helper", abi::sdt_double), {CallStmt(1, 0, {NumArg(1.5)})});
        SetStatements(AddHandler(m3, 0x04060003u, asmId, "fp_retcall", abi::sdt_double), {CallStmt(2, 0, {ByteArrayArg(nopCode)}), CallStmt(1, 0, {CallExpr(0x04060002u, 0xFFFEu)})});
        SetStatements(AddHandler(m3, 0x04060004u, asmId, "fast_text", abi::sdt_text), {CallStmt(2, 0, {ByteArrayArg(ret0Code)}), CallStmt(1, 0, {TextArg("")})});
        SetStatements(AddHandler(m3, 0x04060005u, asmId, "fast_text_discard", abi::sdt_int, 0, {MakeVar(0x25060010u, "p", abi::sdt_int)}, {MakeVar(0x05060011u, "s", abi::sdt_text)}), {
            CallStmt(2, 0, {ByteArrayArg(movEcx)}), CallStmt(0x04060004u, 0xFFFEu), CallStmt(1, 0, {NumArg(0)}),
        });
        SetStatements(AddHandler(m3, 0x04060006u, asmId, "fast_fp", abi::sdt_double), {CallStmt(2, 0, {ByteArrayArg(ret0Dbl)}), CallStmt(1, 0, {NumArg(0.0)})});
        SetStatements(AddHandler(m3, 0x04060007u, asmId, "fast_fp_discard", abi::sdt_int, 0, {MakeVar(0x25060020u, "p", abi::sdt_int)}, {MakeVar(0x05060021u, "s", abi::sdt_text)}), {
            CallStmt(2, 0, {ByteArrayArg(movEcx)}), CallStmt(0x04060006u, 0xFFFEu), CallStmt(1, 0, {NumArg(0)}),
        });
        SetStatements(AddHandler(m3, 0x04060008u, asmId, "raw_nomiss", abi::sdt_int, 0, {MakeVar(0x25060030u, "v", abi::sdt_all, 4)}), {CallStmt(2, 0, {ByteArrayArg(hi8Code)}), CallStmt(1, 0, {NumArg(0)})});
        SetStatements(AddHandler(m3, 0x04060009u, asmId, "raw_miss", abi::sdt_bool, 0, {MakeVar(0x25060040u, "v", abi::sdt_all, 4)}, {MakeVar(0x05060041u, "s", abi::sdt_text)}), {
            CallStmt(2, 0, {ByteArrayArg(nopCode)}), CallStmt(1, 0, {CallExpr(3, 0, {VarRef(0x25060040u)})}),
        });
        SetStatements(AddHandler(m3, 0x0406000Au, asmId, "borrow_fwd", abi::sdt_int, 0, {MakeVar(0x25060031u, "v", abi::sdt_all, 2)}), {CallStmt(1, 0, {CallExpr(0x04060008u, 0xFFFEu, {VarRef(0x25060031u)})})});
        SetStatements(AddHandler(m3, 0x04070001u, asmId, "hasSSE2", abi::sdt_bool, 8), {CallStmt(2, 0, {ByteArrayArg(sse2Code)})});
        SetStatements(AddHandler(m3, 0x04070002u, asmId, "opt_bool", abi::sdt_bool, 0, {MakeVar(0x25070010u, "f", abi::sdt_bool, 4)}), {CallStmt(1, 0, {CallExpr(3, 0, {VarRef(0x25070010u)})})});
        SetStatements(AddHandler(m3, 0x04070003u, asmId, "bool_exprs", abi::sdt_bool), {CallStmt(1, 0, {CallExpr(4, 0, {CallExpr(5, 0, {NumArg(1), NumArg(1)})})})});
        SetStatements(AddHandler(m3, 0x04070004u, asmId, "load16", abi::sdt_int, 0, {}, {MakeVar(0x05070020u, "lu", abi::sdt_int), MakeVar(0x05070021u, "ls", abi::sdt_int)}), {
            CallStmt(0, 0, {VarRef(0x05070020u), VarRef(0x05070001u, {{0x15070001u, 0x41070001u}})}),
            CallStmt(0, 0, {VarRef(0x05070021u), VarRef(0x05070001u, {{0x15070002u, 0x41070001u}})}),
            CallStmt(2, 0, {ByteArrayArg(loadRet)}), CallStmt(1, 0, {NumArg(0)}),
        });

        m3.handlers[0].localVariables = {MakeVar(0x05060090u, "v64", abi::sdt_int64)};
        SetStatements(m3.handlers[0], {
            CallStmt(0x04060009u, 0xFFFEu, {VarRef(0x05060090u)}),
            CallStmt(0x04070002u, 0xFFFEu, {BoolArg(true)}),
        });

        const auto ir3 = Emit(m3, env.libs(), {
            mainId, 0x04050001u, 0x04050002u, 0x04050003u, 0x04060001u, 0x04060002u, 0x04060003u,
            0x04060004u, 0x04060005u, 0x04060006u, 0x04060007u, 0x04060008u, 0x04060009u, 0x0406000Au,
            0x04070001u, 0x04070002u, 0x04070003u, 0x04070004u,
        }).llvmModule;

        CHECK(Has(ir3, "call { i32, i32 } asm sideeffect \"calll ${3:c}\", \"={eax},={ecx},{ecx},i,") && Has(ir3, "ptr @easy_method_04050001"));
        const auto badEcx = FnBody(ir3, "@easy_method_04050003(");
        CHECK(Has(badEcx, "noinline naked") && Has(badEcx, ".byte 137,77,252") && Has(badEcx, "pushl $$0") && !Has(badEcx, "source_frame"));
        CHECK(Has(FnBody(ir3, "@easy_method_04060001("), "noinline naked") && !Has(FnBody(ir3, "@easy_method_04060001("), "calll 1f"));
        CHECK(Has(FnBody(ir3, "@easy_method_04060003("), "@easy_method_04060002") && !Has(FnBody(ir3, "@easy_method_04060003("), "fldl"));
        CHECK(Has(FnBody(ir3, "@easy_method_04060005("), "call void @krnl_MFree("));
        CHECK(Has(FnBody(ir3, "@easy_method_04060007("), "ptr @easy_method_04060006"));
        CHECK(Has(FnBody(ir3, "@easy_method_0406000A("), "@easy_method_04060008(i32") && Has(FnBody(ir3, "@easy_method_0406000A("), ", i32 1)"));
        const auto mainB = FnBody(ir3, "@easy_method_04010001(");
        CHECK(Has(mainB, "extractvalue %easy_any") && Has(mainB, "@easy_method_04060009(i32") && Has(mainB, ", i32 1)"));
        CHECK(Has(mainB, "@easy_method_04070002(i32 1, i32 1)") && !Has(mainB, "i32 -1"));
        CHECK(Has(FnBody(ir3, "@easy_method_04070001("), "pushl %ebx") && Has(FnBody(ir3, "@easy_method_04070001("), "calll 1f"));
        CHECK(Has(FnBody(ir3, "@easy_method_04070002("), "zext i1 ") && !Has(FnBody(ir3, "@easy_method_04070002("), "sext i1 "));
        CHECK(Has(FnBody(ir3, "@easy_method_04070003("), "zext i1 ") && !Has(FnBody(ir3, "@easy_method_04070003("), "sext i1 "));
        CHECK(Has(FnBody(ir3, "@easy_method_04070004("), "movzwl 0(%eax),%eax") && Has(FnBody(ir3, "@easy_method_04070004("), "movswl 4(%eax),%eax"));
    }
}

// Win32 x86 内部浮点寄存器返回 vs DLL 导出 ST(0) 桥接 vs x64 原生 XMM0
void TestX86RegisterFloatReturnAbiAndNoX87Leak() {
    SyntheticEnv env;
    abi::cmd_info cmds5[5]{};
    for (int i = 0; i < 3; ++i) cmds5[i] = env.coreCmds[i];
    cmds5[3].m_szName = "调用子程序"; cmds5[3].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::CallSubprogram); cmds5[3].m_nArgCount = 3;
    cmds5[4].m_szName = "取子程序地址"; cmds5[4].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::GetSubprogramAddress); cmds5[4].m_nArgCount = 1;
    env.ertLib.m_nCmdCount = 5; env.ertLib.m_pBeginCmdInfo = cmds5;

    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id, mainId = m.handlers[0].id;
    constexpr u32 clsId = 0x49080001u, clsF = 0x04080010u, clsD = 0x04080011u, easyF = 0x04080001u, easyD = 0x04080002u;
    m.assemblies.push_back({.id = clsId, .name = "FpRng"});
    const u8 fCode[] = {0xB8, 0, 0, 0x80, 0x3F, 0xC9, 0xC2, 4, 0};
    const u8 dCode[] = {0x31, 0xC0, 0xBA, 0, 0, 0xF0, 0x3F, 0xC9, 0xC2, 4, 0};
    SetStatements(AddHandler(m, clsF, clsId, "UniformRealF", abi::sdt_float, 8), {CallStmt(2, 0, {ByteArrayArg(fCode)}), CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m, clsD, clsId, "UniformReal", abi::sdt_double, 8), {CallStmt(2, 0, {ByteArrayArg(dCode)}), CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m, easyF, asmId, "ret_float", abi::sdt_float, 8), {CallStmt(1, 0, {NumArg(1.5)})});
    SetStatements(AddHandler(m, easyD, asmId, "ret_double", abi::sdt_double, 8), {CallStmt(1, 0, {NumArg(2.5)})});

    m.handlers[0].localVariables = {MakeVar(0x05080001u, "o", clsId), MakeVar(0x05080002u, "f", abi::sdt_float), MakeVar(0x05080003u, "d", abi::sdt_double)};
    SetStatements(m.handlers[0], {
        CallStmt(0, 0, {VarRef(0x05080002u), CallExpr(easyF, 0xFFFEu)}),
        CallStmt(0, 0, {VarRef(0x05080003u), CallExpr(easyD, 0xFFFEu)}),
        CallStmt(0, 0, {VarRef(0x05080002u), CallExpr(clsF, 0xFFFEu, {}, 0x05080001u)}),
        CallStmt(0, 0, {VarRef(0x05080003u), CallExpr(clsD, 0xFFFEu, {}, 0x05080001u)}),
        CallStmt(3, 0, {SubPtrArg(easyD), EmptyArg(), VarRef(0x05080003u)}),
    });

    const auto x86Ir = Emit(m, env.libs(), {mainId, easyF, easyD, clsF, clsD}).llvmModule;
    CHECK(!Has(x86Ir, "flds") && !Has(x86Ir, "fldl"));
    CHECK(Has(x86Ir, "define internal x86_stdcallcc i32 @easy_method_04080001(") && Has(x86Ir, "define internal x86_stdcallcc i64 @easy_method_04080002("));
    CHECK(Has(x86Ir, "define internal x86_stdcallcc i32 @easy_method_04080010(") && Has(x86Ir, "define internal x86_stdcallcc i64 @easy_method_04080011("));
    CHECK(Has(FnBody(x86Ir, "@easy_method_04080001("), "bitcast float ") && Has(FnBody(x86Ir, "@easy_method_04080002("), "bitcast double "));
    CHECK(Has(FnBody(x86Ir, "@easy_method_04010001("), " to float") && Has(FnBody(x86Ir, "@easy_method_04010001("), " to double"));

    const auto dllIr = Emit(m, env.libs(), {easyF, easyD}, false, nullptr, false, false,
                            eobjparse::sections::CompileTarget::WindowsDll).llvmModule;
    CHECK(Has(dllIr, "define x86_stdcallcc double @\"easy_export_0\"(") && Has(FnBody(dllIr, "@\"easy_export_0\"("), "bitcast i64 %result to double"));
    CHECK(Has(dllIr, "define x86_stdcallcc float @\"easy_export_1\"(") && Has(FnBody(dllIr, "@\"easy_export_1\"("), "bitcast i32 %result to float"));

    auto m64 = env.makeBaseModel();
    SetStatements(AddHandler(m64, easyF, asmId, "ret_float", abi::sdt_float), {CallStmt(1, 0, {NumArg(1.5)})});
    SetStatements(AddHandler(m64, easyD, asmId, "ret_double", abi::sdt_double), {CallStmt(1, 0, {NumArg(2.5)})});
    const auto ir64 = Emit(m64, env.libs(), {mainId, easyF, easyD}, true).llvmModule;
    CHECK(Has(ir64, "define internal float @easy_method_04080001(") && Has(ir64, "define internal double @easy_method_04080002("));
}

// 混合原生栈帧：全控制流、清理跳过、EAX 传递、首次引用局部槽序、类 %self、现代特性拦截与循环指针缓存
void TestMixedNativeFrameArchitectureC() {
    SyntheticEnv env;
    abi::cmd_info cmds[24]{};
    auto setCmd = [&](int i, const char* nm, easyc::command::ReservedCode rc, int argc) {
        cmds[i].m_szName = nm; cmds[i].m_wReserved = static_cast<u16>(rc); cmds[i].m_nArgCount = argc;
    };
    using RC = easyc::command::ReservedCode;
    setCmd(0, "赋值", RC::Assign, 2);       setCmd(1, "返回", RC::Return, 1);         setCmd(2, "置入代码", RC::MachineCode, 1);
    setCmd(3, "如果真", RC::IfTrue, 1);     setCmd(4, "如果", RC::If, 1);             setCmd(5, "判断", RC::Switch, 1);
    setCmd(6, "计次循环首", RC::Counter, 2); setCmd(7, "计次循环尾", RC::CounterTail, 0); setCmd(8, "判断循环首", RC::While, 1);
    setCmd(9, "判断循环尾", RC::WhileTail, 0); setCmd(10, "变量循环首", RC::For, 4);   setCmd(11, "变量循环尾", RC::ForTail, 0);
    setCmd(12, "循环判断首", RC::DoWhile, 0); setCmd(13, "循环判断尾", RC::DoWhileTail, 1); setCmd(14, "跳出循环", RC::Break, 0);
    setCmd(15, "到循环尾", RC::Continue, 0); setCmd(16, "等于", RC::Equal, 2);        setCmd(17, "大于", RC::Greater, 2);
    setCmd(18, "加", RC::Add, 2);           setCmd(19, "是否为空", RC::IsMissing, 1);  setCmd(20, "尝试", RC::TryBegin, 0);
    setCmd(21, "出错", RC::TryCatch, 1);    setCmd(22, "尝试结束", RC::TryEnd, 0);     setCmd(23, "并发", RC::ConcurrentBegin, 1);
    env.ertLib.m_nCmdCount = 24; env.ertLib.m_pBeginCmdInfo = cmds;

    abi::arg_info fneArgs[1]{}; fneArgs[0].m_dtType = abi::sdt_text;
    abi::cmd_info fneCmds[1]{}; fneCmds[0].m_szName = "MakeBin"; fneCmds[0].m_dtRetValType = abi::sdt_bin; fneCmds[0].m_nArgCount = 1; fneCmds[0].m_pBeginArgInfo = fneArgs;
    env.thirdLib.m_nCmdCount = 1; env.thirdLib.m_pBeginCmdInfo = fneCmds;

    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id, mainId = m.handlers[0].id;
    m.globals.push_back(MakeVar(0x05090099u, "s_cached", abi::sdt_int));
    SetStatements(AddHandler(m, 0x04090001u, asmId, "alloc", abi::sdt_int, 0, {MakeVar(0x25090001u, "n", abi::sdt_int)}), {CallStmt(1, 0, {VarRef(0x25090001u)})});

    const u8 leaveRet16[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC2, 0x10, 0x00}, incAcc[] = {0xFF, 0x45, 0xFC};
    SetStatements(AddHandler(m, 0x04090002u, asmId, "all_cf", abi::sdt_int, 0,
                             {MakeVar(0x25090010u, "n", abi::sdt_int), MakeVar(0x25090011u, "r", abi::sdt_int, 2), MakeVar(0x25090012u, "opt", abi::sdt_int, 4)},
                             {MakeVar(0x05090013u, "acc", abi::sdt_int), MakeVar(0x05090014u, "idx", abi::sdt_int)}), {
        CallStmt(0, 0, {VarRef(0x05090013u), NumArg(999)}, 0x20u),
        Call(Tb(Tok::IfTrueStatement), 3, 0, {CallExpr(19, 0, {VarRef(0x25090012u)})}), CallStmt(0, 0, {VarRef(0x05090099u), NumArg(7)}), TagOnly(Tok::IfTrueBranchEnd), TagOnly(Tok::IfTrueEnd),
        Call(Tb(Tok::IfStatement), 4, 0, {CallExpr(17, 0, {VarRef(0x25090010u), NumArg(0)})}), CallStmt(2, 0, {ByteArrayArg(incAcc)}), TagOnly(Tok::ElseSeparator), CallStmt(0, 0, {VarRef(0x25090011u), NumArg(1)}), TagOnly(Tok::IfBranchEnd), TagOnly(Tok::IfEnd),
        TagOnly(Tok::SwitchBegin), Call(Tb(Tok::CaseStatement), 5, 0, {CallExpr(16, 0, {VarRef(0x25090010u), NumArg(1)})}), CallStmt(2, 0, {ByteArrayArg(incAcc)}), TagOnly(Tok::CaseBranchEnd), TagOnly(Tok::DefaultSeparator), CallStmt(0, 0, {VarRef(0x05090013u), NumArg(2)}), TagOnly(Tok::DefaultBranchEnd), TagOnly(Tok::SwitchEnd),
        Call(Tb(Tok::LoopBegin), 6, 0, {VarRef(0x25090010u), VarRef(0x05090014u)}), Call(Tb(Tok::IfTrueStatement), 3, 0, {CallExpr(16, 0, {VarRef(0x05090014u), NumArg(1)})}), CallStmt(15, 0), TagOnly(Tok::IfTrueBranchEnd), TagOnly(Tok::IfTrueEnd), CallStmt(14, 0), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 7, 0, {}),
        Call(Tb(Tok::LoopBegin), 8, 0, {CallExpr(17, 0, {VarRef(0x05090013u), NumArg(10)})}), CallStmt(2, 0, {ByteArrayArg(incAcc)}), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 9, 0, {}),
        Call(Tb(Tok::LoopBegin), 10, 0, {NumArg(1), NumArg(3), NumArg(1), VarRef(0x05090014u)}), CallStmt(2, 0, {ByteArrayArg(incAcc)}), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 11, 0, {}),
        Call(Tb(Tok::LoopBegin), 12, 0, {}), CallStmt(2, 0, {ByteArrayArg(leaveRet16)}), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 13, 0, {BoolArg(false)}),
        CallStmt(1, 0, {VarRef(0x05090013u)}),
    });

    const u8 retSkip[] = {0x8B, 0x45, 0xFC, 0x83, 0xC0, 0x08, 0xC9, 0xC2, 0x04, 0x00};
    SetStatements(AddHandler(m, 0x04090003u, asmId, "utf16_ptr", abi::sdt_int, 0, {MakeVar(0x25090020u, "t", abi::sdt_text)},
                             {MakeVar(0x05090021u, "bin", abi::sdt_bin), MakeVar(0x05090022u, "len", abi::sdt_int)}), {
        CallStmt(0, 0, {VarRef(0x05090021u), CallExpr(0, 1, {VarRef(0x25090020u)})}),
        Call(Tb(Tok::IfTrueStatement), 3, 0, {CallExpr(17, 0, {VarRef(0x05090022u), NumArg(0)})}), CallStmt(2, 0, {ByteArrayArg(retSkip)}), TagOnly(Tok::IfTrueBranchEnd), TagOnly(Tok::IfTrueEnd),
        CallStmt(1, 0, {NumArg(0)}),
    });

    const u8 eaxMovEsp[] = {0x85, 0xC0, 0x89, 0xDC, 0xC9, 0xC2, 0x04, 0x00};
    SetStatements(AddHandler(m, 0x04090004u, asmId, "eax_movesp", abi::sdt_int, 0, {MakeVar(0x25090030u, "n", abi::sdt_int)}), {
        Call(Tb(Tok::IfTrueStatement), 3, 0, {CallExpr(17, 0, {VarRef(0x25090030u), NumArg(0)})}),
        CallStmt(0x04090001u, 0xFFFEu, {VarRef(0x25090030u)}), CallStmt(2, 0, {ByteArrayArg(eaxMovEsp)}), TagOnly(Tok::IfTrueBranchEnd), TagOnly(Tok::IfTrueEnd),
        CallStmt(1, 0, {NumArg(0)}),
    });

    const u8 saveEcx[] = {0x89, 0x4D, 0xFC}, retBin[] = {0x8B, 0x45, 0xF8, 0x83, 0xC0, 0x08, 0xC9, 0xC3};
    SetStatements(AddHandler(m, 0x04090005u, asmId, "e_a2w", abi::sdt_int, 0, {},
                             {MakeVar(0x05090040u, "bin", abi::sdt_bin), MakeVar(0x05090041u, "str", abi::sdt_text)}), {
        CallStmt(0, 0, {VarRef(0x05090041u), TextArg("")}), CallStmt(2, 0, {ByteArrayArg(saveEcx)}),
        CallStmt(0, 0, {VarRef(0x05090040u), CallExpr(0, 1, {VarRef(0x05090041u)})}), CallStmt(2, 0, {ByteArrayArg(retBin)}), CallStmt(1, 0, {NumArg(0)}),
    });

    auto& cls = m.assemblies.emplace_back();
    cls.id = 0x49090001u; cls.name = "MixedCls"; cls.baseClass = 0xFFFFFFFFu;
    cls.variableList = {MakeVar(0x05090050u, "val", abi::sdt_int)};
    const u8 retTmp[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC2, 0x04, 0x00};
    SetStatements(AddHandler(m, 0x04090006u, cls.id, "GetVal", abi::sdt_int, 0, {}, {MakeVar(0x05090051u, "tmp", abi::sdt_int)}), {
        CallStmt(0, 0, {VarRef(0x05090051u), VarRef(0x05090050u)}), CallStmt(2, 0, {ByteArrayArg(retTmp)}), CallStmt(1, 0, {NumArg(0)}),
    });

    const auto ir = Emit(m, env.libs(), {mainId, 0x04090001u, 0x04090002u, 0x04090003u, 0x04090004u, 0x04090005u, 0x04090006u}).llvmModule;
    const auto cfB = FnBody(ir, "@easy_method_04090002(");
    CHECK(Has(cfB, "noinline naked") && Has(cfB, "_sw_end_") && Has(cfB, "_cnt_head_") && Has(cfB, "_whl_test_") && Has(cfB, "_for_head_") && Has(cfB, "_whl_body_") && Has(cfB, "leal -12(%ebp),%esp"));
    CHECK(Has(ir, "@easy_global_05090099") && !Has(ir, "store i32 999") && Has(ir, "%present621346834 = load i32"));
    CHECK(Has(FnBody(ir, "@easy_method_04090003__cleanup("), "call void @krnl_MFree(") && Has(ir, "call x86_stdcallcc void @easy_method_04090003__cleanup(ptr %__frame_ebp)"));
    CHECK(Has(FnBody(ir, "@easy_method_04090004__step_"), "@easy_method_04090001(") && Has(FnBody(ir, "@easy_method_04090004("), "leal -12(%ebp),%esp"));
    const auto s0 = FnBody(ir, "@easy_method_04090005__step_0(");
    CHECK(Has(s0, "%__loc_84475969 = getelementptr i8, ptr %__frame_ebp, i32 -4") && Has(s0, "%__loc_84475968 = getelementptr i8, ptr %__frame_ebp, i32 -8"));
    CHECK(Has(FnBody(ir, "@easy_method_04090005("), "pushl %ecx\\0Apushl %edx\\0Apushl %ebp\\0Acalll ${") && Has(FnBody(ir, "@easy_method_04090005("), "popl %edx\\0Apopl %ecx\\0A.byte 137,77,252"));
    CHECK(Has(FnBody(ir, "@easy_method_04090006__step_0("), "%__self_slot = getelementptr i8, ptr %__frame_ebp, i32 8"));

    // @异步/@可错误/.尝试/.并发/x64 混用置入代码必须拒绝
    auto expectThrow = [&](auto&& fn) {
        bool threw = false;
        try { fn(); } catch (const std::exception&) { threw = true; }
        CHECK(threw);
    };
    const u8 ret0[] = {0x31, 0xC0, 0xC9, 0xC3};
    for (const char* attr : {"异步", "可错误"}) {
        expectThrow([&] {
            auto bm = env.makeBaseModel();
            SetStatements(AddHandler(bm, 0x04090050u, asmId, "bad", abi::sdt_int), {CallStmt(2, 0, {ByteArrayArg(ret0)}), CallStmt(1, 0, {NumArg(0)})});
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.entries.push_back({0x04090050u, 0, AttrKind::Handler, 0, 0, attr, "真"});
            Emit(bm, env.libs(), {0x04090050u}, false, &attrs);
        });
    }
    expectThrow([&] {
        auto bm = env.makeBaseModel();
        SetStatements(AddHandler(bm, 0x04090050u, asmId, "bad_try", abi::sdt_int),
                      {CallStmt(20, 0), CallStmt(2, 0, {ByteArrayArg(ret0)}), CallStmt(21, 0, {EmptyArg()}), CallStmt(22, 0)});
        Emit(bm, env.libs(), {0x04090050u});
    });
    expectThrow([&] {
        auto bm = env.makeBaseModel();
        SetStatements(AddHandler(bm, 0x04090050u, asmId, "bad_conc", abi::sdt_int),
                      {CallStmt(23, 0, {EmptyArg()}), CallStmt(2, 0, {ByteArrayArg(ret0)})});
        Emit(bm, env.libs(), {0x04090050u});
    });
    expectThrow([&] { Emit(m, env.libs(), {mainId, 0x04090004u}, true); });

    // 整函数首次引用局部槽序（e.exe 0x419F10）、混合快路径类型校验 10044、写参考参数转混合帧、rawAnyWord 与循环计数器指针缓存
    {
        auto m1 = env.makeBaseModel();
        const u8 readM4[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC3};
        SetStatements(AddHandler(m1, 0x04090101u, asmId, "first_ref", abi::sdt_int, 0, {},
                                 {MakeVar(0x25090101u, "a", abi::sdt_int), MakeVar(0x25090102u, "b", abi::sdt_int)}), {
            CallStmt(0, 0, {VarRef(0x25090102u), NumArg(1)}), CallStmt(2, 0, {ByteArrayArg(readM4)}),
            CallStmt(0, 0, {VarRef(0x25090101u), NumArg(2)}), CallStmt(1, 0, {NumArg(0)}),
        });
        const auto ir1 = Emit(m1, env.libs(), {mainId, 0x04090101u}).llvmModule;
        const auto fn = FnBody(ir1, "@easy_method_04090101(");
        CHECK(Has(fn, "movl $$1,-4(%ebp)") && Has(fn, "movl $$2,-8(%ebp)"));
    }
    for (auto [ty, expect10044] : std::vector<std::pair<u32, bool>>{{abi::sdt_text, true}, {abi::sdt_bool, true}, {abi::sdt_int, false}}) {
        auto m2 = env.makeBaseModel();
        const u8 movEcx[] = {0x8B, 0x4D, 0x08}, lr[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC2, 4, 0};
        SetStatements(AddHandler(m2, 0x04090110u, asmId, "nat0", ty), {
            CallStmt(2, 0, {ByteArrayArg(ret0)}),
            CallStmt(1, 0, {ty == abi::sdt_text ? TextArg("") : ty == abi::sdt_bool ? BoolArg(false) : NumArg(0)}),
        });
        SetStatements(AddHandler(m2, 0x04090111u, asmId, "fp2", abi::sdt_int, 0, {MakeVar(0x25090110u, "x", abi::sdt_int)}, {MakeVar(0x25090111u, "dst", abi::sdt_int)}), {
            Call(Tb(Tok::IfTrueStatement), 3, 0, {CallExpr(17, 0, {VarRef(0x25090110u), NumArg(0)})}),
            CallStmt(2, 0, {ByteArrayArg(movEcx)}), CallStmt(0, 0, {VarRef(0x25090111u), CallExpr(0x04090110u, 0xFFFEu)}),
            TagOnly(Tok::IfTrueBranchEnd), TagOnly(Tok::IfTrueEnd), CallStmt(2, 0, {ByteArrayArg(lr)}), CallStmt(1, 0, {VarRef(0x25090111u)}),
        });
        bool got10044 = false; std::string ir2;
        try { ir2 = Emit(m2, env.libs(), {mainId, 0x04090111u}).llvmModule; }
        catch (const std::exception& e) { got10044 = Has(e.what(), "10044"); }
        CHECK(got10044 == expect10044);
        if (!expect10044) CHECK(Has(ir2, "calll ${") && Has(ir2, "movl %eax,-4(%ebp)"));
    }
    {
        auto m3 = env.makeBaseModel();
        const u8 movW[] = {0x8B, 0x45, 0x0C, 0x89, 0x45, 0x08}, rmwW[] = {0x83, 0x45, 0x08, 0x04}, ro[] = {0x8B, 0x45, 0x08, 0x89, 0x45, 0xFC};
        easyc::codegen::llvm_ir::x86::EbpWriteSummary w1{}, w2{}, w3{};
        CHECK(easyc::codegen::llvm_ir::x86::isSafeLeafFragment(movW, &w1) && !w1.unknown && w1.offsets == std::vector<int>{8});
        CHECK(easyc::codegen::llvm_ir::x86::isSafeLeafFragment(rmwW, &w2) && !w2.unknown && w2.offsets == std::vector<int>{8});
        CHECK(easyc::codegen::llvm_ir::x86::isSafeLeafFragment(ro, &w3) && !w3.unknown && w3.offsets == std::vector<int>{-4});
        auto addInd = [&](u32 id, const char* nm, std::span<const u8> c) {
            const u32 b = 0x25090120u + (id & 0xFu) * 4u;
            SetStatements(AddHandler(m3, id, asmId, nm, abi::sdt_int, 0, {MakeVar(b, "r", abi::sdt_int, 2), MakeVar(b + 1, "v", abi::sdt_int)}, {MakeVar(b + 2, "t", abi::sdt_int)}), {
                CallStmt(0, 0, {VarRef(b + 2), NumArg(1)}), CallStmt(2, 0, {ByteArrayArg(c)}), CallStmt(1, 0, {VarRef(b + 2)}),
            });
        };
        addInd(0x04090120u, "mov_ind", movW); addInd(0x04090121u, "rmw_ind", rmwW); addInd(0x04090122u, "ro_ind", ro);
        // rawAnyWord 传值通用型读 + 循环数组计数器指针缓存
        const u8 ret4[] = {0x8B, 0x45, 0xFC, 0xC9, 0xC2, 4, 0};
        SetStatements(AddHandler(m3, 0x04090130u, asmId, "raw_any", abi::sdt_int, 0, {MakeVar(0x25090130u, "v", abi::sdt_all)}, {MakeVar(0x25090131u, "x", abi::sdt_int)}), {
            CallStmt(0, 0, {VarRef(0x25090131u), VarRef(0x25090130u)}), CallStmt(2, 0, {ByteArrayArg(ret4)}), CallStmt(1, 0, {VarRef(0x25090131u)}),
        });
        auto arrElem = [](u32 arrId, u32 idxId) {
            edk::bytes o{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
            AppendU32(o, arrId); o.push_back(Tb(Tok::ArrayIndexBegin)); o.push_back(Tb(Tok::ReferenceBegin));
            AppendU32(o, idxId); o.push_back(Tb(Tok::ReferenceEnd)); o.push_back(Tb(Tok::ReferenceEnd));
            return o;
        };
        SetStatements(AddHandler(m3, 0x04090140u, asmId, "loop_arr", abi::sdt_int, 0, {},
                                 {MakeVar(0x25090140u, "arr", abi::sdt_int, 0, 4), MakeVar(0x25090141u, "k", abi::sdt_int)}), {
            CallStmt(0, 0, {VarRef(0x25090141u), NumArg(1)}),
            Call(Tb(Tok::LoopBegin), 10, 0, {NumArg(1), NumArg(3), NumArg(1), arrElem(0x25090140u, 0x25090141u)}),
            CallStmt(0, 0, {VarRef(0x25090141u), NumArg(2)}), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 11, 0, {}),
            Call(Tb(Tok::LoopBegin), 6, 0, {NumArg(3), arrElem(0x25090140u, 0x25090141u)}),
            CallStmt(0, 0, {VarRef(0x25090141u), NumArg(2)}), TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 7, 0, {}),
            CallStmt(2, 0, {ByteArrayArg(ret0)}), CallStmt(1, 0, {NumArg(0)}),
        });

        const auto ir3 = Emit(m3, env.libs(), {mainId, 0x04090120u, 0x04090121u, 0x04090122u, 0x04090130u, 0x04090140u}, false, nullptr, true).llvmModule;
        CHECK(Has(ir3, "@easy_method_04090120__step_0") && Has(ir3, "@easy_method_04090121__step_0") && !Has(ir3, "@easy_method_04090122__step_"));
        CHECK(Has(ir3, "@easy_method_04090130__step_0") && !Has(ir3, "@easy_method_04090130__cleanup"));
        CHECK(Has(FnBody(ir3, "@easy_method_04090140__for_init_"), "store ptr ") && Has(FnBody(ir3, "@easy_method_04090140__for_test_"), "load ptr, ptr ") && !Has(FnBody(ir3, "@easy_method_04090140__for_test_"), "easy_check_bounds"));
        CHECK(Has(FnBody(ir3, "@easy_method_04090140__cnt_init_"), "store ptr ") && Has(FnBody(ir3, "@easy_method_04090140__cnt_step_"), "load ptr, ptr ") && !Has(FnBody(ir3, "@easy_method_04090140__cnt_step_"), "easy_check_bounds"));
    }
    // 影子帧保留调用者 EBP/返回地址（类_取内部方法地址）+ 调用置入代码子程序前后复位 ESP（通用指针调用器）
    {
        auto m4 = env.makeBaseModel();
        // mov eax, [ebp+0]; mov eax, [eax+8]; mov [ebp-4], eax
        const u8 walkCaller[] = {0x8B, 0x45, 0x00, 0x8B, 0x40, 0x08, 0x89, 0x45, 0xFC};
        // leave; pop eax; xchg [esp], eax; jmp eax
        const u8 tailCall[] = {0xC9, 0x58, 0x87, 0x04, 0x24, 0xFF, 0xE0};
        SetStatements(AddHandler(m4, 0x04090150u, asmId, "walk_caller", abi::sdt_int, 0,
                                 {MakeVar(0x25090150u, "idx", abi::sdt_int)},
                                 {MakeVar(0x25090151u, "out", abi::sdt_int)}), {
            CallStmt(0, 0, {VarRef(0x25090151u), NumArg(0)}),
            CallStmt(2, 0, {ByteArrayArg(walkCaller)}),
            CallStmt(1, 0, {VarRef(0x25090151u)}),
        });
        SetStatements(AddHandler(m4, 0x04090152u, asmId, "call_ptr", abi::sdt_int, 0,
                                 {MakeVar(0x25090152u, "fn", abi::sdt_int), MakeVar(0x25090153u, "a1", abi::sdt_int)}), {
            CallStmt(2, 0, {ByteArrayArg(tailCall)}),
            CallStmt(1, 0, {NumArg(0)}),
        });
        SetStatements(AddHandler(m4, 0x04090154u, asmId, "wrap_call", abi::sdt_int, 0,
                                 {MakeVar(0x25090154u, "fn", abi::sdt_int)}), {
            CallStmt(1, 0, {CallExpr(0x04090152u, 0xFFFEu, {VarRef(0x25090154u), NumArg(1)})}),
        });
        const auto ir4 = Emit(m4, env.libs(), {mainId, 0x04090150u, 0x04090152u, 0x04090154u}).llvmModule;
        const auto walkBody = FnBody(ir4, "@easy_method_04090150(");
        const auto wrapBody = FnBody(ir4, "@easy_method_04090154(");
        CHECK(Has(ir4, "attributes #1 = { noinline \"frame-pointer\"=\"all\" }"));
        CHECK(Has(walkBody, ") #1 {") && Has(walkBody, "movl (%ebp),%esi\\0Amovl %esi,(%edi)") &&
              Has(walkBody, "movl 4(%ebp),%esi\\0Amovl %esi,4(%edi)"));
        CHECK(Has(wrapBody, ") #1 {") && Has(wrapBody, "movl %esp, $0") && Has(wrapBody, "movl $0, %esp"));
    }
}

} // namespace easyc::tests::codegen
