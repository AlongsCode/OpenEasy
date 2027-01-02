// 代码生成回归测试：DLL 传址记录参数、DLL/支持库/子程序边界编码转码、@对齐长度 结构体布局与读写内存内建。

#include "codegen_test_helpers.hpp"

namespace easyc::tests::codegen {

// DLL 传址托管记录参数：SDT_ALL 传对象/结构、非变量表达式、派生类协变不产生多余 spill
void TestDllByrefManagedRecordPassing() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    const u32 mainId = m.handlers[0].id, asmId = m.assemblies[0].id;
    constexpr u32 dtId = 0x41010001u, baseCls = 0x49010001u, drvCls = 0x49010002u, helperId = 0x04010002u;

    AddDataType(m, dtId, "ByteRec", {MakeVar(0x42010001u, "b", abi::sdt_byte)});
    m.assemblies.push_back({.id = baseCls, .name = "BaseCls"});
    auto& dCls = m.assemblies.emplace_back();
    dCls.id = drvCls; dCls.baseClass = baseCls; dCls.name = "DrvCls";

    auto& helper = AddHandler(m, helperId, asmId, "make_com", 0x00030030u, 0, {},
                              {MakeVar(0x05020001u, "r", 0x00030030u)});
    SetStatements(helper, {CallStmt(1, 0, {VarRef(0x05020001u)})});

    AddDll(m, 0x0A010001u, "DllAllByRef", abi::sdt_int, {{0x0A010101u, abi::sdt_all, 2}});
    AddDll(m, 0x0A010002u, "DllComByRef", abi::sdt_int, {{0x0A010102u, 0x00030030u, 2}});
    AddDll(m, 0x0A010003u, "DllBaseByRef", abi::sdt_int, {{0x0A010103u, baseCls, 2}});

    m.handlers[0].localVariables = {
        MakeVar(0x05010001u, "com_v", 0x00030030u),
        MakeVar(0x05010002u, "rec_v", dtId),
        MakeVar(0x05010003u, "drv_v", drvCls),
    };
    SetStatements(m.handlers[0], {
        CallStmt(0x0A010001u, 0xFFFDu, {VarRef(0x05010001u)}),
        CallStmt(0x0A010001u, 0xFFFDu, {VarRef(0x05010002u)}),
        CallStmt(0x0A010002u, 0xFFFDu, {CallExpr(helperId, 0xFFFEu)}),
        CallStmt(0x0A010003u, 0xFFFDu, {VarRef(0x05010003u)}),
    });
    const auto ir = Emit(m, env.libs(), {mainId, helperId}).llvmModule;
    CHECK(Has(ir, "%v0 = alloca ptr, align 4"));
    CHECK(Has(ir, "load ptr, ptr %v0, align 1"));
    CHECK(!Has(ir, "call x86_stdcallcc i32 %v4(ptr %v0)"));
    CHECK(Has(ir, "call x86_stdcallcc i32 %v4(ptr %v3)"));
    CHECK(Has(ir, "%dll_record"));
    CHECK(!Has(ir, "%dll_reference") && !Has(ir, "%dll_coerced"));
}

