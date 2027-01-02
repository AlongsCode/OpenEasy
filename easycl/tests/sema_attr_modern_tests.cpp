// 语义检查回归测试：JSON 下标检查、扩展属性 Schema 校验（含 @对齐长度/@调用约定/@静态调用）与子程序 @边界编码 检查。

#include "sema_test_helpers.hpp"

namespace easyc::tests::sema {

// JSON 下标检查：JSON 支持文本与负索引、禁 0；普通数组严禁文本和负索引
void TestJsonSubscriptGating() {
    auto textIdx = [](const char* s) {
        edk::bytes b{Tb(Tok::ArrayIndexBegin), Tb(Tok::TextLiteral)};
        const u32 len = static_cast<u32>(std::strlen(s));
        AppendU32(b, len);
        b.insert(b.end(), reinterpret_cast<const u8*>(s), reinterpret_cast<const u8*>(s) + len);
        return b;
    };
    auto numIdx = [](double v) {
        edk::bytes b{Tb(Tok::ArrayIndexBegin)};
        const auto n = Number(v);
        b.insert(b.end(), n.begin(), n.end());
        return b;
    };
    auto refWith = [](u32 id, std::initializer_list<edk::bytes> accs) {
        edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
        AppendU32(out, id);
        for (const auto& a : accs) out.insert(out.end(), a.begin(), a.end());
        out.push_back(Tb(Tok::ReferenceEnd));
        return out;
    };

    constexpr u32 kJsonId = 0x25010020u, kArrId = 0x25010021u;
    auto run = [&](edk::bytes lhs, const char* expectedCode) {
        auto f = MakeFixture({CallStmt(52, {std::move(lhs), Number(1)})});
        f.model.handlers[0].localVariables.push_back(MakeVar(kJsonId, "j", edk::abi::kJsonDataType));
        auto arr = MakeVar(kArrId, "a", easyc::program::TypeId(easyc::program::BuiltinType::Int));
        arr.dimensions = 1;
        arr.arrayBounds = {3};
        f.model.handlers[0].localVariables.push_back(arr);
        const auto res = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        if (!expectedCode) CHECK(res.ok());
        else CHECK(!res.ok() && HasDiag(res.diagnostics, expectedCode));
    };
    run(refWith(kJsonId, {textIdx("users"), numIdx(-1.0), textIdx("age")}), nullptr);
    run(refWith(kArrId, {textIdx("abc")}), "10032");
    run(refWith(kArrId, {numIdx(-1.0)}), "10037");
    run(refWith(kJsonId, {numIdx(0.0)}), "10037");
}

// 扩展属性严格校验：edk::attrs 解析器 + 内置/库 Schema + 定时器/静态局部变量/非 Windows 限制
void TestExtendedAttributeSchemaValidation() {
    using namespace edk::attrs;
    CHECK(try_parse_bool_attr_value("真") == true && try_parse_bool_attr_value("假") == false);
    CHECK(try_parse_bool_attr_value("TRUE") == true && try_parse_bool_attr_value("false") == false);
    CHECK(try_parse_bool_attr_value("1") == true && try_parse_bool_attr_value("0") == false);
    CHECK(try_parse_bool_attr_value("Yes") == true && try_parse_bool_attr_value("NO") == false);
    CHECK(!try_parse_bool_attr_value("").has_value() && try_parse_bool_attr_value("", true) == true);
    CHECK(!try_parse_bool_attr_value("notabool", true).has_value() && !parse_bool_attr_value("abc", true));
    CHECK(try_parse_int_attr_value("\"1000\"", true) == 1000 && !try_parse_int_attr_value("0", true).has_value());
    CHECK(try_parse_int_attr_value("-5", false) == -5 && !try_parse_int_attr_value("123x", false).has_value());
    CHECK(validate_enum_attr_value("gbk", "UTF-8|GBK|UTF-16|ANSI") && !validate_enum_attr_value("BAD", "UTF-8|GBK|UTF-16|ANSI"));
    CHECK(validate_route_path_attr_value("/api/v1/users/:id") && !validate_route_path_attr_value("noslash") && !validate_route_path_attr_value("/api/bad path"));
    CHECK(validate_range_attr_value("1..100") && validate_range_attr_value("-10..10") && validate_range_attr_value("0.5,3.5") && validate_range_attr_value("5..5"));
    for (const char* bad : {"100..1", "bad", "0...5", "-1...5", "1..2.", ".5..1", "1.2.3..5", "1.,2"})
        CHECK(!validate_range_attr_value(bad));

    const auto* be = find_builtin_attr_schema("边界编码");
    CHECK(be && find_builtin_attr_schema("boundary_encoding") == be && find_builtin_attr_schema("encoding") == be);
    CHECK(HasTarget(be->target_mask, TargetMask::DllCommand) &&
          HasTarget(be->target_mask, TargetMask::DllParam) &&
          HasTarget(be->target_mask, TargetMask::Handler));

    ProgramModel m;
    easyc::program::Assembly mainAsm; mainAsm.id = 0x09010001u; mainAsm.name = "程序集1";
    easyc::program::Assembly clsAsm; clsAsm.id = 0x49010002u; clsAsm.name = "类1";
    auto mkH = [](u32 id, u32 asmId, const char* name) {
        easyc::program::Handler h; h.id = id; h.assembly = asmId; h.name = name; return h;
    };
    auto hMain = mkH(0x04010001u, mainAsm.id, "_启动子程序");
    auto staticLoc = MakeVar(0x25010099u, "静态计数", edk::abi::sdt_int, 1u);
    hMain.localVariables.push_back(staticLoc);
    auto hTimerOk = mkH(0x04010002u, mainAsm.id, "定时好");
    auto hTimerParam = mkH(0x04010003u, mainAsm.id, "定时带参");
    hTimerParam.argumentVariables.push_back(MakeVar(0x05010010u, "x", edk::abi::sdt_int));
    auto hClsMethod = mkH(0x04010004u, clsAsm.id, "类定时");
    mainAsm.members = {hMain.id, hTimerOk.id, hTimerParam.id};
    clsAsm.members = {hClsMethod.id};
    m.assemblies = {mainAsm, clsAsm};
    m.handlers = {hMain, hTimerOk, hTimerParam, hClsMethod};
    m.globals = {MakeVar(0x05010001u, "全局A", edk::abi::sdt_int)};

    easyc::program::DataType dt;
    dt.id = 0x41010001u; dt.name = "用户";
    auto fld = MakeVar(0x15010001u, "姓名", edk::abi::sdt_text);
    dt.memberList = {fld}; dt.memberCount = 1;
    dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
    m.dataTypes = {dt};

    easyc::program::DllCommand dll;
    dll.id = 0x0A010001u; dll.name = "lstrlenA"; dll.library = "kernel32.dll"; dll.api = "lstrlenA";
    dll.returnType = edk::abi::sdt_int;
    auto dp = MakeVar(0x05010020u, "s", edk::abi::sdt_text);
    dll.parameterList = {dp}; dll.parameterCount = 1;
    dll.parametersRaw = eobjparse::sections::EncodeVariables(dll.parameterList, easyc::text::Charset::Utf8);
    m.dllCommands = {dll};

    // 合法属性通过并收集 timerRoots；非 Windows 拒非 UTF-8 @边界编码 (10244)
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "3000"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", "真"));
        attrs.Add(MakeAttr(hTimerOk.id, 0, AttrKind::Handler, "定时执行", "500"));
        attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "边界编码", "GBK"));
        attrs.Add(MakeAttr(dp.id, dll.id, AttrKind::DllParam, "边界编码", "UTF-16"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "JSON名", "user_name"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "范围", "1..64"));
        std::vector<u32> timerRoots;
        CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8, {}, true, &timerRoots).empty());
        CHECK(timerRoots.size() == 1 && timerRoots[0] == hTimerOk.id);
        CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8, {}, false), "10244"));
    }
    // 非法值/目标错配/重复/定时器签名/静态局部变量/支持库 Schema 错误与未知属性警告
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "abc"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "-5"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", "abc"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "边界编码", "GBK"));
        attrs.Add(MakeAttr(m.globals[0].id, 0, AttrKind::Global, "异步", "真"));
        attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "边界编码", "BAD"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "JSON名", ""));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "范围", "bad"));
        attrs.Add(MakeAttr(hTimerOk.id, 0, AttrKind::Handler, "定时执行", "abc"));
        attrs.Add(MakeAttr(hTimerParam.id, 0, AttrKind::Handler, "定时执行", "100"));
        attrs.Add(MakeAttr(hClsMethod.id, 0, AttrKind::Handler, "定时执行", "100"));
        attrs.Add(MakeAttr(staticLoc.id, hMain.id, AttrKind::Local, "边界编码", "GBK"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超食", "100"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "请求方法", "BADMETHOD"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "请求路由", "noslash"));

        std::vector<easyc::project::LibraryAttrSchema> libSchemas = {
            {"请求方法", "Method", "GET", "GET|POST", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::Enum), Raw(SchemaFlags::Repeatable)},
            {"请求路由", "Route", "/", "", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::RoutePath), Raw(SchemaFlags::Repeatable)},
        };
        easyc::projection::Input input{.program = &m};
        input.extendedAttributes = &attrs;
        input.libraryAttrSchemas = libSchemas;
        const auto r = easyc::semantics::CheckProgram(m, easyc::text::Charset::Utf8,
            {.compileInput = &input});
        CHECK(!r.ok());
        for (const char* code : {"10230", "10231", "10232", "10241", "10242", "10243", "10246"})
            CHECK(HasDiag(r.diagnostics, code));
        CHECK(HasDiag(r.diagnostics, easyc::semantics::kExtendedAttrWarning, easyc::Severity::Warning));
    }
    // 仅含未知属性时只告警不阻断
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "自定义元数据", "hello"));
        easyc::projection::Input input{.program = &m};
        input.extendedAttributes = &attrs;
        const auto r = easyc::semantics::CheckProgram(m, easyc::text::Charset::Utf8,
            {.compileInput = &input});
        CHECK(r.ok() && HasDiag(r.diagnostics, easyc::semantics::kExtendedAttrWarning, easyc::Severity::Warning));
    }

    // @对齐长度 / @pack 扩展属性 Schema 与解析校验
    {
        const auto* pk = find_builtin_attr_schema("对齐长度");
        CHECK(pk && find_builtin_attr_schema("pack") == pk && find_builtin_attr_schema("PACK") == pk);
        CHECK(pk && pk->target_mask == Raw(TargetMask::DataType));
        CHECK(try_parse_struct_pack("自然") == StructPackMode::Natural);
        CHECK(try_parse_struct_pack("1") == StructPackMode::Pack1);
        CHECK(try_parse_struct_pack("2") == StructPackMode::Pack2);
        CHECK(try_parse_struct_pack("4") == StructPackMode::Pack4);
        CHECK(try_parse_struct_pack("8") == StructPackMode::Pack8);
        CHECK(try_parse_struct_pack("16") == StructPackMode::Pack16);
        CHECK(!try_parse_struct_pack("3").has_value() && !try_parse_struct_pack("abc").has_value());
        CHECK(struct_pack_limit(StructPackMode::Default, false) == 1u);
        CHECK(struct_pack_limit(StructPackMode::Default, true) == 0u);
        CHECK(struct_pack_limit(StructPackMode::Natural, false) == 0u);
        CHECK(struct_pack_limit(StructPackMode::Pack2, true) == 2u);

        // 合法值：自然 / 1 / 2 / 4 / 8 / 16 / 空值 + 英文别名 pack
        for (const char* val : {"自然", "1", "2", "4", "8", "16", ""}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", val));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "pack", "2"));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        // 非法值 3 / abc -> 10243
        for (const char* bad : {"3", "abc"}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", bad));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10243"));
        }
        // 目标错配（标注在子程序上）-> 10241
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "对齐长度", "4"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10241"));
        }
        // 重复标注在同一自定义数据类型 -> 10242
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", "1"));
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "pack", "4"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10242"));
        }
    }

    // 第三方支持库 v2 挂钩属性（带 hookCmdSlot / hookFlags / libraryIndex）语义校验
    {
        std::vector<easyc::project::LibraryAttrSchema> hookSchemas = {
            {"gRPC服务", "grpc_service", "", "", Raw(TargetMask::Assembly), static_cast<u8>(ValueKind::String),
             Raw(SchemaFlags::Required), edk::attrs::kNoHookCmdSlot, 0u, 1u},
            {"gRPC方法", "grpc_method", "", "", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::RoutePath),
             Raw(SchemaFlags::Required), 1, Raw(HookFlags::StartupRegister | HookFlags::PassOwnerAttrs), 1u},
            {"数据表", "table", "", "", Raw(TargetMask::DataType), static_cast<u8>(ValueKind::String),
             Raw(SchemaFlags::Required), 1, Raw(HookFlags::StartupRegister | HookFlags::CollectStruct), 1u},
        };
        eobjparse::sections::ExtendedAttributes okAttrs; okAttrs.present = true;
        okAttrs.Add(MakeAttr(mainAsm.id, 0, AttrKind::Assembly, "gRPC服务", "demo.UserService"));
        okAttrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "gRPC方法", "/demo.UserService/GetUser"));
        okAttrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "数据表", "users"));
        CHECK(easyc::semantics::CheckExtendedAttributes(m, &okAttrs, easyc::text::Charset::Utf8, hookSchemas).empty());

        eobjparse::sections::ExtendedAttributes badAttrs; badAttrs.present = true;
        badAttrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "gRPC方法", "/bad/target"));
        badAttrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "gRPC方法", "no_leading_slash"));
        const auto diags = easyc::semantics::CheckExtendedAttributes(m, &badAttrs, easyc::text::Charset::Utf8, hookSchemas);
        CHECK(HasDiag(diags, "10241") && HasDiag(diags, "10243"));
    }

    // @调用约定 / @calling_convention 扩展属性 Schema、别名解析与冲突校验
    {
        const auto* ccSchema = find_builtin_attr_schema("调用约定");
        CHECK(ccSchema && find_builtin_attr_schema("calling_convention") == ccSchema);
        CHECK(matches_attr_name("调用约定", "calling_convention", "call_conv") &&
              matches_attr_name("调用约定", "calling_convention", "callconv") &&
              matches_attr_name("调用约定", "calling_convention", "cc"));
        CHECK(ccSchema && ccSchema->target_mask == (Raw(TargetMask::Handler) | Raw(TargetMask::DllCommand)));
        CHECK(try_parse_calling_convention("") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("默认") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("default") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("C调用") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("cdecl") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("__cdecl") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("系统调用") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("标准调用") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("stdcall") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("winapi") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("快速调用") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("fastcall") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("__fastcall") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("对象调用") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("成员调用") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("thiscall") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("__thiscall") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("向量调用") == CallingConvention::Vectorcall);
        CHECK(try_parse_calling_convention("vectorcall") == CallingConvention::Vectorcall);
        CHECK(try_parse_calling_convention("__vectorcall") == CallingConvention::Vectorcall);
        CHECK(!try_parse_calling_convention("pascal").has_value());

        // 合法值标注在普通子程序和 DLL 命令上均通过
        for (const char* val : {"默认", "C调用", "系统调用", "标准调用", "快速调用", "对象调用", "向量调用",
                                "cdecl", "stdcall", "fastcall", "thiscall", "vectorcall", "default", ""}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", val));
            attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "calling_convention", val));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        // 非法枚举值 -> 10243
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "pascal"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10243"));
        }
        // 目标错配（标注在自定义数据类型上）-> 10241
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10241"));
        }
        // 同一子程序重复标注（中文名与别名）-> 10242
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "cc", "系统调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10242"));
        }
        // 与 @异步 冲突 -> 10251；与 @可错误 冲突 -> 10252
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", ""));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10251"));
        }
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "可错误", ""));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10252"));
        }
        // 类方法禁止显式标注 @调用约定 -> 10250
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hClsMethod.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10250"));
        }
        // StaticLibrary 导出签名校验：非 WindowsDll 工程无公开子程序报 10109，有公开子程序通过
        {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            eobjparse::sections::UserInfo uinfo;
            CHECK(HasDiag(easyc::semantics::CheckDllExportSignatures(
                              m, &sys, &uinfo, nullptr, easyc::semantics::ExportAbi::StaticLibrary),
                          "10109"));
            auto mPub = m;
            mPub.handlers[0].flags |= 8u;
            CHECK(easyc::semantics::CheckDllExportSignatures(
                      mPub, &sys, &uinfo, nullptr, easyc::semantics::ExportAbi::StaticLibrary)
                      .empty());
        }
    }

    // 读自内存 (807) 语义校验（合法变量目标通过；非变量目标报 10051；缺参/空参/多参报错）
    {
        auto okF = MakeFixture({
            CallStmt(807, {Number(4096), Var(kParamId)}),
            CallStmt(52, {Var(kParamId), CallExpr(807, {Number(4096), Var(kParamId), Number(4)})}),
        });
        CHECK(easyc::semantics::CheckProgram(okF.model, easyc::text::Charset::Utf8).ok());

        auto badTarget = MakeFixture({CallStmt(807, {Number(4096), Number(123)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto badExprTarget = MakeFixture({CallStmt(52, {Var(kParamId), CallExpr(807, {Number(4096), Number(123)})})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badExprTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto badUnitTarget = MakeFixture({CallStmt(807, {Number(4096), Var(0x16010001u)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badUnitTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto tooFew = MakeFixture({CallStmt(807, {Number(4096)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(tooFew.model, easyc::text::Charset::Utf8).diagnostics, "10046"));

        auto tooMany = MakeFixture({CallStmt(807, {Number(4096), Var(kParamId), Number(4), Number(8)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(tooMany.model, easyc::text::Charset::Utf8).diagnostics, "10045"));
    }
}

// 子程序 @边界编码 检查（10244~10249 与 UTF-16 操作限制）
void TestHandlerBoundaryEncodingGate() {
    auto bytesLit = [](std::initializer_list<u8> bs) {
        edk::bytes out{Tb(Tok::ArrayLiteralBegin)};
        for (u8 b : bs) {
            const auto n = Number(static_cast<double>(b));
            out.insert(out.end(), n.begin(), n.end());
        }
        out.push_back(Tb(Tok::ArrayLiteralEnd));
        return out;
    };

    constexpr u32 kMainAsm = 0x09010001u, kClsAsm = 0x49010002u;
    constexpr u32 kTargetH = 0x04010010u, kOtherH = 0x04010011u, kClsMethod = 0x04010012u;
    constexpr u32 kDllId = 0x0A010001u;
    constexpr u32 kInnerType = 0x41010001u, kOuterTextType = 0x41010002u, kPureIntType = 0x41010003u;
    constexpr u32 kGlobalInt = 0x05010001u, kGlobalText = 0x05010002u, kGlobalAll = 0x05010003u;
    constexpr u32 kGlobalOuterText = 0x05010004u, kGlobalPureIntRec = 0x05010005u;
    constexpr u32 kAsmTextVar = 0x15010001u, kClsTextVar = 0x15010002u;
    constexpr u32 kParamText = 0x25010001u, kParamTextRef = 0x25010002u, kParamAllRef = 0x25010003u;
    constexpr u32 kLocalText = 0x25010010u, kLocalInt = 0x25010011u;
    constexpr u32 kFormId = 0x52010001u, kBtnUnitId = 0x16010001u;
    const auto inlineNop = CallStmt(656, {bytesLit({0x90})});

    auto makeModel = [&]() {
        ProgramModel m;
        auto mkLib = [](const char* file, const char* guid) {
            eobjparse::sections::LibraryDescriptor d;
            d.file = file; d.guid = guid; d.wellFormed = true;
            return d;
        };
        m.libraries = {
            mkLib("ert", edk::abi::kErtLibraryGuid),
            mkLib("spec", "A512548E76954B6E92C21055517615B0"),
            mkLib("otherlib", "11111111222233334444555566667777"),
        };
        auto mkDt = [](u32 id, const char* name, u32 fid, const char* fn, u32 ft) {
            easyc::program::DataType d;
            d.id = id; d.name = name;
            d.memberList = {MakeVar(fid, fn, ft)}; d.memberCount = 1;
            d.membersRaw = eobjparse::sections::EncodeVariables(d.memberList, easyc::text::Charset::Utf8);
            return d;
        };
        m.dataTypes = {
            mkDt(kInnerType, "内含文本结构", 0x42010001u, "s", edk::abi::sdt_text),
            mkDt(kOuterTextType, "外层含文本结构", 0x42010002u, "inner", kInnerType),
            mkDt(kPureIntType, "纯整数结构", 0x42010003u, "n", edk::abi::sdt_int),
        };
        m.globals = {
            MakeVar(kGlobalInt, "全局整数", edk::abi::sdt_int),
            MakeVar(kGlobalText, "全局文本", edk::abi::sdt_text),
            MakeVar(kGlobalAll, "全局通用", edk::abi::sdt_all),
            MakeVar(kGlobalOuterText, "全局嵌套文本", kOuterTextType),
            MakeVar(kGlobalPureIntRec, "全局纯整数结构", kPureIntType),
        };
        easyc::program::Assembly a0; a0.id = kMainAsm; a0.name = "主程序集";
        a0.variableList = {MakeVar(kAsmTextVar, "集文本", edk::abi::sdt_text)};
        a0.members = {kTargetH, kOtherH};
        easyc::program::Assembly cls; cls.id = kClsAsm; cls.name = "某类";
        cls.variableList = {MakeVar(kClsTextVar, "类文本成员", edk::abi::sdt_text)};
        cls.members = {kClsMethod};
        m.assemblies = {a0, cls};

        easyc::program::DllCommand dll;
        dll.id = kDllId; dll.name = "lstrlenA"; dll.library = "kernel32.dll"; dll.api = "lstrlenA";
        dll.returnType = edk::abi::sdt_int;
        m.dllCommands = {dll};

        easyc::program::Handler h, other, cm;
        h.id = kTargetH; h.assembly = kMainAsm; h.name = "置入测试"; h.resultType = edk::abi::sdt_int;
        h.argumentVariables = {
            MakeVar(kParamText, "文本入", edk::abi::sdt_text),
            MakeVar(kParamTextRef, "文本参", edk::abi::sdt_text, 2),
            MakeVar(kParamAllRef, "通用参", edk::abi::sdt_all, 2),
        };
        h.localVariables = {MakeVar(kLocalText, "局文本", edk::abi::sdt_text), MakeVar(kLocalInt, "局整数", edk::abi::sdt_int)};
        other.id = kOtherH; other.assembly = kMainAsm; other.name = "外部子程序"; other.resultType = edk::abi::sdt_int;
        cm.id = kClsMethod; cm.assembly = kClsAsm; cm.name = "类置入方法"; cm.resultType = edk::abi::sdt_int;
        SetStmts(cm, {inlineNop, CallStmt(52, {Var(kClsTextVar), Var(kClsTextVar)})});
        m.handlers = {h, other, cm};
        return m;
    };

    eobjparse::sections::ProgramResource res;
    {
        auto& form = res.forms.emplace_back();
        form.id = kFormId; form.name = "窗口1";
        auto& btn = form.units.emplace_back();
        btn.id = kBtnUnitId; btn.name = "按钮1"; btn.dataType = 0x00010006u;
    }
    const easyc::semantics::LibraryCommandLookup libLookup = [](u16 lib, u32 cmd) -> std::optional<easyc::project::LibraryCommandInfo> {
        easyc::project::LibraryCommandInfo info;
        if (lib == 0 && cmd == 100) { info.name = "取文本长度"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 1)   { info.name = "取变量地址"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 3)   { info.name = "取变量数据地址"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 4)   { info.name = "调试输出"; return info; }
        if (lib == 2 && cmd == 0)   { info.name = "第三方命令"; return info; }
        return std::nullopt;
    };
    auto checkGate = [&](ProgramModel& m, const char* enc, bool win = true, u32 hid = 0u, const char* extraAttr = nullptr) {
        if (hid == 0u) hid = kTargetH;
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hid, 0, AttrKind::Handler, "边界编码", enc));
        if (extraAttr) attrs.Add(MakeAttr(hid, 0, AttrKind::Handler, extraAttr, "真"));
        return easyc::semantics::CheckExtendedAttributes(
            m, &attrs, easyc::text::Charset::Utf8, {}, win, nullptr, &res, libLookup);
    };

    // 合法纯置入代码（GBK/UTF-16/ANSI）+ 允许原语 + 非文本全局 + spec 取址；非 Windows 报 10244
    for (const char* enc : {"GBK", "UTF-16", "ANSI"}) {
        auto m = makeModel();
        SetStmts(m.handlers[0], {
            CallStmt(52, {Var(kLocalInt), CallExpr(689, {Var(kParamText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(690, {Var(kLocalText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(691, {Var(kLocalInt)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(809, {Var(kParamText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(810, {Var(kLocalText)})}),
            CallStmt(807, {Var(kLocalInt), Var(kLocalInt)}),
            CallStmt(52, {Var(kLocalInt), CallExpr(205, {Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(688, {Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(1, {Var(kParamText)}, 1)}),
            CallStmt(52, {Var(kLocalInt), CallExpr(3, {Var(kParamText)}, 1)}),
            CallStmt(52, {Var(kGlobalInt), Number(42)}),
            CallStmt(52, {VarMember(kGlobalPureIntRec, 0x42010003u, kPureIntType), Number(7)}),
            inlineNop,
            CallStmt(13, {Var(kLocalInt)}),
        });
        CHECK(checkGate(m, enc, true).empty());
        CHECK(HasDiag(checkGate(m, enc, false), "10244"));
    }

    // UTF-8 无限制
    {
        auto m = makeModel();
        SetStmts(m.handlers[0], {CallStmt(kOtherH, {}, 0xFFFEu), CallStmt(52, {Var(kGlobalText), Var(kParamText)})});
        CHECK(checkGate(m, "UTF-8").empty());
    }
    // 10245 禁与 @异步/@可错误 混用；10246 仅屏蔽置入代码视为缺失
    for (const char* combo : {"异步", "可错误"}) {
        auto m = makeModel();
        SetStmts(m.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(m, "GBK", true, kTargetH, combo), "10245"));
    }
    {
        auto m = makeModel();
        SetStmts(m.handlers[0], {CallStmt(656, {bytesLit({0x90})}, 0, 0, 0x20u), CallStmt(13, {Number(0)})});
        CHECK(HasDiag(checkGate(m, "GBK"), "10246"));
    }
    // 10249 禁非参考或数组 SDT_ALL 参数
    for (u16 fl : {u16{0}, u16{8}, u16{10}}) {
        auto m = makeModel();
        m.handlers[0].argumentVariables.push_back(MakeVar(0x25010099u, "非法通用参", edk::abi::sdt_all, fl));
        SetStmts(m.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(m, "GBK"), "10249", easyc::Severity::Error, "非法通用参"));
    }
    // 10247 禁用户调用/自递归/DLL/核心运行时命令/spec调试输出/第三方库/JSON下标
    {
        edk::bytes jsonIdx{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
        AppendU32(jsonIdx, 0x25010075u);
        jsonIdx.push_back(Tb(Tok::ArrayIndexBegin));
        jsonIdx.push_back(Tb(Tok::TextLiteral));
        AppendU32(jsonIdx, 1u);
        jsonIdx.push_back('k');
        jsonIdx.push_back(Tb(Tok::ReferenceEnd));

        struct BadCall { edk::bytes stmt; const char* needle; };
        const std::vector<BadCall> bads = {
            {CallStmt(kOtherH, {}, 0xFFFEu), "外部子程序"},
            {CallStmt(kTargetH, {}, 0xFFFEu), "置入测试"},
            {CallStmt(kDllId, {}, 0xFFFDu), "lstrlenA"},
            {CallStmt(52, {Var(kLocalInt), CallExpr(100, {Var(kParamText)})}), "取文本长度"},
            {CallStmt(148), "寻找文件"},
            {CallStmt(692, {Var(kLocalInt)}), "调用子程序"},
            {CallStmt(4, {Var(kParamText)}, 1), "调试输出"},
            {CallStmt(0, {}, 2), "第三方命令"},
            {CallStmt(52, {Var(kLocalText), jsonIdx}), "JSON"},
        };
        for (const auto& b : bads) {
            auto m = makeModel();
            m.handlers[0].localVariables.push_back(MakeVar(0x25010075u, "j", edk::abi::kJsonDataType));
            SetStmts(m.handlers[0], {inlineNop, b.stmt});
            CHECK(HasDiag(checkGate(m, "GBK"), "10247", easyc::Severity::Error, b.needle));
        }
    }
    // 10248 禁触碰外部文本/通用/嵌套文本结构/窗体控件/类文本成员/静态局部文本/控件参数属性/全局字体与JSON
    {
        struct BadRef { edk::bytes stmt; const char* needle; u32 hid; };
        const std::vector<BadRef> bads = {
            {CallStmt(52, {Var(kGlobalText), Var(kLocalText)}), "全局文本", kTargetH},
            {CallStmt(52, {Var(kLocalText), Var(kAsmTextVar)}), "集文本", kTargetH},
            {CallStmt(52, {Var(kLocalInt), Var(kGlobalAll)}), "全局通用", kTargetH},
            {CallStmt(52, {Var(kLocalInt), VarMember(kGlobalOuterText, 0x42010002u, kOuterTextType)}), "全局嵌套文本", kTargetH},
            {CallStmt(52, {Var(kLocalText), VarMember(kBtnUnitId, 9u, 0x00010006u)}), "按钮1", kTargetH},
            {{}, "类文本成员", kClsMethod},
        };
        for (const auto& b : bads) {
            auto m = makeModel();
            if (b.hid == kTargetH) SetStmts(m.handlers[0], {inlineNop, b.stmt});
            CHECK(HasDiag(checkGate(m, "GBK", true, b.hid), "10248", easyc::Severity::Error, b.needle));
        }
        auto mSt = makeModel();
        mSt.handlers[0].localVariables.push_back(MakeVar(0x25010088u, "静局文本", edk::abi::sdt_text, 1u));
        SetStmts(mSt.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(mSt, "GBK"), "10248", easyc::Severity::Error, "静局文本"));

        auto mBtn = makeModel();
        mBtn.handlers[0].argumentVariables.push_back(MakeVar(0x25010070u, "btn", 0x00010006u));
        SetStmts(mBtn.handlers[0], {inlineNop, CallStmt(52, {Var(kLocalText), VarMember(0x25010070u, 9u, 0x00010006u)})});
        CHECK(HasDiag(checkGate(mBtn, "GBK"), "10248"));

        for (u32 sdkType : {0x00010004u, 0x00030004u, static_cast<u32>(edk::abi::kJsonDataType)}) {
            auto mSdk = makeModel();
            mSdk.globals.push_back(MakeVar(0x05010077u, "全局SDK对象", sdkType));
            SetStmts(mSdk.handlers[0], {inlineNop, CallStmt(52, {Var(kLocalInt), CallExpr(689, {Var(0x05010077u)})})});
            CHECK(HasDiag(checkGate(mSdk, "GBK"), "10248", easyc::Severity::Error, "全局SDK对象"));
        }
    }
    // UTF-16 禁文本相加/比较/整结构复制/整数组复制，允许整数运算及标量文本与字段赋值
    {
        auto runUtf16 = [&](const std::vector<edk::bytes>& extra, bool reject) {
            auto m = makeModel();
            m.handlers[0].localVariables.push_back(MakeVar(0x25010060u, "r1", kInnerType));
            m.handlers[0].localVariables.push_back(MakeVar(0x25010061u, "r2", kInnerType));
            auto a1 = MakeVar(0x25010062u, "arr1", edk::abi::sdt_text); a1.dimensions = 1; a1.arrayBounds = {2};
            auto a2 = MakeVar(0x25010063u, "arr2", edk::abi::sdt_text); a2.dimensions = 1; a2.arrayBounds = {2};
            m.handlers[0].localVariables.push_back(a1);
            m.handlers[0].localVariables.push_back(a2);
            std::vector<edk::bytes> stmts{inlineNop};
            stmts.insert(stmts.end(), extra.begin(), extra.end());
            SetStmts(m.handlers[0], stmts);
            const auto ds = checkGate(m, "UTF-16");
            CHECK(reject ? HasDiag(ds, "10247") : ds.empty());
        };
        runUtf16({CallStmt(52, {Var(kLocalText), CallExpr(19, {Var(kParamText), Var(kLocalText)})})}, true);
        runUtf16({CallStmt(52, {Var(kLocalInt), CallExpr(38, {Var(kParamText), Var(kLocalText)})})}, true);
        runUtf16({CallStmt(52, {Var(0x25010060u), Var(0x25010061u)})}, true);
        runUtf16({CallStmt(52, {Var(0x25010062u), Var(0x25010063u)})}, true);
        runUtf16({
            CallStmt(52, {Var(kLocalInt), CallExpr(19, {Var(kLocalInt), Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(38, {Var(kLocalInt), Number(1)})}),
            CallStmt(52, {Var(kLocalText), Var(kParamText)}),
            CallStmt(52, {VarMember(0x25010060u, 0x42010001u, kInnerType), Var(kParamText)}),
        }, false);
    }
}

} // namespace easyc::tests::sema