// DLL 边界编码转码（标量/参考写回/返回/嵌套结构/结构数组/文本数组/SDT_ALL/大小写英文别名）
void TestDllBoundaryEncodingCodegen() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    const u32 mainId = m.handlers[0].id;
    constexpr u32 kInner = 0x41010101u, kOuter = 0x41010102u;
    AddDataType(m, kInner, "InnerRec", {MakeVar(0x42010101u, "name", abi::sdt_text), MakeVar(0x42010102u, "val", abi::sdt_int)});
    AddDataType(m, kOuter, "OuterRec", {MakeVar(0x42010110u, "tag", abi::sdt_int), MakeVar(0x42010111u, "child", kInner), MakeVar(0x42010112u, "labels", abi::sdt_text, 0, 2)});

    constexpr u32 kUtf8 = 0x0A010010u, kGbk = 0x0A010011u, kU16 = 0x0A010012u, kAnsi = 0x0A010013u;
    constexpr u32 kGbkSt = 0x0A010201u, kU16St = 0x0A010202u, kGbkAll = 0x0A010203u;
    AddDll(m, kUtf8, "Utf8Echo", abi::sdt_text, {{0x05010100u, abi::sdt_text, 0}, {0x05010109u, kOuter, 2}, {0x0501010Au, abi::sdt_text, 8}}, "kernel32.dll");
    AddDll(m, kGbk, "GbkTransform", abi::sdt_text, {{0x05010101u, abi::sdt_text, 0}, {0x05010102u, abi::sdt_text, 2}}, "kernel32.dll");
    AddDll(m, kU16, "Utf16Transform", abi::sdt_text, {{0x05010103u, abi::sdt_text, 0}}, "kernel32.dll");
    AddDll(m, kAnsi, "AnsiEcho", abi::sdt_text, {{0x05010104u, abi::sdt_text, 0}}, "kernel32.dll");
    AddDll(m, kGbkSt, "GbkStructApi", abi::sdt_int, {{0x05010211u, kOuter, 2}, {0x05010212u, kOuter, 8}, {0x05010213u, abi::sdt_text, 8}});
    AddDll(m, kU16St, "U16StructApi", abi::sdt_int, {{0x05010221u, kOuter, 2}, {0x05010222u, abi::sdt_text, 8}});
    AddDll(m, kGbkAll, "GbkAllApi", abi::sdt_int, {{0x05010231u, abi::sdt_all, 0}, {0x05010232u, abi::sdt_all, 2}, {0x05010233u, abi::sdt_all, 0}, {0x05010234u, abi::sdt_all, 2}});

    auto& h = m.handlers[0];
    h.localVariables = {
        MakeVar(0x05010301u, "r", kOuter), MakeVar(0x05010302u, "ra", kOuter, 0, 2),
        MakeVar(0x05010303u, "s", abi::sdt_text), MakeVar(0x05010304u, "sa", abi::sdt_text, 0, 2),
    };

    // 默认 UTF-8 零转码开销
    SetStatements(h, {CallStmt(kUtf8, 0xFFFDu, {VarRef(0x05010303u), VarRef(0x05010301u), VarRef(0x05010304u)})});
    const auto u8Ir = Emit(m, env.libs(), {mainId}).llvmModule;
    CHECK(!Has(u8Ir, "@easy_dll_utf8_to_cp") && !Has(u8Ir, "@easy_dll_utf8_to_utf16") && !Has(u8Ir, "call void @easy_dll_scratch_track("));

    // GBK / UTF-16（含参数覆盖）/ ANSI / 嵌套结构 / 数组 / SDT_ALL 在 x86 & x64 均完整生成转码辅助
    SetStatements(h, {
        CallStmt(kGbk, 0xFFFDu, {VarRef(0x05010303u), VarRef(0x05010303u)}),
        CallStmt(kU16, 0xFFFDu, {VarRef(0x05010303u)}),
        CallStmt(kAnsi, 0xFFFDu, {VarRef(0x05010303u)}),
        CallStmt(kGbkSt, 0xFFFDu, {VarRef(0x05010301u), VarRef(0x05010302u), VarRef(0x05010304u)}),
        CallStmt(kU16St, 0xFFFDu, {VarRef(0x05010301u), VarRef(0x05010304u)}),
        CallStmt(kGbkAll, 0xFFFDu, {VarRef(0x05010303u), VarRef(0x05010303u), VarRef(0x05010304u), VarRef(0x05010301u)}),
    });
    eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
    attrs.Add({.targetId = kGbk, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "GBK"});
    attrs.Add({.targetId = kU16, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "UTF-16"});
    attrs.Add({.targetId = 0x05010103u, .ownerId = kU16, .targetKind = AttrKind::DllParam, .name = "边界编码", .value = "GBK"});
    attrs.Add({.targetId = kAnsi, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "ANSI"});
    attrs.Add({.targetId = kGbkSt, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "GBK"});
    attrs.Add({.targetId = kU16St, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "UTF-16"});
    attrs.Add({.targetId = kGbkAll, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "GBK"});

    for (bool x64 : {false, true}) {
        const auto ir = Emit(m, env.libs(), {mainId}, x64, &attrs).llvmModule;
        CHECK(Has(ir, "@easy_dll_system_ansi_cp") && Has(ir, "GetLocaleInfoW(i32 2048, i32 536875012,"));
        CHECK(Has(ir, "call i32 @easy_dll_text_min_cap(") && Has(ir, "call ptr @easy_dll_utf8_to_cp(ptr ") && Has(ir, ", i32 936, i32 0)"));
        CHECK(Has(ir, "call ptr @easy_dll_utf8_to_utf16(ptr ") && Has(ir, "call ptr @easy_dll_cp_to_utf8(ptr ") && Has(ir, "call ptr @easy_dll_utf16_to_utf8(ptr "));
        CHECK(Has(ir, ", i32 0, i32 0)") && Has(ir, "call void @easy_dll_scratch_track(") && Has(ir, "call void @easy_free_dll_scratch("));
        CHECK(Has(ir, "call ptr @easy_dll_text_array_utf8_to_native(ptr ") && Has(ir, ", i32 936)") && Has(ir, ", i32 1200)"));
        CHECK(Has(ir, "call void @easy_dll_text_array_writeback_and_free(ptr ") && Has(ir, "call void @easy_boundary_free_text("));
    }

    // 大小写无关 ASCII 别名（@BOUNDARY_ENCODING / @FALLIBLE）
    {
        abi::lib_data_type_element errFields[4]{};
        errFields[0].m_dtType = abi::sdt_int; errFields[1].m_dtType = errFields[2].m_dtType = errFields[3].m_dtType = abi::sdt_text;
        abi::lib_data_type_info ert53[53]{};
        for (auto& t : ert53) t.m_dwState = abi::DataTypeState::Error;
        ert53[52].m_szName = "错误信息"; ert53[52].m_szEgName = "ErrorInfo"; ert53[52].m_dwState = abi::DataTypeState::None;
        ert53[52].m_nElementCount = 4; ert53[52].m_pElementBegin = errFields;
        abi::lib_info ertErr = env.ertLib; ertErr.m_nDataTypeCount = 53; ertErr.m_pDataType = ert53;

        SetStatements(h, {CallStmt(kAnsi, 0xFFFDu, {VarRef(0x05010303u)})});
        eobjparse::sections::ExtendedAttributes a2; a2.present = true;
        a2.Add({.targetId = kAnsi, .targetKind = AttrKind::DllCommand, .name = "BOUNDARY_ENCODING", .value = "gbk"});
        a2.Add({.targetId = mainId, .targetKind = AttrKind::Handler, .name = "FALLIBLE", .value = "TRUE"});
        const auto ir = Emit(m, {&ertErr, &env.thirdLib, &env.win32Lib}, {mainId}, false, &a2).llvmModule;
        CHECK(Has(ir, ", i32 936, i32 0)") && Has(ir, "@easy_method_04010001(ptr %__err_out)"));
    }
}

// 非 UTF-8 支持库自动边界转码（命令/数组/SDT_ALL/嵌套结构/字体读写/MFreeSafe/ABA 安全事件写回/多代码页/Linux跳过）
void TestNonUtf8LibraryAutomaticBoundaryTranscoding() {
    SyntheticEnv env;
    abi::arg_info textArgs[2]{}, arrArgs[2]{}, allArgs[2]{};
    textArgs[0].m_szName = "in_s"; textArgs[1].m_szName = "out_s";
    arrArgs[0].m_szName = "arr_in"; arrArgs[1].m_szName = "arr_ref";
    allArgs[0].m_szName = "any_in"; allArgs[1].m_szName = "any_ref";
    textArgs[0].m_dtType = textArgs[1].m_dtType = abi::sdt_text; textArgs[1].m_dwState = abi::ArgState::ReceiveVar;
    arrArgs[0].m_dtType = arrArgs[1].m_dtType = abi::sdt_text; arrArgs[0].m_dwState = abi::ArgState::ReceiveArrayData; arrArgs[1].m_dwState = abi::ArgState::ReceiveVarArray;
    allArgs[0].m_dtType = allArgs[1].m_dtType = abi::sdt_all; allArgs[0].m_dwState = abi::ArgState::ReceiveAllType; allArgs[1].m_dwState = abi::ArgState::ReceiveVar;

    abi::cmd_info gbkCmds[4]{};
    auto setGbk = [&](int i, const char* nm, abi::CommandState st, u32 ret, abi::arg_info* a) {
        gbkCmds[i].m_szName = nm; gbkCmds[i].m_szEgName = nm; gbkCmds[i].m_shtCategory = 1;
        gbkCmds[i].m_wState = st; gbkCmds[i].m_dtRetValType = ret; gbkCmds[i].m_nArgCount = 2; gbkCmds[i].m_pBeginArgInfo = a;
    };
    setGbk(0, "TextInOut", abi::CommandState::None, abi::sdt_text, textArgs);
    setGbk(1, "TextArrayEcho", abi::CommandState::ReturnArray, abi::sdt_text, arrArgs);
    setGbk(2, "AnyEcho", abi::CommandState::None, abi::sdt_all, allArgs);
    setGbk(3, "StructEcho", abi::CommandState::None, abi::sdt_int, allArgs);

    abi::unit_property ctrlProps[10]{};
    for (int i = 0; i < 8; ++i) ctrlProps[i].m_shtType = (i == 4) ? abi::PropertyKind::Text : abi::PropertyKind::Int;
    ctrlProps[8].m_szName = "Caption"; ctrlProps[8].m_shtType = abi::PropertyKind::Text;
    ctrlProps[9].m_szName = "字体"; ctrlProps[9].m_shtType = abi::PropertyKind::Font;

    abi::lib_data_type_info gbkTypes[1]{};
    gbkTypes[0].m_szName = "GbkCtrl"; gbkTypes[0].m_dwState = abi::DataTypeState::WindowUnit;
    gbkTypes[0].m_nPropertyCount = 10; gbkTypes[0].m_pPropertyBegin = ctrlProps;

    abi::lib_info customLib{};
    customLib.m_dwLibFormatVer = abi::lib_format_ver;
    customLib.m_szGuid = "0b4337da651b4b619acf61334a7e8b47";
    customLib.m_nMajorVersion = 1; customLib.m_nCmdCount = 4; customLib.m_pBeginCmdInfo = gbkCmds;
    customLib.m_nDataTypeCount = 1; customLib.m_pDataType = gbkTypes;

    auto runFor = [&](abi::lang lang, bool x64, bool linux) {
        customLib.m_nLanguage = lang;
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id, asmId = m.assemblies[0].id;
        constexpr u32 kIn = 0x41010401u, kOut = 0x41010402u, kEvt = 0x04010499u, kAnyH = 0x04010498u, kFR = 0x04010496u, kFW = 0x04010497u;
        constexpr u32 kCtrl = 0x16010401u, kCtrlT = 0x00020001u, kFontT = 0x00030004u;
        AddDataType(m, kIn, "GbkInner", {MakeVar(0x42010401u, "s", abi::sdt_text)});
        AddDataType(m, kOut, "GbkOuter", {MakeVar(0x42010410u, "c", kIn), MakeVar(0x42010411u, "arr", abi::sdt_text, 0, 2)});

        SetStatements(AddHandler(m, kEvt, asmId, "_OnText", abi::sdt_text, 0,
                                 {MakeVar(0x05010480u, "tv", abi::sdt_text), MakeVar(0x05010481u, "tr", abi::sdt_text, 2), MakeVar(0x05010482u, "ar", abi::sdt_all, 2)}),
                      {CallStmt(1, 0, {VarRef(0x05010480u)})});
        SetStatements(AddHandler(m, kAnyH, asmId, "any_h", abi::sdt_text, 0,
                                 {MakeVar(0x05010470u, "pv", abi::sdt_all), MakeVar(0x05010471u, "pr", abi::sdt_all, 2)}),
                      {CallStmt(1, 0, {CallExpr(2, 1, {VarRef(0x05010470u), VarRef(0x05010471u)})})});
        SetStatements(AddHandler(m, kFR, asmId, "read_font", 0, 0, {}, {MakeVar(0x05010460u, "fs", abi::sdt_text), MakeVar(0x05010461u, "ff", kFontT)}), {
            CallStmt(0, 0, {VarRef(0x05010461u), VarRef(kCtrl, {{10, kCtrlT}})}),
            CallStmt(0, 0, {VarRef(0x05010460u), VarRef(kCtrl, {{10, kCtrlT}, {1, kFontT}})}),
        });
        SetStatements(AddHandler(m, kFW, asmId, "write_font", 0, 0, {}, {MakeVar(0x05010462u, "ws", abi::sdt_text), MakeVar(0x05010463u, "wf", kFontT)}), {
            CallStmt(0, 0, {VarRef(kCtrl, {{10, kCtrlT}}), VarRef(0x05010463u)}),
            CallStmt(0, 0, {VarRef(kCtrl, {{10, kCtrlT}, {1, kFontT}}), VarRef(0x05010462u)}),
        });
        m.handlers[0].localVariables = {MakeVar(0x05010401u, "s", abi::sdt_text), MakeVar(0x05010402u, "sa", abi::sdt_text, 0, 2), MakeVar(0x05010404u, "r", kOut)};
        SetStatements(m.handlers[0], {
            CallStmt(0, 0, {VarRef(0x05010401u), CallExpr(0, 1, {VarRef(0x05010401u), VarRef(0x05010401u)})}),
            CallStmt(0, 0, {VarRef(0x05010402u), CallExpr(1, 1, {VarRef(0x05010402u), VarRef(0x05010402u)})}),
            CallStmt(0, 0, {VarRef(0x05010401u), CallExpr(kAnyH, 0xFFFEu, {VarRef(0x05010401u), VarRef(0x05010401u)})}),
            CallStmt(3, 1, {VarRef(0x05010404u), VarRef(0x05010404u)}),
            CallStmt(0, 0, {VarRef(0x05010401u), VarRef(kCtrl, {{9, kCtrlT}})}),
            CallStmt(0, 0, {VarRef(kCtrl, {{9, kCtrlT}}), VarRef(0x05010401u)}),
            CallStmt(0, 0, {VarRef(0x05010401u), VarRef(kCtrl, {{5, kCtrlT}})}),
            CallStmt(kFR, 0xFFFEu), CallStmt(kFW, 0xFFFEu),
        });

        eobjparse::sections::SystemInfo sys;
        sys.target = linux ? eobjparse::sections::CompileTarget::LinuxConsole : eobjparse::sections::CompileTarget::WindowsConsole;
        sys.charset = easyc::text::Charset::Utf8;
        easyc::projection::Input in{.program = &m}; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
        easyc::codegen::EncodedProgram out;
        out.ids = {mainId, kAnyH, kEvt, kFR, kFW};
        out.units[kCtrl] = {0x52010001u, kCtrl, kCtrlT};
        out.forms.resize(16, 0);
        out.formHandlers.emplace_back(4u, kEvt);
        out.formHandlerUnitTypes.push_back(kCtrlT);
        easyc::codegen::EmitLlvmProgram(m, in, {&env.ertLib, &customLib, &env.win32Lib}, false, out,
                                        false, x64, x64, easyc::codegen::LinkMode::Dynamic,
                                        easyc::codegen::SourceDebug::Disabled, nullptr, linux);
        return out.llvmModule;
    };

    for (bool x64 : {false, true}) {
        const auto ir = runFor(abi::lang::gbk, x64, false);
        CHECK(Has(ir, "call ptr @easy_dll_utf8_to_cp(ptr ") && Has(ir, ", i32 936, i32 0)"));
        CHECK(Has(ir, "call ptr @easy_dll_cp_to_utf8(ptr ") && Has(ir, "call ptr @easy_boundary_text_array_transcode(ptr "));
        CHECK(Has(ir, "call ptr @easy_boundary_mdata_utf8_to_cp(ptr ") && Has(ir, "call void @easy_boundary_mdata_cp_to_utf8_inplace(ptr "));
        CHECK(Has(ir, "call void @easy_boundary_any_transcode_slot(ptr ") && Has(ir, "@easy_rec_transcode_41010402") && Has(ir, "@easy_rec_transcode_41010401"));
        CHECK(Has(ir, "define internal void @easy_method_04010499.event.cp936(") && Has(ir, "ptrtoint ptr @easy_method_04010499.event.cp936 to i64"));
        // 字体读不重复转码，字体写仍转码 UTF-8 -> CP936
        const auto fr = FnBody(ir, "@easy_method_04010496("), fw = FnBody(ir, "@easy_method_04010497(");
        CHECK(Has(fr, "@krnl_MReadProperty(") && !Has(fr, "@easy_dll_cp_to_utf8") && !Has(fr, "@easy_rec_transcode_"));
        CHECK(Has(fw, "@easy_rec_transcode_00030004(") && Has(fw, "@easy_dll_utf8_to_cp(") && Has(fw, "@krnl_WritePropertyNative("));
        // 不可信 .fne 指针走 @krnl_MFreeSafe；事件参考写回按内容比较防 ABA；失败时回退清零首字符
        CHECK(Has(FnBody(ir, "@easy_boundary_free_text("), "call i32 @krnl_MFreeSafe(ptr %p)") && !Has(FnBody(ir, "@easy_boundary_free_text("), "@krnl_MFree("));
        CHECK(Has(FnBody(ir, "@easy_boundary_free_text_array("), "call i32 @krnl_MFreeSafe(ptr %arr)") && Has(ir, "@easy_rec_release_safe_41010402("));
        const auto evt = FnBody(ir, "@easy_method_04010499.event.cp936(");
        CHECK(Has(evt, "call i1 @easy_boundary_cstr_equal(ptr %orig1, ptr %nat1)") && Has(evt, "call i1 @easy_boundary_cstr_equal(ptr %any_orig2, ptr %any_nat2)"));
        CHECK(!Has(evt, "icmp ne ptr %after1, %utf81") && !Has(evt, "icmp eq ptr %any_aft_ptr2, %any_utf82"));
        CHECK(Has(FnBody(ir, "@easy_dll_utf8_to_utf16("), "fail_zero:\n  store i16 0, ptr %buf, align 2"));
        CHECK(Has(FnBody(ir, "@easy_dll_utf8_to_cp("), "fail_zero:\n  store i8 0, ptr %nbuf, align 1"));
    }
    CHECK(Has(runFor(abi::lang::big5, false, false), "@easy_method_04010499.event.cp950("));
    CHECK(Has(runFor(abi::lang::sjis_jp, false, false), "@easy_method_04010499.event.cp932("));
    CHECK(Has(runFor(abi::lang::english, false, false), "@easy_method_04010499.event.cp1252("));
    const auto u8 = runFor(abi::lang::utf8, false, false);
    CHECK(!Has(u8, "@easy_dll_utf8_to_cp") && !Has(u8, ".event.cp") && Has(u8, "@easy_method_04010499.event("));
    const auto lx = runFor(abi::lang::gbk, true, true);
    CHECK(!Has(lx, "@easy_dll_utf8_to_cp") && Has(lx, "@easy_method_04010499.event("));
}

// 子程序 @边界编码 代码生成（GBK/UTF-16/ANSI/UTF-8、spec 指针内建、2 槽跟踪、结构返回别名防重释放、子程序指针包装）
void TestHandlerBoundaryEncodingCodegen() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    const u32 mainId = m.handlers[0].id, asmId = m.assemblies[0].id;
    constexpr u32 kIn = 0x41010501u, kOut = 0x41010502u;
    AddDataType(m, kIn, "HInner", {MakeVar(0x42010501u, "s", abi::sdt_text)});
    AddDataType(m, kOut, "HOuter", {MakeVar(0x42010510u, "c", kIn), MakeVar(0x42010511u, "arr", abi::sdt_text, 0, 2)});

    abi::cmd_info specCmds[4]{};
    specCmds[1].m_szName = "取变量地址"; specCmds[1].m_dtRetValType = abi::sdt_int;
    specCmds[2].m_szName = "取子程序地址"; specCmds[2].m_dtRetValType = abi::sdt_int;
    specCmds[3].m_szName = "取变量数据地址"; specCmds[3].m_dtRetValType = abi::sdt_int;
    abi::lib_info specLib{};
    specLib.m_dwLibFormatVer = abi::lib_format_ver; specLib.m_szGuid = "A512548E76954B6E92C21055517615B0";
    specLib.m_nMajorVersion = 3; specLib.m_nMinorVersion = 1; specLib.m_nLanguage = abi::lang::gbk;
    specLib.m_nCmdCount = 4; specLib.m_pBeginCmdInfo = specCmds;
    m.libraries.push_back(SyntheticEnv::mkLib("spec", "A512548E76954B6E92C21055517615B0", 3, 1));

    const u8 nop[] = {0x90};
    const auto nopStmt = CallStmt(2, 0, {ByteArrayArg(nop)});
    constexpr u32 kGbk = 0x04010510u, kU16 = 0x04010511u, kAnsi = 0x04010512u, kU8 = 0x04010513u, kPtr = 0x04010514u, kRecRet = 0x04010515u;

    SetStatements(AddHandler(m, kGbk, asmId, "gbk_leaf", abi::sdt_text, 0,
                             {MakeVar(0x05010510u, "tv", abi::sdt_text), MakeVar(0x05010511u, "tr", abi::sdt_text, 2),
                              MakeVar(0x05010512u, "ta", abi::sdt_text, 8), MakeVar(0x05010513u, "ar", abi::sdt_all, 2),
                              MakeVar(0x05010514u, "rr", kOut, 2)}, {MakeVar(0x05010515u, "tmp", abi::sdt_text)}), {
        CallStmt(0, 0, {VarRef(0x05010510u), TextArg("中文")}),
        CallStmt(0, 0, {VarRef(0x05010515u), TextArg("中文")}), nopStmt, CallStmt(1, 0, {VarRef(0x05010515u)}),
    });
    SetStatements(AddHandler(m, kU16, asmId, "u16_leaf", abi::sdt_text, 0,
                             {MakeVar(0x05010520u, "tv", abi::sdt_text), MakeVar(0x05010521u, "tr", abi::sdt_text, 2), MakeVar(0x05010522u, "ta", abi::sdt_text, 8)},
                             {MakeVar(0x05010523u, "tmp", abi::sdt_text), MakeVar(0x05010524u, "p", abi::sdt_int)}), {
        CallStmt(0, 0, {VarRef(0x05010523u), TextArg("中文")}),
        CallStmt(0, 0, {VarRef(0x05010524u), CallExpr(3, 3, {VarRef(0x05010520u)})}), nopStmt, CallStmt(1, 0, {VarRef(0x05010523u)}),
    });
    SetStatements(AddHandler(m, kAnsi, asmId, "ansi_leaf", abi::sdt_text, 0, {MakeVar(0x05010530u, "tv", abi::sdt_text)},
                             {MakeVar(0x05010531u, "a", abi::sdt_text), MakeVar(0x05010532u, "b", abi::sdt_text)}), {
        CallStmt(0, 0, {VarRef(0x05010531u), TextArg("ABC")}), CallStmt(0, 0, {VarRef(0x05010532u), TextArg("中文")}),
        nopStmt, CallStmt(1, 0, {VarRef(0x05010532u)}),
    });
    SetStatements(AddHandler(m, kU8, asmId, "u8_leaf", abi::sdt_text, 0, {MakeVar(0x05010540u, "tv", abi::sdt_text)}),
                  {nopStmt, CallStmt(1, 0, {VarRef(0x05010540u)})});
    SetStatements(AddHandler(m, kPtr, asmId, "gbk_ptr", abi::sdt_int, 0, {MakeVar(0x05010550u, "s", abi::sdt_text)}), {nopStmt});
    SetStatements(AddHandler(m, kRecRet, asmId, "gbk_rec", kOut, 0, {MakeVar(0x05010555u, "rr", kOut, 2)}), {nopStmt});
    m.handlers[0].localVariables = {MakeVar(0x05010560u, "fp", abi::sdt_sub_ptr)};
    SetStatements(m.handlers[0], {CallStmt(0, 0, {VarRef(0x05010560u), SubPtrArg(kPtr)})});

    eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
    for (auto [id, enc] : std::vector<std::pair<u32, const char*>>{
             {kGbk, "GBK"}, {kU16, "UTF-16"}, {kAnsi, "ANSI"}, {kU8, "UTF-8"}, {kPtr, "GBK"}, {kRecRet, "GBK"}})
        attrs.Add({.targetId = id, .targetKind = AttrKind::Handler, .name = "边界编码", .value = enc});

    auto libs = env.libs(); libs.push_back(&specLib);
    const auto ir = Emit(m, libs, {mainId, kGbk, kU16, kAnsi, kU8, kPtr, kRecRet}, false, &attrs).llvmModule;

    CHECK(Has(FnBody(ir, "@easy_method_04010510.native_enc("), "store_ftrk"));
    const auto gbkW = FnBody(ir, "@easy_method_04010510(");
    CHECK(Has(gbkW, "@easy_method_04010510.native_enc(") && Has(gbkW, "%w_slot_0 = alloca [2 x ptr]") && Has(gbkW, "w_ftrk_0:"));
    CHECK(Has(gbkW, "@easy_boundary_utf8_to_native(") && Has(gbkW, ", i32 936, i32 ") && Has(gbkW, "@easy_boundary_native_to_utf8("));
    CHECK(Has(gbkW, "@easy_boundary_text_array_transcode(") && Has(gbkW, "@easy_boundary_any_transcode_slot(") && Has(gbkW, "@easy_rec_transcode_41010502(") && Has(gbkW, "%w_ral_"));
    CHECK(Has(ir, "\\D6\\D0\\CE\\C4\\00"));

    const auto u16B = FnBody(ir, "@easy_method_04010511.native_enc(");
    CHECK(Has(u16B, "@easy_empty_utf16") && Has(u16B, "load i16, ptr") && !Has(u16B, "@easy_dyn_call_lib_cmd(i32 3, i32 3"));
    const auto u16W = FnBody(ir, "@easy_method_04010511(");
    CHECK(Has(u16W, ", i32 1200, i32 ") && Has(u16W, ", i32 1200, i1") && Has(ir, "call ptr @easy_boundary_copy_utf16(") && Has(ir, "-N\\87e\\00\\00\", align 2"));

    const auto recW = FnBody(ir, "@easy_method_04010515(");
    CHECK(Has(recW, "%w_ret_rec_al = alloca i1, align 1") && Has(recW, "br i1 %w_is_rec_al, label %w_ret_alias_copy, label %w_ret_dec") && Has(recW, "call ptr @easy_copy_41010502(ptr %w_ret)"));
    CHECK(Has(FnBody(ir, "@easy_method_04010512("), ", i32 0, i32 ") && !Has(ir, "@easy_method_04010513.native_enc"));
    const auto sp = FnBody(ir, "@easy_subptr_04010514(");
    CHECK(Has(sp, "@easy_method_04010514(") && !Has(sp, ".native_enc"));
}

// @对齐长度 C ABI 结构体布局、取数据类型标准尺寸、读自内存 (807)、自定义结构写到内存 (581) 与取变量(数据)地址 (809/810)
void TestStructPackLayoutReadWriteMemAndVarAddr() {
    SyntheticEnv env;

    // 1. @对齐长度 精确尺寸与 LLVM 结构体布局（x86 默认 vs 自然、x64 默认 vs pack(1)/pack(2)、嵌套结构 + 固定数组 + 尾填充）
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kByteInt = 0x410B0001u;     // { byte, int }
        constexpr u32 kIntI64  = 0x410B0002u;     // { int, int64 }
        constexpr u32 kByteI64 = 0x410B0003u;     // { byte, int64 }
        constexpr u32 kBmpHdr  = 0x410B0004u;     // BITMAPFILEHEADER: short, int, short, short, int
        constexpr u32 kTailPad = 0x410B0005u;     // { int, byte }
        constexpr u32 kInPack1 = 0x410B0006u;     // @pack=1 { byte, int } -> 5B, align 1
        constexpr u32 kOutNat  = 0x410B0007u;     // @对齐长度=自然 { byte, InPack1[2], int } -> 1 + 10 + 1(pad) + 4 = 16B
        constexpr u32 kInNat   = 0x410B0008u;     // @对齐长度=自然 { byte, int } -> 8B, align 4
        constexpr u32 kOutP2   = 0x410B0009u;     // @对齐长度=2 { byte, InNat } -> 1 + 1(pad) + 8 = 10B
        constexpr u32 kDllNat  = 0x0A0B0001u;

        AddDataType(m, kByteInt, "ByteInt", {MakeVar(0x350B0001u, "a", abi::sdt_byte), MakeVar(0x350B0002u, "b", abi::sdt_int)});
        AddDataType(m, kIntI64, "IntI64", {MakeVar(0x350B0003u, "a", abi::sdt_int), MakeVar(0x350B0004u, "b", abi::sdt_int64)});
        AddDataType(m, kByteI64, "ByteI64", {MakeVar(0x350B0005u, "a", abi::sdt_byte), MakeVar(0x350B0006u, "b", abi::sdt_int64)});
        AddDataType(m, kBmpHdr, "BmpHdr", {
            MakeVar(0x350B0007u, "bfType", abi::sdt_short),
            MakeVar(0x350B0008u, "bfSize", abi::sdt_int),
            MakeVar(0x350B0009u, "bfRes1", abi::sdt_short),
            MakeVar(0x350B000Au, "bfRes2", abi::sdt_short),
            MakeVar(0x350B000Bu, "bfOff", abi::sdt_int),
        });
        AddDataType(m, kTailPad, "TailPad", {MakeVar(0x350B000Cu, "a", abi::sdt_int), MakeVar(0x350B000Du, "b", abi::sdt_byte)});
        AddDataType(m, kInPack1, "InPack1", {MakeVar(0x350B000Eu, "a", abi::sdt_byte), MakeVar(0x350B000Fu, "b", abi::sdt_int)});
        AddDataType(m, kOutNat, "OutNat", {
            MakeVar(0x350B0010u, "tag", abi::sdt_byte),
            MakeVar(0x350B0011u, "items", kInPack1, 0, 2),
            MakeVar(0x350B0012u, "tail", abi::sdt_int),
        });
        AddDataType(m, kInNat, "InNat", {MakeVar(0x350B0013u, "a", abi::sdt_byte), MakeVar(0x350B0014u, "b", abi::sdt_int)});
        AddDataType(m, kOutP2, "OutP2", {MakeVar(0x350B0015u, "a", abi::sdt_byte), MakeVar(0x350B0016u, "in", kInNat)});
        AddDll(m, kDllNat, "TakeIntI64", abi::sdt_int, {{0x0A0B0101u, kIntI64, 2}});

        m.handlers[0].localVariables = {
            MakeVar(0x250B0001u, "s0", abi::sdt_int), MakeVar(0x250B0002u, "s1", abi::sdt_int),
            MakeVar(0x250B0003u, "s2", abi::sdt_int), MakeVar(0x250B0004u, "s3", abi::sdt_int),
            MakeVar(0x250B0005u, "s4", abi::sdt_int), MakeVar(0x250B0006u, "s5", abi::sdt_int),
            MakeVar(0x250B0007u, "s6", abi::sdt_int), MakeVar(0x250B0008u, "r_ii64", kIntI64),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(0x250B0001u), CallExpr(688u, 0u, {TextArg("ByteInt")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0002u), CallExpr(688u, 0u, {TextArg("IntI64")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0003u), CallExpr(688u, 0u, {TextArg("ByteI64")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0004u), CallExpr(688u, 0u, {TextArg("BmpHdr")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0005u), CallExpr(688u, 0u, {TextArg("TailPad")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0006u), CallExpr(688u, 0u, {TextArg("OutNat")})}),
            CallStmt(0u, 0u, {VarRef(0x250B0007u), CallExpr(688u, 0u, {TextArg("OutP2")})}),
            CallStmt(kDllNat, 0xFFFDu, {VarRef(0x250B0008u)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });

        // 无 @对齐长度：Win32 x86 保持 pack(1) 兼容，Win64 保持自然对齐
        const auto irDef86 = Emit(m, env.libs(), {mainId}, /*x64=*/false).llvmModule;
        const auto def86 = FnBody(irDef86, "@easy_method_04010001(");
        CHECK(Has(def86, "store i32 5, ptr %v0") &&
              Has(def86, "store i32 12, ptr %v1") &&
              Has(def86, "store i32 9, ptr %v2") &&
              Has(def86, "store i32 14, ptr %v3") &&
              Has(def86, "store i32 5, ptr %v4") &&
              !Has(def86, "%dll_record"));

        const auto irDef64 = Emit(m, env.libs(), {mainId}, /*x64=*/true).llvmModule;
        const auto def64 = FnBody(irDef64, "@easy_method_04010001(");
        CHECK(Has(def64, "store i32 8, ptr %v0") &&
              Has(def64, "store i32 16, ptr %v1") &&
              Has(def64, "store i32 16, ptr %v2") &&
              Has(def64, "store i32 16, ptr %v3") &&
              Has(def64, "store i32 8, ptr %v4") &&
              Has(def64, "alloca <{i32, [4 x i8], i64}>, align 8"));

        // 带 @对齐长度：Win32 x86 显式自然对齐 + Win64 pack(1)/pack(2) + 嵌套结构与固定数组
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add({.targetId = kByteInt, .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kIntI64,  .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kByteI64, .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "1"});
        attrs.Add({.targetId = kBmpHdr,  .targetKind = AttrKind::DataType, .name = "pack",     .value = "2"});
        attrs.Add({.targetId = kTailPad, .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kInPack1, .targetKind = AttrKind::DataType, .name = "pack",     .value = "1"});
        attrs.Add({.targetId = kOutNat,  .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kInNat,   .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kOutP2,   .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "2"});

        for (bool x64 : {false, true}) {
            const auto irPack = Emit(m, env.libs(), {mainId}, x64, &attrs).llvmModule;
            const auto fn = FnBody(irPack, "@easy_method_04010001(");
            CHECK(Has(fn, "store i32 8, ptr %v0") &&
                  Has(fn, "store i32 16, ptr %v1") &&
                  Has(fn, "store i32 9, ptr %v2") &&
                  Has(fn, "store i32 14, ptr %v3") &&
                  Has(fn, "store i32 8, ptr %v4") &&
                  Has(fn, "store i32 16, ptr %v5") &&
                  Has(fn, "store i32 10, ptr %v6") &&
                  Has(fn, "alloca <{i32, [4 x i8], i64}>, align 8") &&
                  Has(fn, "getelementptr <{i32, [4 x i8], i64}>, ptr %dll_record") &&
                  Has(fn, ", i32 0, i32 2") &&
                  Has(fn, "call void @llvm.memset.p0.i32(ptr %dll_record"));
        }
    }

    // 2. 读自内存 (807) 与 写到内存 (581) LLVM IR 生成（单结构/结构数组/嵌套结构/POD标量/字节数组/字节集/cap截断/非法目标报错）
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kInner = 0x410B0101u, kOuter = 0x410B0102u;
        AddDataType(m, kInner, "MemInner", {MakeVar(0x350B0101u, "b", abi::sdt_byte), MakeVar(0x350B0102u, "n", abi::sdt_int)});
        AddDataType(m, kOuter, "MemOuter", {MakeVar(0x350B0103u, "tag", abi::sdt_byte), MakeVar(0x350B0104u, "in", kInner)});

        constexpr u32 kPtrVar = 0x250B0101u, kRecVar = 0x250B0102u, kArrVar = 0x250B0103u;
        constexpr u32 kIntVar = 0x250B0104u, kDblVar = 0x250B0105u, kBArrVar = 0x250B0106u;
        constexpr u32 kBinVar = 0x250B0107u, kOkVar = 0x250B0108u, kCapVar = 0x250B0109u;
        m.handlers[0].localVariables = {
            MakeVar(kPtrVar, "p", abi::sdt_ptr),
            MakeVar(kRecVar, "rec", kOuter),
            MakeVar(kArrVar, "arr", kOuter, 0, 3),
            MakeVar(kIntVar, "iv", abi::sdt_int),
            MakeVar(kDblVar, "dv", abi::sdt_double),
            MakeVar(kBArrVar, "ba", abi::sdt_byte, 0, 8),
            MakeVar(kBinVar, "bin", abi::sdt_bin),
            MakeVar(kOkVar, "ok", abi::sdt_bool),
            MakeVar(kCapVar, "cap", abi::sdt_int),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kOkVar), CallExpr(807u, 0u, {VarRef(kPtrVar), VarRef(kRecVar)})}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kRecVar), VarRef(kCapVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kArrVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kArrVar), VarRef(kCapVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kIntVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kDblVar), VarRef(kCapVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kBArrVar), VarRef(kCapVar)}),
            CallStmt(807u, 0u, {VarRef(kPtrVar), VarRef(kBinVar), VarRef(kCapVar)}),
            CallStmt(581u, 0u, {VarRef(kRecVar), VarRef(kPtrVar)}),
            CallStmt(581u, 0u, {VarRef(kRecVar), VarRef(kPtrVar), VarRef(kCapVar)}),
            CallStmt(581u, 0u, {VarRef(kArrVar), VarRef(kPtrVar)}),
            CallStmt(581u, 0u, {VarRef(kArrVar), VarRef(kPtrVar), VarRef(kCapVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });

        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add({.targetId = kInner, .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});
        attrs.Add({.targetId = kOuter, .targetKind = AttrKind::DataType, .name = "对齐长度", .value = "自然"});

        for (bool x64 : {false, true}) {
            const auto ir = Emit(m, env.libs(), {mainId}, x64, &attrs).llvmModule;
            const auto fn = FnBody(ir, "@easy_method_04010001(");
            // Outer layout: <{i8, [3 x i8], <{i8, [3 x i8], i32}>}> (12B, align 4)
            CHECK(Has(fn, "<{i8, [3 x i8], <{i8, [3 x i8], i32}>}>"));
            CHECK(Has(fn, "%rm_rec_tmp") && Has(fn, "%wm_rec_tmp"));
            CHECK(Has(fn, "call void @easy_new_410B0102(ptr %v1)"));
            CHECK(Has(fn, "mul i32 ") && Has(fn, ", 12"));
            CHECK(Has(fn, "call ptr @krnl_MMalloc(i32 ") && Has(fn, "call void @krnl_MFree(ptr "));
            CHECK(Has(fn, "call void @llvm.memset.p0.i32(") && Has(fn, "call void @llvm.memcpy.p0.p0.i32("));
            CHECK(Has(fn, "rm_pod_part") && Has(fn, "rm_bin_alloc") && Has(fn, "rm_parr_live"));
            CHECK(!Has(fn, "easy_dyn_call_lib_cmd(i32 0, i32 581,"));
            CHECK(!Has(fn, "easy_dyn_call_lib_cmd(i32 0, i32 807,"));
        }

        // 非变量目标传给 读自内存 在代码生成阶段抛出 CompilationError(10051)
        auto mBad = env.makeBaseModel();
        mBad.handlers[0].localVariables = {MakeVar(kPtrVar, "p", abi::sdt_ptr)};
        SetStatements(mBad.handlers[0], {
            CallStmt(807u, 0u, {VarRef(kPtrVar), NumArg(99)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        bool got10051 = false;
        try {
            (void)Emit(mBad, env.libs(), {mainId});
        } catch (const std::exception& e) {
            got10051 = Has(e.what(), "10051");
        }
        CHECK(got10051);
    }

    // 3. 非自定义数据类型调用 写到内存 (581) 保持原运行时 krnln_fnWriteMem 路径不变
    {
        std::vector<abi::cmd_info> bigCmds(582);
        for (int i = 0; i < 3; ++i) bigCmds[i] = env.coreCmds[i];
        abi::arg_info wmArgs[3]{};
        wmArgs[0].m_dtType = abi::sdt_all; wmArgs[0].m_dwState = abi::ArgState::ReceiveAllType;
        wmArgs[1].m_dtType = abi::sdt_int_ptr; wmArgs[1].m_dwState = abi::ArgState::None;
        wmArgs[2].m_dtType = abi::sdt_int; wmArgs[2].m_dwState = abi::ArgState::DefaultValueEmpty;
        bigCmds[581].m_szName = "写到内存"; bigCmds[581].m_szEgName = "WriteMem";
        bigCmds[581].m_shtCategory = 18; bigCmds[581].m_nArgCount = 3; bigCmds[581].m_pBeginArgInfo = wmArgs;
        abi::lib_info ert582 = env.ertLib;
        ert582.m_nCmdCount = 582;
        ert582.m_pBeginCmdInfo = bigCmds.data();

        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        m.handlers[0].localVariables = {MakeVar(0x250B0201u, "x", abi::sdt_int), MakeVar(0x250B0202u, "p", abi::sdt_ptr)};
        SetStatements(m.handlers[0], {
            CallStmt(581u, 0u, {VarRef(0x250B0201u), VarRef(0x250B0202u)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto irWm = Emit(m, {&ert582, &env.thirdLib, &env.win32Lib}, {mainId}).llvmModule;
        const auto fn = FnBody(irWm, "@easy_method_04010001(");
        CHECK(Has(fn, "call void @easy_dyn_call_lib_cmd(i32 0, i32 581,"));
    }

    // 4. 取变量地址 (809) 与 取变量数据地址 (810) 与 取地址 (689) / 取数据地址 (690) IR 一致（x86 & x64）
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kInt = 0x250B0301u, kTxt = 0x250B0302u, kBin = 0x250B0303u, kArr = 0x250B0304u;
        constexpr u32 kP1 = 0x250B0311u, kP2 = 0x250B0312u, kP3 = 0x250B0313u, kP4 = 0x250B0314u;
        m.handlers[0].localVariables = {
            MakeVar(kInt, "i", abi::sdt_int),
            MakeVar(kTxt, "s", abi::sdt_text),
            MakeVar(kBin, "b", abi::sdt_bin),
            MakeVar(kArr, "a", abi::sdt_int, 0, 4),
            MakeVar(kP1, "p1", abi::sdt_ptr),
            MakeVar(kP2, "p2", abi::sdt_ptr),
            MakeVar(kP3, "p3", abi::sdt_ptr),
            MakeVar(kP4, "p4", abi::sdt_ptr),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kP1), CallExpr(809u, 0u, {VarRef(kInt)})}),
            CallStmt(0u, 0u, {VarRef(kP2), CallExpr(810u, 0u, {VarRef(kTxt)})}),
            CallStmt(0u, 0u, {VarRef(kP3), CallExpr(810u, 0u, {VarRef(kBin)})}),
            CallStmt(0u, 0u, {VarRef(kP4), CallExpr(810u, 0u, {VarRef(kArr)})}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        for (bool x64 : {false, true}) {
            const auto irAddr = Emit(m, env.libs(), {mainId}, x64).llvmModule;
            const auto fn = FnBody(irAddr, "@easy_method_04010001(");
            const char* pTy = x64 ? "to i64" : "to i32";
            CHECK(Has(fn, std::string("ptrtoint ptr %v0 ") + pTy));
            CHECK(Has(fn, "@easy_empty_text") && Has(fn, "@easy_binary_or_empty") && Has(fn, "@easy_array_length"));
            CHECK(!Has(fn, "easy_dyn_call_lib_cmd(i32 0, i32 809,") && !Has(fn, "easy_dyn_call_lib_cmd(i32 0, i32 810,"));
        }
    }
}

} // namespace easyc::tests::codegen
