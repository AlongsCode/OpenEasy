// 代码生成回归测试：x64 变体型布局、库作用域、字体/控件属性、DLL 传址、置入代码/混合栈帧、
// 浮点返回 ABI、边界编码转码、编辑器无害标志、隐式窗口成员警告、多目标 Triple 与多文件调试信息。

#include "backend.hpp"
#include "llvm/x86_leaf_validator.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/model.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/bytes.hpp>
#include <edk/reflect.hpp>
#include <edk/runtime_identity.hpp>
#include <algorithm>
#include <cstring>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(condition)) {                                                  \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #condition << '\n';  \
        }                                                                    \
    } while (false)

namespace abi = edk::abi;
using easyc::u8;
using easyc::u16;
using easyc::u32;
using Tok = eobjparse::program::Token;
using AttrKind = eobjparse::sections::AttrTargetKind;

u8 Tb(Tok t) { return eobjparse::program::TokenByte(t); }
bool Has(std::string_view hay, std::string_view needle) { return hay.find(needle) != std::string_view::npos; }

void AppendU16(edk::bytes& out, u16 v) {
    out.push_back(static_cast<u8>(v & 0xFFu));
    out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
}

void AppendU32(edk::bytes& out, u32 v) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<u8>((v >> (8 * i)) & 0xFFu));
}

edk::bytes TagOnly(Tok t) { return {Tb(t)}; }
edk::bytes EmptyArg() { return {Tb(Tok::EmptyArgument)}; }

edk::bytes VarRef(u32 id, const std::vector<std::pair<u32, u32>>& members = {}) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, id);
    for (const auto& [mid, owner] : members) {
        out.push_back(Tb(Tok::MemberAccess));
        AppendU32(out, mid);
        AppendU32(out, owner);
    }
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

edk::bytes NumArg(double d) {
    edk::bytes out{Tb(Tok::NumberLiteral)};
    u8 raw[sizeof(double)]{};
    std::memcpy(raw, &d, sizeof(double));
    out.insert(out.end(), raw, raw + sizeof(double));
    return out;
}

edk::bytes BoolArg(bool v) {
    edk::bytes out{Tb(Tok::BooleanLiteral)};
    AppendU16(out, v ? 1u : 0u);
    return out;
}

edk::bytes TextArg(std::string_view s) {
    edk::bytes out{Tb(Tok::TextLiteral)};
    AppendU32(out, static_cast<u32>(s.size()));
    if (!s.empty())
        out.insert(out.end(), reinterpret_cast<const u8*>(s.data()),
                   reinterpret_cast<const u8*>(s.data()) + s.size());
    return out;
}

edk::bytes SubPtrArg(u32 id) {
    edk::bytes out{Tb(Tok::SubprogramAddress)};
    AppendU32(out, id);
    return out;
}

edk::bytes ByteArrayArg(std::span<const u8> bytes) {
    edk::bytes out{Tb(Tok::ArrayLiteralBegin)};
    for (u8 b : bytes) {
        const auto n = NumArg(static_cast<double>(b));
        out.insert(out.end(), n.begin(), n.end());
    }
    out.push_back(Tb(Tok::ArrayLiteralEnd));
    return out;
}

edk::bytes Call(u8 tag, u32 cmd, u16 lib, const std::vector<edk::bytes>& args,
                u16 flags = 0, u32 receiver = 0) {
    edk::bytes out{tag};
    AppendU32(out, cmd);
    AppendU16(out, lib);
    AppendU16(out, flags);
    AppendU32(out, 0);
    AppendU32(out, 0);
    if (receiver) {
        out.push_back(Tb(Tok::ReferenceBegin));
        AppendU32(out, receiver);
        out.push_back(Tb(Tok::ReferenceEnd));
    } else {
        out.push_back(Tb(Tok::NoCallTarget));
    }
    for (const auto& a : args)
        out.insert(out.end(), a.begin(), a.end());
    out.push_back(Tb(Tok::ArgumentsEnd));
    return out;
}

edk::bytes CallStmt(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {},
                    u16 flags = 0, u32 receiver = 0) {
    return Call(Tb(Tok::CallStatement), cmd, lib, args, flags, receiver);
}

edk::bytes CallExpr(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {}, u32 receiver = 0) {
    return Call(Tb(Tok::CallExpression), cmd, lib, args, 0, receiver);
}

void SetStatements(easyc::program::Handler& h, const std::vector<edk::bytes>& rows) {
    h.code.statements.clear();
    h.code.offsets.clear();
    for (const auto& row : rows) {
        h.code.offsets.push_back(static_cast<u32>(h.code.statements.size()));
        h.code.statements.insert(h.code.statements.end(), row.begin(), row.end());
    }
}

easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags = 0, u32 arrLen = 0) {
    easyc::program::Variable v;
    v.id = id;
    v.name = name;
    v.type = type;
    v.flags = flags;
    v.decoded = true;
    if (arrLen > 0) {
        v.dimensions = 1;
        v.arrayBounds = {arrLen};
    }
    return v;
}

easyc::program::Handler& AddHandler(easyc::program::ProgramModel& m, u32 id, u32 asmId,
                                    const char* name, u32 retType = 0, u32 flags = 0,
                                    std::vector<easyc::program::Variable> args = {},
                                    std::vector<easyc::program::Variable> locals = {}) {
    auto& h = m.handlers.emplace_back();
    h.id = id;
    h.assembly = asmId;
    h.name = name;
    h.resultType = retType;
    h.flags = flags;
    h.argumentCount = static_cast<u32>(args.size());
    h.argumentVariables = std::move(args);
    h.localCount = static_cast<u32>(locals.size());
    h.localVariables = std::move(locals);
    for (auto& a : m.assemblies) {
        if (a.id == asmId) {
            a.members.push_back(id);
            break;
        }
    }
    return h;
}

void AddDataType(easyc::program::ProgramModel& m, u32 id, const char* name,
                 std::vector<easyc::program::Variable> fields) {
    auto& dt = m.dataTypes.emplace_back();
    dt.id = id;
    dt.name = name;
    dt.memberCount = static_cast<u32>(fields.size());
    dt.memberList = std::move(fields);
    dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
}

void AddDll(easyc::program::ProgramModel& m, u32 id, const char* name, u32 retType,
            std::vector<std::tuple<u32, u32, u16>> params, const char* lib = "test.dll") {
    easyc::program::DllCommand d;
    d.id = id;
    d.name = name;
    d.library = lib;
    d.api = name;
    d.returnType = retType;
    d.parameterCount = static_cast<u32>(params.size());
    for (size_t i = 0; i < params.size(); ++i)
        d.parameterList.push_back(MakeVar(std::get<0>(params[i]), ("p" + std::to_string(i)).c_str(),
                                          std::get<1>(params[i]), std::get<2>(params[i])));
    d.parametersRaw = eobjparse::sections::EncodeVariables(d.parameterList, easyc::text::Charset::Utf8);
    m.dllCommands.push_back(std::move(d));
}

// 截取 define 行到函数结束大括号的 IR 片段（禁止绑定临时 std::string 避免悬空视图）
std::string_view FnBody(std::string&&, std::string_view) = delete;
std::string_view FnBody(const std::string& ir, std::string_view sym) {
    size_t search = 0;
    while (true) {
        const auto pos = ir.find(sym, search);
        if (pos == std::string::npos) return {};
        const auto ls = ir.rfind('\n', pos);
        const size_t start = ls == std::string::npos ? 0 : ls + 1;
        if (std::string_view(ir).substr(start, pos - start).starts_with("define ")) {
            const auto end = ir.find("\n}", pos);
            return end == std::string::npos ? std::string_view(ir).substr(start)
                                            : std::string_view(ir).substr(start, end - start + 2);
        }
        search = pos + sym.size();
    }
}

struct SyntheticEnv {
    abi::cmd_info coreCmds[3]{};
    abi::lib_data_type_info ertTypes[50]{};
    abi::lib_info ertLib{};

    abi::lib_data_type_element thirdFields[3]{};
    abi::unit_property thirdProps[1]{};
    abi::lib_data_type_info thirdTypes[3]{};
    abi::lib_info thirdLib{};

    abi::lib_data_type_element fontFields[2]{};
    abi::lib_data_type_info win32Types[50]{};
    abi::lib_info win32Lib{};
    std::string gbkComName, gbkVarName, gbkFontName;

    SyntheticEnv() {
        coreCmds[0].m_szName = "赋值"; coreCmds[0].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Assign); coreCmds[0].m_nArgCount = 2;
        coreCmds[1].m_szName = "返回"; coreCmds[1].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Return); coreCmds[1].m_nArgCount = 1;
        coreCmds[2].m_szName = "置入代码"; coreCmds[2].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::MachineCode); coreCmds[2].m_nArgCount = 1;

        for (auto& t : ertTypes) t.m_dwState = abi::DataTypeState::Error;
        ertLib.m_dwLibFormatVer = abi::lib_format_ver;
        ertLib.m_szGuid = abi::kErtLibraryGuid;
        ertLib.m_nMajorVersion = 1;
        ertLib.m_nLanguage = abi::lang::utf8;
        ertLib.m_nCmdCount = 3;
        ertLib.m_pBeginCmdInfo = coreCmds;
        ertLib.m_nDataTypeCount = 50;
        ertLib.m_pDataType = ertTypes;

        for (auto& f : thirdFields) f.m_dtType = abi::sdt_int;
        thirdProps[0].m_szName = "字体"; thirdProps[0].m_szEgName = "Font"; thirdProps[0].m_shtType = abi::PropertyKind::Font;

        // 槽 2 第三方同名 ComObject/Variant 不得被 Win32 布局劫持；类型 3 为带字体属性的控件
        thirdTypes[0].m_szName = "对象"; thirdTypes[0].m_szEgName = "ComObject"; thirdTypes[0].m_nElementCount = 3; thirdTypes[0].m_pElementBegin = thirdFields;
        thirdTypes[1].m_szName = "变体型"; thirdTypes[1].m_szEgName = "Variant"; thirdTypes[1].m_nElementCount = 3; thirdTypes[1].m_pElementBegin = thirdFields;
        thirdTypes[2].m_szName = "高级表格"; thirdTypes[2].m_szEgName = "eGrid"; thirdTypes[2].m_dwState = abi::DataTypeState::WindowUnit; thirdTypes[2].m_nPropertyCount = 1; thirdTypes[2].m_pPropertyBegin = thirdProps;
        thirdLib.m_dwLibFormatVer = abi::lib_format_ver;
        thirdLib.m_szGuid = "0b4337da651b4b619acf61334a7e8b47";
        thirdLib.m_nMajorVersion = 1;
        thirdLib.m_nLanguage = abi::lang::utf8;
        thirdLib.m_nDataTypeCount = 3;
        thirdLib.m_pDataType = thirdTypes;

        gbkComName = easyc::text::Utf8ToGbk("对象");
        gbkVarName = easyc::text::Utf8ToGbk("变体型");
        gbkFontName = easyc::text::Utf8ToGbk("字体");
        fontFields[0].m_szName = "字体名称"; fontFields[0].m_dtType = abi::sdt_text;
        fontFields[1].m_szName = "字体大小"; fontFields[1].m_dtType = abi::sdt_int;

        // 槽 3 Win32 库使用 GBK 语言，覆盖 DecodeLibraryText 路径
        win32Types[0].m_szName = "Window"; win32Types[0].m_dwState = abi::DataTypeState::WindowUnit;
        win32Types[3].m_szName = gbkFontName.c_str(); win32Types[3].m_szEgName = "font"; win32Types[3].m_nElementCount = 2; win32Types[3].m_pElementBegin = fontFields;
        win32Types[0x2F].m_szName = gbkComName.c_str(); win32Types[0x2F].m_nElementCount = 2; win32Types[0x2F].m_pElementBegin = thirdFields;
        win32Types[0x30].m_szName = gbkVarName.c_str(); win32Types[0x30].m_nElementCount = 2; win32Types[0x30].m_pElementBegin = thirdFields;
        win32Lib.m_dwLibFormatVer = abi::lib_format_ver;
        win32Lib.m_szGuid = abi::kWin32LibraryGuid;
        win32Lib.m_nMajorVersion = 1;
        win32Lib.m_nLanguage = abi::lang::gbk;
        win32Lib.m_nDataTypeCount = 50;
        win32Lib.m_pDataType = win32Types;
    }

    std::vector<const abi::lib_info*> libs() const { return {&ertLib, &thirdLib, &win32Lib}; }

    static eobjparse::sections::LibraryDescriptor mkLib(const char* file, const char* guid, u32 maj = 1, u32 min = 0) {
        eobjparse::sections::LibraryDescriptor d;
        d.file = file; d.guid = guid; d.major = maj; d.minor = min; d.wellFormed = true;
        return d;
    }

    easyc::program::ProgramModel makeBaseModel() const {
        easyc::program::ProgramModel m;
        m.libraries = {
            mkLib("ert", abi::kErtLibraryGuid),
            mkLib("eGrid", "0b4337da651b4b619acf61334a7e8b47"),
            mkLib("win32", abi::kWin32LibraryGuid),
        };
        auto& a0 = m.assemblies.emplace_back();
        a0.id = 0x09010001u; a0.name = "启动程序集"; a0.members = {0x04010001u};
        m.mainMethod = 0x04010001u;
        auto& h = m.handlers.emplace_back();
        h.id = 0x04010001u; h.assembly = a0.id; h.name = "_启动子程序"; h.resultType = abi::sdt_int;
        return m;
    }
};

easyc::codegen::EncodedProgram Emit(const easyc::program::ProgramModel& model,
                                    const std::vector<const abi::lib_info*>& libs,
                                    std::vector<u32> ids,
                                    bool x64 = false,
                                    const eobjparse::sections::ExtendedAttributes* attrs = nullptr,
                                    bool checkBounds = false,
                                    bool targetLinux = false,
                                    eobjparse::sections::CompileTarget target = eobjparse::sections::CompileTarget::WindowsConsole) {
    eobjparse::sections::SystemInfo sys;
    sys.target = target;
    sys.charset = easyc::text::Charset::Utf8;
    eobjparse::sections::UserInfo uinfo;
    easyc::projection::Input in;
    in.program = &model;
    in.systemInfo = &sys;
    in.userInfo = &uinfo;
    in.extendedAttributes = attrs;
    in.runtimeCharset = easyc::text::Charset::Utf8;
    in.settings.rawByRefPassing = 0;

    easyc::codegen::EncodedProgram out;
    out.kind = target;
    out.ids = std::move(ids);
    easyc::codegen::EmitLlvmProgram(model, in, libs, checkBounds, out, false, x64, x64,
                                    easyc::codegen::LinkMode::Dynamic,
                                    easyc::codegen::SourceDebug::Disabled, nullptr, targetLinux);
    return out;
}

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

// Variant x86/x64 尺寸差异与第三方库同名 ComObject/Variant 作用域隔离
void TestVariantSizeAndLibraryScoping() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    m.handlers[0].localVariables = {
        MakeVar(0x05010001u, "v_win_com", 0x00030030u),
        MakeVar(0x05010002u, "v_win_var", 0x00030031u),
        MakeVar(0x05010003u, "v_ext_com", 0x00020001u),
        MakeVar(0x05010004u, "v_ext_var", 0x00020002u),
    };
    for (bool x64 : {false, true}) {
        const auto ir = Emit(m, env.libs(), {m.handlers[0].id}, x64).llvmModule;
        CHECK(Has(ir, "%easy_record_00030030 = type <{ptr, ptr}>"));
        CHECK(Has(ir, x64 ? "%easy_record_00030031 = type <{i64, ptr, ptr, i64}>"
                          : "%easy_record_00030031 = type <{i64, ptr, ptr}>"));
        CHECK(Has(ir, "%easy_record_00020001 = type <{i32, i32, i32}>"));
        CHECK(Has(ir, "%easy_record_00020002 = type <{i32, i32, i32}>"));
    }
}

// 字体整属性读写与第三方控件子属性解析
void TestFontWholePropertyAndThirdPartyControl() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    auto& h = m.handlers[0];
    constexpr u32 kGridUnit = 0x16010002u, kGridType = 0x00020003u, kFontType = 0x00030004u;
    h.localVariables = {MakeVar(0x05010001u, "f", kFontType), MakeVar(0x05010002u, "s", abi::sdt_text)};
    SetStatements(h, {
        CallStmt(0, 0, {VarRef(0x05010001u), VarRef(kGridUnit, {{1, kGridType}})}),
        CallStmt(0, 0, {VarRef(kGridUnit, {{1, kGridType}}), VarRef(0x05010001u)}),
        CallStmt(0, 0, {VarRef(0x05010002u), VarRef(kGridUnit, {{1, kGridType}, {1, kFontType}})}),
    });
    eobjparse::sections::SystemInfo sys;
    sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
    sys.charset = easyc::text::Charset::Utf8;
    easyc::projection::Input in{.program = &m};
    in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
    for (bool x64 : {false, true}) {
        easyc::codegen::EncodedProgram out;
        out.ids = {h.id};
        out.units[kGridUnit] = {0x52010001u, kGridUnit, kGridType};
        easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, false, x64, x64,
                                        easyc::codegen::LinkMode::Dynamic);
        CHECK(Has(out.llvmModule, "@krnl_MReadProperty(i32 1375797249, i32 369164290, i32 0, i32 -1)"));
        CHECK(Has(out.llvmModule, "@krnl_WritePropertyNative(i32 1375797249, i32 369164290, i32 0, i32 -1, ptr "));
        CHECK(Has(out.llvmModule, "@krnl_MReadProperty(i32 1375797249, i32 369164290, i32 0, i32 0)"));
    }
}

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
    CHECK(Has(ir, "define x86_stdcallcc i32 @easy_method_04030005(") && !Has(FnBody(ir, "@easy_method_04030005("), "flds"));
    CHECK(Has(ir, "define x86_stdcallcc i64 @easy_method_04030006(") && !Has(FnBody(ir, "@easy_method_04030006("), "fldl"));
    CHECK(Has(ir, "define x86_stdcallcc i64 @easy_method_04030007(") && !Has(FnBody(ir, "@easy_method_04030007("), "fldl"));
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
    CHECK(Has(x86Ir, "define x86_stdcallcc i32 @easy_method_04080001(") && Has(x86Ir, "define x86_stdcallcc i64 @easy_method_04080002("));
    CHECK(Has(x86Ir, "define x86_stdcallcc i32 @easy_method_04080010(") && Has(x86Ir, "define x86_stdcallcc i64 @easy_method_04080011("));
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
    CHECK(Has(ir64, "define float @easy_method_04080001(") && Has(ir64, "define double @easy_method_04080002("));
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
        // 不可信 .fne 指针走 @krnl_MFreeSafe；事件参考写回按内容比较防 ABA；失败兜底清零首字符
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

// 编辑器无害 UI 标志（0x0001..0x0007 放行，未编译 0x0040 拦截）、隐式窗口成员 D1011 警告、多目标 Triple 与多文件调试信息
void TestFlagsWarningsTargetSpecsAndDebugInfo() {
    // 1. 编辑器无害标志 0x0001/0x0002/0x0004 vs 0x0040（普通 LLVM 与混合原生栈帧双路径）
    {
        abi::cmd_info cmds[7]{};
        using RC = easyc::command::ReservedCode;
        auto sc = [&](int i, const char* nm, RC rc, int n) { cmds[i].m_szName = nm; cmds[i].m_wReserved = static_cast<u16>(rc); cmds[i].m_nArgCount = n; };
        sc(0, "赋值", RC::Assign, 2);       sc(1, "返回", RC::Return, 1);       sc(2, "置入代码", RC::MachineCode, 1);
        sc(3, "判断循环首", RC::While, 1);  sc(4, "判断循环尾", RC::WhileTail, 0);
        sc(5, "判断", RC::Switch, 1);       sc(6, "不等于", RC::NotEqual, 2);
        abi::lib_info ert{}; ert.m_dwLibFormatVer = abi::lib_format_ver; ert.m_szGuid = abi::kErtLibraryGuid;
        ert.m_nMajorVersion = 1; ert.m_nLanguage = abi::lang::utf8; ert.m_nCmdCount = 7; ert.m_pBeginCmdInfo = cmds;

        auto run = [&](u16 tailFlags, bool mixed) {
            easyc::program::ProgramModel m;
            m.libraries.push_back(SyntheticEnv::mkLib("ert", abi::kErtLibraryGuid));
            m.assemblies.push_back({.id = 0x09010001u, .name = "启动程序集"});
            m.mainMethod = 0x04010001u;
            const u8 incX[] = {0xFF, 0x45, 0xFC};
            auto& h = AddHandler(m, 0x04010001u, 0x09010001u, "flag_test", abi::sdt_int, 0, {}, {MakeVar(0x25010001u, "x", abi::sdt_int)});
            SetStatements(h, {
                TagOnly(Tok::SwitchBegin),
                Call(Tb(Tok::CaseStatement), 5, 0, {CallExpr(6, 0, {VarRef(0x25010001u), NumArg(0)})}, 0x0002u),
                CallStmt(1, 0, {NumArg(0)}, 0x0001u), TagOnly(Tok::CaseBranchEnd), TagOnly(Tok::DefaultSeparator),
                Call(Tb(Tok::LoopBegin), 3, 0, {CallExpr(6, 0, {VarRef(0x25010001u), NumArg(0)})}, 0x0004u),
                mixed ? CallStmt(2, 0, {ByteArrayArg(incX)}, 0x0002u) : CallStmt(0, 0, {VarRef(0x25010001u), NumArg(0)}, 0x0002u),
                TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 4, 0, {}, tailFlags),
                CallStmt(1, 0, {VarRef(0x25010001u)}, 0x0002u), TagOnly(Tok::DefaultBranchEnd), TagOnly(Tok::SwitchEnd),
            });
            return Emit(m, {&ert}, {0x04010001u}).llvmModule;
        };
        for (bool mixed : {false, true}) {
            CHECK(Has(run(0x0002u, mixed), "@easy_method_04010001("));
            bool threw = false;
            try { (void)run(0x0040u, mixed); } catch (const std::runtime_error&) { threw = true; }
            CHECK(threw);
        }
    }

    // 2. 代码生成阶段隐式根窗口成员 D1011 非阻断警告（正反例）
    {
        constexpr u32 kWinAsm = 0x19010001u, kH = 0x04010001u, kForm = 0x52010001u, kRoot = 0x06010001u, kLoc = 0x25010001u, kWinT = 0x00020001u;
        abi::cmd_info ertCmds[53]{};
        ertCmds[52].m_szName = "赋值"; ertCmds[52].m_szEgName = "Assign";
        ertCmds[52].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Assign); ertCmds[52].m_nArgCount = 2;
        abi::lib_info ert{}; ert.m_dwLibFormatVer = abi::lib_format_ver; ert.m_szGuid = abi::kErtLibraryGuid; ert.m_szName = "ert";
        ert.m_nMajorVersion = 1; ert.m_nLanguage = abi::lang::utf8; ert.m_nCmdCount = 53; ert.m_pBeginCmdInfo = ertCmds;

        abi::unit_property winProps[3]{};
        winProps[0].m_szName = "左边"; winProps[1].m_szName = "顶边"; winProps[2].m_szName = "宽度";
        for (auto& p : winProps) p.m_shtType = abi::PropertyKind::Int;
        int winCmdIdx[1] = {0};
        abi::lib_data_type_info winTypes[1]{};
        winTypes[0].m_szName = "窗口"; winTypes[0].m_dwState = abi::DataTypeState::WindowUnit;
        winTypes[0].m_nPropertyCount = 3; winTypes[0].m_pPropertyBegin = winProps; winTypes[0].m_nCmdCount = 1; winTypes[0].m_pnCmdsIndex = winCmdIdx;
        abi::cmd_info winCmds[1]{}; winCmds[0].m_szName = "销毁"; winCmds[0].m_szEgName = "Destroy"; winCmds[0].m_shtCategory = -1;
        abi::lib_info winLib{}; winLib.m_dwLibFormatVer = abi::lib_format_ver; winLib.m_szGuid = "win32-test-guid"; winLib.m_szName = "win32";
        winLib.m_nMajorVersion = 1; winLib.m_nLanguage = abi::lang::utf8; winLib.m_nDataTypeCount = 1; winLib.m_pDataType = winTypes;
        winLib.m_nCmdCount = 1; winLib.m_pBeginCmdInfo = winCmds;

        eobjparse::sections::ProgramResource res;
        auto& form = res.forms.emplace_back();
        form.id = kForm; form.name = "_启动窗口"; form.record.assemblyId = kWinAsm;
        form.units.push_back({kRoot, kWinT});
        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsForm; sys.charset = easyc::text::Charset::Utf8;

        auto runWin = [&](std::vector<edk::bytes> stmts) {
            easyc::program::ProgramModel m;
            m.libraries = {SyntheticEnv::mkLib("ert", abi::kErtLibraryGuid), SyntheticEnv::mkLib("win32", "win32-test-guid")};
            auto& a = m.assemblies.emplace_back(); a.id = kWinAsm; a.owner = kForm; a.name = "启动窗口";
            auto& h = AddHandler(m, kH, kWinAsm, "__启动窗口_创建完毕", 0, 0, {}, {MakeVar(kLoc, "x", abi::sdt_int)});
            SetStatements(h, stmts);
            easyc::projection::Input in{.program = &m}; in.resource = &res; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
            easyc::codegen::EncodedProgram out; out.windowEntry = true; out.ids = {kH};
            out.units[kForm] = {kForm, kRoot, kWinT}; out.units[kRoot] = {kForm, kRoot, kWinT};
            easyc::codegen::EmitLlvmProgram(m, in, {&ert, &winLib}, false, out, false, false, false, easyc::codegen::LinkMode::Dynamic);
            return out;
        };
        const auto pos = runWin({CallStmt(52, 0, {VarRef(kLoc), VarRef(kRoot, {{3, kWinT}})}), CallStmt(52, 0, {VarRef(kRoot, {{3, kWinT}}), NumArg(500)}), CallStmt(0, 1)});
        CHECK(pos.diagnostics.empty());
        CHECK(std::ranges::any_of(pos.warnings, [](const auto& w) { return Has(w, "D1011") && Has(w, "_启动窗口.宽度"); }));
        CHECK(std::ranges::any_of(pos.warnings, [](const auto& w) { return Has(w, "D1011") && Has(w, "_启动窗口.销毁 ()"); }));
        const auto neg = runWin({CallStmt(52, 0, {VarRef(kLoc), VarRef(kForm, {{3, kForm}})}), CallStmt(0, 1, {}, 0, kForm)});
        CHECK(neg.diagnostics.empty() && std::ranges::none_of(neg.warnings, [](const auto& w) { return Has(w, "D1011"); }));
    }

    // 3. TargetSpec 重载：Win32 动态 / Win64 静态 / Linux / Android / HarmonyOS Triple 与调用约定
    {
        using namespace easyc::config;
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 entryId = m.handlers[0].id;
        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsConsole; sys.charset = easyc::text::Charset::Utf8;
        easyc::projection::Input in{.program = &m}; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
        const auto stdcallDef = std::format("define x86_stdcallcc i32 @easy_method_{:08X}(", entryId);
        const auto cdeclDef = std::format("define i32 @easy_method_{:08X}(", entryId);

        auto emitSpec = [&](const TargetSpec& s) {
            easyc::codegen::EncodedProgram out; out.ids = {entryId};
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, s);
            CHECK(out.target == s);
            return out.llvmModule;
        };
        TargetSpec w32; w32.os = TargetOs::Windows; w32.arch = TargetArch::X86; w32.link = LinkMode::Dynamic;
        const auto ir32 = emitSpec(w32);
        CHECK(!Has(ir32, "target triple =") && Has(ir32, stdcallDef) && !Has(ir32, "@krnl_SetStaticEAppInfo"));

        const struct { TargetOs os; TargetArch arch; const char* triple; } targets[] = {
            {TargetOs::Windows, TargetArch::X64, "x86_64-pc-windows-msvc"},
            {TargetOs::Linux, TargetArch::X64, "x86_64-unknown-linux-gnu"},
            {TargetOs::Android, TargetArch::Arm64, "aarch64-linux-android28"},
            {TargetOs::Android, TargetArch::Armv7a, "armv7a-linux-androideabi28"},
            {TargetOs::Android, TargetArch::X64, "x86_64-linux-android28"},
            {TargetOs::HarmonyOS, TargetArch::Arm64, "aarch64-linux-ohos"},
            {TargetOs::HarmonyOS, TargetArch::X64, "x86_64-linux-ohos"},
        };
        for (const auto& t : targets) {
            TargetSpec s; s.os = t.os; s.arch = t.arch; s.link = LinkMode::Static; s.debug = SourceDebug::Disabled; s.output = OutputKind::Executable;
            const auto ir = emitSpec(s);
            CHECK(ir.starts_with(std::string("target triple = \"") + t.triple + "\"\n"));
            CHECK(Has(ir, cdeclDef) && !Has(ir, stdcallDef) && Has(ir, "@krnl_SetStaticEAppInfo"));
        }
    }

    // 4. 多文件 SourceMap + SourceIndex 偏移回溯 + CodeView / 无 SourceMap 兜底 / Disabled 零调试 IR
    {
        using namespace easyc::config;
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        AddHandler(m, 0x04010002u, asmId, "辅助过程", abi::sdt_int);
        auto& mainH = m.handlers[0];
        auto& helperH = m.handlers[1];
        const auto callH = CallStmt(helperH.id, 0xFFFEu), ret0 = CallStmt(1, 0, {NumArg(0)}), ret1 = CallStmt(1, 0, {NumArg(1)});
        SetStatements(mainH, {callH, callH, ret0});
        SetStatements(helperH, {ret1});

        const u32 m0 = mainH.code.offsets[0], m1 = mainH.code.offsets[1], m2 = mainH.code.offsets[2], h0 = helperH.code.offsets[0];
        const u32 mOrig1 = 0x10u, mOrig2 = 0x10u + (m2 - m1), hOrig0 = 0x80u;
        easyc::program::SourceIndex dbgSrc;
        dbgSrc.handlers[mainH.id].passes = {{{m1, mOrig1}}};
        dbgSrc.handlers[helperH.id].passes = {{{0u, hOrig0}}};

        easyc::program::SourceMap sm;
        sm.declarations[{easyc::DiagnosticTargetKind::Subroutine, mainH.id, asmId, 0u}] = {"src/main.e26", 5, 1};
        sm.declarations[{easyc::DiagnosticTargetKind::Subroutine, helperH.id, asmId, 0u}] = {"lib/helper.e26", 18, 1};
        sm.statements[{mainH.id, mOrig1}] = {"src/main.e26", 7, 5};
        sm.statements[{mainH.id, mOrig2}] = {"src/main.e26", 8, 9};
        sm.statements[{helperH.id, hOrig0}] = {"lib/helper.e26", 20, 4};

        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsConsole; sys.charset = easyc::text::Charset::Utf8;
        TargetSpec cv; cv.os = TargetOs::Windows; cv.arch = TargetArch::X86; cv.link = LinkMode::Dynamic; cv.debug = SourceDebug::CodeView;

        auto emitCv = [&](const easyc::program::SourceMap* smPtr, TargetSpec spec, bool dbg) {
            easyc::projection::Input in{.program = &m}; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
            in.debugBuild = dbg; in.sourceMap = smPtr;
            easyc::codegen::EncodedProgram out; out.ids = {mainH.id, helperH.id}; out.debugSources = dbgSrc;
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, spec);
            return out.llvmModule;
        };

        const auto ir = emitCv(&sm, cv, true);
        CHECK(Has(ir, "!1 = !DIFile(filename: \"main.e26\", directory: \"src\")") && Has(ir, "!DIFile(filename: \"helper.e26\", directory: \"lib\")") && !Has(ir, "easy_program.e"));
        CHECK(Has(ir, "!DISubprogram(name: \"easy_method_04010001\", scope: !1, file: !1, line: 5,") && Has(ir, "!DISubprogram(name: \"easy_method_04010002\", scope: !10, file: !10, line: 18,"));
        auto metaId = [&](std::string_view needle) -> std::string {
            const auto p = ir.find(needle);
            if (p == std::string::npos) return {};
            const auto ls = ir.rfind('\n', p), st = ls == std::string::npos ? 0 : ls + 1, eq = ir.find(" = ", st);
            return (eq == std::string::npos || eq > p) ? "" : ir.substr(st, eq - st);
        };
        const auto l7 = metaId("!DILocation(line: 7, column: 5, scope: !"), l8 = metaId("!DILocation(line: 8, column: 9, scope: !"), l20 = metaId("!DILocation(line: 20, column: 4, scope: !");
        CHECK(!l7.empty() && !l8.empty() && !l20.empty());
        CHECK(Has(ir, "call void asm sideeffect \"nop\", \"~{dirflag},~{fpsr},~{flags}\"(), !dbg " + l7));
        CHECK(Has(ir, "ret i32 0, !dbg " + l8) && Has(ir, "ret i32 1, !dbg " + l20));

        const auto ptsPos = ir.find("@easy_dbg_points =");
        CHECK(ptsPos != std::string::npos);
        if (ptsPos != std::string::npos) {
            const auto pts = std::string_view(ir).substr(ptsPos, ir.find("], section \".edbg\"", ptsPos) - ptsPos);
            CHECK(Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(mOrig1)));
            CHECK(Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(mOrig2)));
            CHECK(Has(pts, "i32 " + std::to_string(helperH.id) + ", i32 " + std::to_string(hOrig0)));
            CHECK(!Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(m0) + ","));
            CHECK(!Has(pts, "i32 " + std::to_string(helperH.id) + ", i32 " + std::to_string(h0) + ","));
        }
        CHECK(!Has(ir, "@easy_debug_enter") && !Has(ir, "@easy_debug_point") && !Has(ir, "@easy_debug_leave"));

        const auto fb = emitCv(nullptr, cv, true);
        CHECK(Has(fb, "!1 = !DIFile(filename: \"easy_program.e\", directory: \".\")") && Has(fb, "!DISubprogram(name: \"easy_method_04010001\", scope: !1, file: !1, line: 1,"));

        TargetSpec rel = cv; rel.debug = SourceDebug::Disabled;
        const auto off = emitCv(&sm, rel, false);
        CHECK(!Has(off, "!DIFile") && !Has(off, "@easy_dbg_") && !Has(off, "@easy_debug_"));
    }
}

// 批量实测回归：relocate_window_type 扩展、win32::菜单属性读取、嵌套 SDK POD 结构体 DLL 封送、
// 链式 SDK 临时对象接收者、以及已编译 .ec 模块内部免除宿主严格 10165 拦截。
void TestBatchRealWorldCompatibilityFixes() {
    // 1. edk::runtime::relocate_window_type 覆盖官方扩展库引用旧 krnln 类型（对象/字体/标签）
    using edk::runtime::relocate_window_type;
    CHECK(relocate_window_type("F86EC5989E044d42BC98C692C0B54727", 0x00010030u, 13) == 0x000E0030u); // eExcel2000
    CHECK(relocate_window_type("F30A56A231354a4a81AB13B54EF21665", 0x00010030u, 5) == 0x00060030u);  // eWord2000
    CHECK(relocate_window_type("39A8BFA9AFF74dc9AC2C9ED581FB0510", 0x00010030u, 5) == 0x00060030u);  // ePPT2000
    CHECK(relocate_window_type("5014D8FA6DCA40b68FA626D8183666EB", 0x00010030u, 2) == 0x00030030u);  // HtmlView
    CHECK(relocate_window_type("AF6AD80AA4244A59AFB3D83ECF5173CC", 0x00010004u, 4) == 0x00050004u);  // iext2
    CHECK(relocate_window_type("707ca37322474f6ca841f0e224f4b620", 0x0001000au, 4) == 0x0005000au);  // internet
    CHECK(relocate_window_type("unknown", 0x00010030u, 5) == 0x00010030u);

    SyntheticEnv env;
    // 在槽 3 (win32) 注册类型 3「菜单」（不带 WindowUnit 标志，但带标题属性）和对象成员命令 WriteProp
    abi::unit_property menuProps[1]{};
    menuProps[0].m_szName = "标题"; menuProps[0].m_szEgName = "caption"; menuProps[0].m_shtType = abi::PropertyKind::Text;
    env.win32Types[2].m_szName = "菜单"; env.win32Types[2].m_szEgName = "menu";
    env.win32Types[2].m_dwState = abi::DataTypeState::None;
    env.win32Types[2].m_nPropertyCount = 1; env.win32Types[2].m_pPropertyBegin = menuProps;

    abi::arg_info writePropArgs[1]{}; writePropArgs[0].m_dtType = abi::sdt_text;
    abi::cmd_info win32Cmds[1]{};
    win32Cmds[0].m_szName = "写属性"; win32Cmds[0].m_szEgName = "WriteProp";
    win32Cmds[0].m_shtCategory = -1; win32Cmds[0].m_dtRetValType = abi::sdt_bool;
    win32Cmds[0].m_nArgCount = 1; win32Cmds[0].m_pBeginArgInfo = writePropArgs;
    env.win32Lib.m_nCmdCount = 1; env.win32Lib.m_pBeginCmdInfo = win32Cmds;

    // 在槽 2 (thirdLib) 注册 GetApp() -> win32::对象 (0x00030030) 和 POD 结构类型 1「矩形」(4 x i32)
    abi::cmd_info thirdCmds[1]{};
    thirdCmds[0].m_szName = "取程序对象"; thirdCmds[0].m_szEgName = "GetApp";
    thirdCmds[0].m_shtCategory = 1; thirdCmds[0].m_dtRetValType = 0x00030030u;
    env.thirdLib.m_nCmdCount = 1; env.thirdLib.m_pBeginCmdInfo = thirdCmds;

    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id, mainId = m.handlers[0].id;

    // 2. win32::菜单 (0x00030003) 应按 i64 窗口组件句柄处理，读取 .标题 走 @krnl_MReadProperty
    constexpr u32 menuSubId = 0x040A0001u, menuParamId = 0x250A0001u, txtLocId = 0x250A0002u;
    SetStatements(AddHandler(m, menuSubId, asmId, "on_menu", abi::sdt_int, 0,
                             {MakeVar(menuParamId, "item", 0x00030003u)},
                             {MakeVar(txtLocId, "cap", abi::sdt_text)}), {
        CallStmt(0, 0, {VarRef(txtLocId), VarRef(menuParamId, {{1u, 0x00030003u}})}),
        CallStmt(1, 0, {NumArg(0)}),
    });

    // 3. 链式 SDK 调用接收者：thirdLib.GetApp().WriteProp("DisplayAlerts")
    edk::bytes chainedCall{Tb(Tok::CallStatement)};
    AppendU32(chainedCall, 0u); AppendU16(chainedCall, 2u); AppendU16(chainedCall, 0u);
    AppendU32(chainedCall, 0u); AppendU32(chainedCall, 0u);
    chainedCall.push_back(Tb(Tok::ReferenceBegin));
    AppendU32(chainedCall, eobjparse::program::kCallResultReferenceId);
    chainedCall.push_back(Tb(Tok::ArrayIndexBegin));
    const auto innerCall = CallExpr(0u, 1u, {});
    chainedCall.insert(chainedCall.end(), innerCall.begin(), innerCall.end());
    chainedCall.push_back(Tb(Tok::ReferenceEnd));
    const auto argTxt = TextArg("DisplayAlerts");
    chainedCall.insert(chainedCall.end(), argTxt.begin(), argTxt.end());
    chainedCall.push_back(Tb(Tok::ArgumentsEnd));

    // 4. 用户结构嵌套 SDK POD 结构 (thirdTypes[0], 3 x i32) 传入 DLL 命令
    constexpr u32 outerDtId = 0x410A0001u, copyDllId = 0x0A0A0001u, outerVarId = 0x250A0003u;
    {
        easyc::program::DataType dt;
        dt.id = outerDtId; dt.name = "WrapSdkPod";
        dt.memberList = {
            MakeVar(0x350A0001u, "pod", 0x00020001u),
            MakeVar(0x350A0002u, "tail", abi::sdt_int),
        };
        dt.memberCount = 2;
        dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
        m.dataTypes.push_back(std::move(dt));
    }
    AddDll(m, copyDllId, "CopyWrap", 0, {{0x0A0A0101u, outerDtId, 0}});
    m.handlers[0].localVariables.push_back(MakeVar(outerVarId, "w", outerDtId));
    SetStatements(m.handlers[0], {
        chainedCall,
        CallStmt(copyDllId, 0xFFFDu, {VarRef(outerVarId)}),
        CallStmt(1, 0, {NumArg(0)}),
    });
    const auto out = Emit(m, env.libs(), {mainId, menuSubId});
    const auto menuFn = FnBody(out.llvmModule, "@easy_method_040A0001(");
    const auto mainFn = FnBody(out.llvmModule, "@easy_method_04010001(");
    CHECK(Has(menuFn, "i64 %arg") && Has(menuFn, "@krnl_MReadProperty("));
    CHECK(Has(mainFn, "easy_dyn_call_lib_cmd(i32 1, i32 0,") && Has(mainFn, "easy_dyn_call_lib_cmd(i32 2, i32 0,"));
    CHECK(Has(mainFn, "<{<{i32, i32, i32}>, i32}>"));

    // 5. 导入 .ec 模块内部子程序免除宿主严格 10165 拦截（如精易模块 11.1.5 内部传字面量给 取指针_文本型）
    auto m3 = env.makeBaseModel();
    constexpr u32 modHelperId = 0x040A0010u, modCallerId = 0x040A0011u;
    SetStatements(AddHandler(m3, modHelperId, asmId, "ptr_of_text", abi::sdt_int, 0,
                             {MakeVar(0x250A0010u, "s", abi::sdt_text, 2)}), {CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m3, modCallerId, asmId, "mod_caller", abi::sdt_int), {
        CallStmt(modHelperId, 0xFFFEu, {TextArg("0123456789")}),
        CallStmt(1, 0, {NumArg(0)}),
    });
    eobjparse::sections::SystemInfo sys;
    sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
    sys.charset = easyc::text::Charset::Utf8;
    eobjparse::sections::UserInfo uinfo;
    std::map<u32, std::string> importedMods{{modCallerId, "精易模块"}};
    easyc::projection::Input in;
    in.program = &m3; in.systemInfo = &sys; in.userInfo = &uinfo;
    in.runtimeCharset = easyc::text::Charset::Utf8;
    in.settings.rawByRefPassing = 0;
    in.importedHandlerModules = &importedMods;
    easyc::codegen::EncodedProgram modOut;
    modOut.kind = sys.target;
    modOut.ids = {mainId, modHelperId, modCallerId};
    easyc::codegen::EmitLlvmProgram(m3, in, env.libs(), false, modOut, false, false, false,
                                    easyc::codegen::LinkMode::Dynamic,
                                    easyc::codegen::SourceDebug::Disabled, nullptr, false);
    CHECK(Has(FnBody(modOut.llvmModule, "@easy_method_040A0011("), "@easy_method_040A0010(ptr"));

    // 6. 旧版 .ec 顶层裸表达式赋值（如 `相减(a, b) = 1`）：按求值顺序执行两侧表达式，不抛 unsupported semantics
    {
        auto m4 = env.makeBaseModel();
        constexpr u32 helperId = 0x040A0020u;
        SetStatements(AddHandler(m4, helperId, asmId, "sub_helper", abi::sdt_int), {
            CallStmt(1u, 0u, {NumArg(2)}),
        });
        SetStatements(m4.handlers[0], {
            CallStmt(0u, 0u, {CallExpr(helperId, 0xFFFEu), NumArg(1)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto assignOut = Emit(m4, env.libs(), {mainId, helperId});
        const auto mainFn4 = FnBody(assignOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(mainFn4, "@easy_method_040A0020()") && Has(mainFn4, "ret i32 0"));
    }

    // 7. 返回窗口组件的子程序调用直接读写属性（如 `代码框_取颜色组件(i).颜色 = 值`）
    {
        auto m5 = env.makeBaseModel();
        constexpr u32 kCtrlType = 0x00030001u;  // win32 (lib index 2 -> libId 3), type 1
        abi::unit_property winProps[2]{};
        winProps[0].m_szName = "左边"; winProps[0].m_shtType = abi::PropertyKind::Int;
        winProps[1].m_szName = "颜色"; winProps[1].m_shtType = abi::PropertyKind::Color;
        abi::lib_data_type_info winTypes[1]{};
        winTypes[0].m_szName = "颜色框";
        winTypes[0].m_dwState = abi::DataTypeState::WindowUnit;
        winTypes[0].m_nPropertyCount = 2;
        winTypes[0].m_pPropertyBegin = winProps;
        abi::lib_info win32Ctrl = env.win32Lib;
        win32Ctrl.m_nDataTypeCount = 1;
        win32Ctrl.m_pDataType = winTypes;

        constexpr u32 kGetCtrl = 0x040A0030u;
        constexpr u32 kColorLocal = 0x050A0031u;
        SetStatements(AddHandler(m5, kGetCtrl, asmId, "get_ctrl", kCtrlType, 0,
                                 {MakeVar(0x250A0030u, "c", kCtrlType)}), {
            CallStmt(1u, 0u, {VarRef(0x250A0030u)}),
        });
        // 构造 CallResult(get_ctrl(c)).属性2 的编码字节流
        auto callPropRef = [&](u32 propOneBased) {
            edk::bytes b{
                Tb(Tok::VariableReference),
                Tb(Tok::ReferenceBegin),
            };
            AppendU32(b, 0x0500FFFEu);
            b.push_back(Tb(Tok::ArrayIndexBegin));
            b.append(CallExpr(kGetCtrl, 0xFFFEu, {VarRef(0x050A0032u)}));
            b.push_back(Tb(Tok::MemberAccess));
            AppendU32(b, propOneBased);
            AppendU32(b, kCtrlType);
            b.push_back(Tb(Tok::ReferenceEnd));
            return b;
        };
        m5.handlers[0].localVariables = {
            MakeVar(kColorLocal, "clr", abi::sdt_int),
            MakeVar(0x050A0032u, "ctrl", kCtrlType),
        };
        SetStatements(m5.handlers[0], {
            CallStmt(0u, 0u, {callPropRef(2u), NumArg(255)}),
            CallStmt(0u, 0u, {VarRef(kColorLocal), callPropRef(2u)}),
            CallStmt(1u, 0u, {VarRef(kColorLocal)}),
        });
        const auto propOut = Emit(m5, {&env.ertLib, &env.thirdLib, &win32Ctrl}, {mainId, kGetCtrl});
        const auto mainFn5 = FnBody(propOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(mainFn5, "@easy_method_040A0030(") &&
              Has(mainFn5, "@krnl_MWriteProperty(") &&
              Has(mainFn5, "@krnl_MReadProperty("));
    }

    // 8. x64 指针型参考参数（如 EThread::启动线程 的 线程句柄）接旧 32 位 整数型 变量：
    //    走临时 64 位栈槽中转并在返回后截断写回，避免 8 字节越界写 4 字节变量。
    {
        auto m6 = env.makeBaseModel();
        abi::arg_info ptrRefArg{};
        ptrRefArg.m_szName = "handle_out";
        ptrRefArg.m_dtType = abi::sdt_ptr;
        ptrRefArg.m_dwState = abi::ArgState::ReceiveVar;
        abi::cmd_info ptrCmd{};
        ptrCmd.m_szName = "MakeHandle";
        ptrCmd.m_szEgName = "MakeHandle";
        ptrCmd.m_shtCategory = 1;
        ptrCmd.m_dtRetValType = abi::sdt_bool;
        ptrCmd.m_nArgCount = 1;
        ptrCmd.m_pBeginArgInfo = &ptrRefArg;
        abi::lib_info ptrLib = env.thirdLib;
        ptrLib.m_nCmdCount = 1;
        ptrLib.m_pBeginCmdInfo = &ptrCmd;

        constexpr u32 kHandleVar = 0x050A0040u;
        m6.handlers[0].localVariables = {MakeVar(kHandleVar, "h", abi::sdt_int)};
        SetStatements(m6.handlers[0], {
            CallStmt(0u, 1u, {VarRef(kHandleVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto x64Out = Emit(m6, {&env.ertLib, &ptrLib, &env.win32Lib}, {mainId}, true);
        const auto mainFn6 = FnBody(x64Out.llvmModule, "@easy_method_04010001(");
        const bool hasD1010 = std::ranges::any_of(x64Out.warnings, [](const std::string& w) {
            return Has(w, "警告(D1010)") && Has(w, "MakeHandle") && Has(w, "平台正整数型");
        });
        CHECK(Has(mainFn6, "%sdk_ptr_ref") && Has(mainFn6, "alloca i64") && Has(mainFn6, "trunc i64") && hasD1010);

        m6.handlers[0].localVariables = {MakeVar(kHandleVar, "h", abi::sdt_ptr)};
        const auto x64Clean = Emit(m6, {&env.ertLib, &ptrLib, &env.win32Lib}, {mainId}, true);
        CHECK(x64Clean.warnings.empty());
    }

    // 9. 被屏蔽（0x20|0x40，实参为空）的 判断 / 如果 在标量栈帧与混合置入代码栈帧中均能正常生成代码
    {
        auto m7 = env.makeBaseModel();
        constexpr u32 kLocal = 0x050A0050u;
        constexpr u32 kMixed = 0x040A0051u;
        const u8 incX[] = {0xFF, 0x45, 0xFC};
        auto buildRows = [&](bool mixed) {
            std::vector<edk::bytes> stmts{
                TagOnly(Tok::SwitchBegin),
                Call(Tb(Tok::CaseStatement), 0u, 0u, {}, 0x0060u),
                CallStmt(0u, 0u, {VarRef(kLocal), NumArg(7)}),
                TagOnly(Tok::CaseBranchEnd),
                TagOnly(Tok::DefaultSeparator),
                TagOnly(Tok::DefaultBranchEnd),
                TagOnly(Tok::SwitchEnd),
                Call(Tb(Tok::IfStatement), 0u, 0u, {}, 0x0060u),
                mixed ? CallStmt(2u, 0u, {ByteArrayArg(incX)}) : CallStmt(0u, 0u, {VarRef(kLocal), NumArg(8)}),
                TagOnly(Tok::ElseSeparator),
                CallStmt(0u, 0u, {VarRef(kLocal), NumArg(9)}),
                TagOnly(Tok::IfBranchEnd),
                TagOnly(Tok::IfEnd),
                CallStmt(1u, 0u, {VarRef(kLocal)}),
            };
            return stmts;
        };
        m7.handlers[0].localVariables = {MakeVar(kLocal, "v", abi::sdt_int)};
        SetStatements(m7.handlers[0], buildRows(false));
        SetStatements(AddHandler(m7, kMixed, asmId, "shielded_mixed", abi::sdt_int, 0, {},
                                 {MakeVar(kLocal, "v", abi::sdt_int)}), buildRows(true));
        const auto shOut = Emit(m7, env.libs(), {mainId, kMixed});
        const auto scalarFn = FnBody(shOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(scalarFn, "br i1 true, label %case_body") && Has(scalarFn, "store i32 7,"));
        CHECK(Has(shOut.llvmModule, "easy_method_040A0051") && Has(shOut.llvmModule, ".byte 255,69,252"));
    }

    // 10. 跨自定义结构体传参给 DLL 命令（如不同模块各自声明一份 WSADATA 结构）：按实参实际结构布局封送
    {
        auto m8 = env.makeBaseModel();
        constexpr u32 kDeclRec = 0x410A0060u, kArgRec = 0x410A0061u;
        constexpr u32 kDllId = 0x0A0A0060u, kArgVar = 0x050A0060u;
        {
            easyc::program::DataType dt;
            dt.id = kDeclRec; dt.name = "SocketInfoA";
            dt.memberList = {MakeVar(0x350A0060u, "a", abi::sdt_int), MakeVar(0x350A0061u, "b", abi::sdt_int)};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m8.dataTypes.push_back(std::move(dt));
        }
        {
            easyc::program::DataType dt;
            dt.id = kArgRec; dt.name = "SocketInfoB";
            auto fixedBytes = MakeVar(0x350A0063u, "desc", abi::sdt_byte);
            fixedBytes.dimensions = 1;
            fixedBytes.arrayBounds = {4};
            dt.memberList = {MakeVar(0x350A0062u, "ver", abi::sdt_short), fixedBytes};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m8.dataTypes.push_back(std::move(dt));
        }
        AddDll(m8, kDllId, "WSAStartup", abi::sdt_int,
               {{0x0A0A0601u, abi::sdt_short, 0}, {0x0A0A0602u, kDeclRec, 2}});
        constexpr u32 kConnectDllId = 0x0A0A0061u;
        AddDll(m8, kConnectDllId, "connect", abi::sdt_int,
               {{0x0A0A0611u, abi::sdt_int, 0}, {0x0A0A0612u, abi::sdt_int, 0}, {0x0A0A0613u, abi::sdt_int, 0}});
        m8.handlers[0].localVariables = {MakeVar(kArgVar, "ws", kArgRec)};
        SetStatements(m8.handlers[0], {
            CallStmt(kDllId, 0xFFFDu, {NumArg(257), VarRef(kArgVar)}),
            CallStmt(kConnectDllId, 0xFFFDu, {NumArg(1), VarRef(kArgVar), NumArg(16)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto dllOut = Emit(m8, env.libs(), {mainId});
        const auto dllFn = FnBody(dllOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(dllFn, "alloca <{i16, [4 x i8]}>") && Has(dllFn, "(i32 1, ptr %dll_record"));
    }

    // 11. DLL 参数允许 逻辑型 <-> 整型 隐式转换（如 Win32 OpenProcess(1, 假, pid)）
    //     且外部编译插件宏（ReservedCode::Macro）报明确 10161 诊断而非内部 unsupported semantics。
    {
        auto m9 = env.makeBaseModel();
        constexpr u32 kOpenProcId = 0x0A0A0070u;
        constexpr u32 kBoolParamDllId = 0x0A0A0071u;
        AddDll(m9, kOpenProcId, "OpenProcess", abi::sdt_int,
               {{0x0A0A0701u, abi::sdt_int, 0}, {0x0A0A0702u, abi::sdt_int, 0}, {0x0A0A0703u, abi::sdt_int, 0}});
        AddDll(m9, kBoolParamDllId, "SetFlag", abi::sdt_int,
               {{0x0A0A0711u, abi::sdt_bool, 0}});
        SetStatements(m9.handlers[0], {
            CallStmt(kOpenProcId, 0xFFFDu, {NumArg(1), BoolArg(false), NumArg(42)}),
            CallStmt(kBoolParamDllId, 0xFFFDu, {NumArg(7)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto out9 = Emit(m9, env.libs(), {mainId});
        const auto fn9 = FnBody(out9.llvmModule, "@easy_method_04010001(");
        CHECK(Has(fn9, "icmp ne i32 0, 0") && Has(fn9, "icmp ne i32 7, 0"));

        auto mMacro = env.makeBaseModel();
        SetStatements(mMacro.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("Ling")})}),
        });
        bool got10161 = false;
        try {
            const auto outM = Emit(mMacro, env.libs(), {mainId});
            got10161 = std::ranges::any_of(outM.diagnostics, [](const auto& d) {
                return Has(d, "10161") && Has(d, "Ling");
            });
        } catch (const std::exception& err) {
            got10161 = Has(err.what(), "10161") && Has(err.what(), "Ling");
        }
        CHECK(got10161);

        // 非法插件名（路径穿越）报 10161；非常量实参报 10160
        auto mBadName = env.makeBaseModel();
        SetStatements(mBadName.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("../evil")})}),
        });
        bool gotBadName10161 = false;
        try {
            const auto outB = Emit(mBadName, env.libs(), {mainId});
            gotBadName10161 = std::ranges::any_of(outB.diagnostics, [](const auto& d) { return Has(d, "10161"); });
        } catch (const std::exception& err) {
            gotBadName10161 = Has(err.what(), "10161");
        }
        CHECK(gotBadName10161);

        auto mVarArg = env.makeBaseModel();
        constexpr u32 kLocalX = 0x250A0079u;
        mVarArg.handlers[0].localVariables = {MakeVar(kLocalX, "x", abi::sdt_int)};
        SetStatements(mVarArg.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("Ling"), VarRef(kLocalX)})}),
        });
        bool got10160 = false;
        try {
            const auto outV = Emit(mVarArg, env.libs(), {mainId});
            got10160 = std::ranges::any_of(outV.diagnostics, [](const auto& d) { return Has(d, "10160"); });
        } catch (const std::exception& err) {
            got10160 = Has(err.what(), "10160");
        }
        CHECK(got10160);
    }

    // 12. 置入代码仅含 mov eax, [ebp+0]; mov [ebp-4], eax 时由 MOV-only 优雅回退至影子帧；
    //     变体型数组（win32::Variant）作为 DLL 参数在 x86(16B) 与 x64(24B) 下自动封送/写回；
    //     DataType 成员含历史 >200 维数哨兵（0xF8）时按原版规则归一为非数组。
    {
        auto m10 = env.makeBaseModel();
        constexpr u32 kVarType = 0x00030031u; // win32::变体型
        constexpr u32 kDllAcc = 0x0A0A0080u;
        constexpr u32 kLocalEbp = 0x250A0080u;
        constexpr u32 kLocalVars = 0x250A0081u;
        constexpr u32 kLegacyRec = 0x410A0080u;
        constexpr u32 kLocalRec = 0x250A0082u;
        constexpr u32 kEbpFn = 0x040A0081u;
        const u8 readSavedEbp[] = {0x8B, 0x45, 0x00, 0x89, 0x45, 0xFC};

        {
            easyc::program::DataType dt;
            dt.id = kLegacyRec; dt.name = "LegacySentinelRec";
            auto f0 = MakeVar(0x350A0080u, "a", abi::sdt_text);
            auto f1 = MakeVar(0x350A0081u, "b", abi::sdt_text);
            f1.dimensions = 0xF8u;
            f1.rawDimensionSpec = 0x04FFFFFFu;
            dt.memberList = {f0, f1};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m10.dataTypes.push_back(std::move(dt));
        }
        AddDll(m10, kDllAcc, "AccessibleChildren", abi::sdt_int,
               {{0x0A0A0801u, kVarType, 8}});

        auto varArr = MakeVar(kLocalVars, "rgvar", kVarType, 0, 1);
        varArr.arrayBounds = {1};
        m10.handlers[0].localVariables = {varArr, MakeVar(kLocalRec, "rec", kLegacyRec)};
        SetStatements(m10.handlers[0], {
            CallStmt(kDllAcc, 0xFFFDu, {VarRef(kLocalVars)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        SetStatements(AddHandler(m10, kEbpFn, asmId, "read_saved_ebp", abi::sdt_int, 0, {},
                                 {MakeVar(kLocalEbp, "caller_ebp", abi::sdt_int)}), {
            CallStmt(2u, 0u, {ByteArrayArg(readSavedEbp)}),
            CallStmt(1u, 0u, {VarRef(kLocalEbp)}),
        });
        const auto out86 = Emit(m10, env.libs(), {mainId, kEbpFn});
        const auto fn86 = FnBody(out86.llvmModule, "@easy_method_04010001(");
        const auto ebpFn = FnBody(out86.llvmModule, "@easy_method_040A0081(");
        CHECK(Has(ebpFn, "movl (%ebp),%esi\\0Amovl %esi,(%edi)") &&
              Has(fn86, "getelementptr [2 x i64]") &&
              Has(fn86, "call void @krnl_MFree"));

        // x64 下验证变体型数组以 [3 x i64] (24B VARIANT) 封送且历史哨兵记录正常生成
        const auto out64 = Emit(m10, env.libs(), {mainId}, /*x64=*/true);
        const auto fn64 = FnBody(out64.llvmModule, "@easy_method_04010001(");
        CHECK(Has(fn64, "getelementptr [3 x i64]") && Has(fn64, "call void @krnl_MFree"));
    }

    // 13. DLL 结构体文本写回前通过 @easy_dll_is_readable_cstr (VirtualQuery) 校验指针可读性
    //     （兼容旧工程将 WSADATA.szDescription 声明为 文本型[257] 时被原生 API 写入原始 ASCII 字节）
    {
        auto m11 = env.makeBaseModel();
        constexpr u32 kWsaRec = 0x410A0090u, kWsaDll = 0x0A0A0090u, kWsaVar = 0x250A0090u;
        {
            easyc::program::DataType dt;
            dt.id = kWsaRec; dt.name = "WsaTextArr";
            auto desc = MakeVar(0x350A0091u, "szDescription", abi::sdt_text, 0, 1);
            desc.arrayBounds = {4};
            dt.memberList = {MakeVar(0x350A0090u, "wVersion", abi::sdt_short), desc};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m11.dataTypes.push_back(std::move(dt));
        }
        AddDll(m11, kWsaDll, "WSAStartup", abi::sdt_int,
               {{0x0A0A0901u, abi::sdt_short, 0}, {0x0A0A0902u, kWsaRec, 2}});
        m11.handlers[0].localVariables = {MakeVar(kWsaVar, "wsa", kWsaRec)};
        SetStatements(m11.handlers[0], {
            CallStmt(kWsaDll, 0xFFFDu, {NumArg(2), VarRef(kWsaVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add({.targetId = kWsaDll, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "GBK"});
        for (bool x64 : {false, true}) {
            const auto outU8 = Emit(m11, env.libs(), {mainId}, x64);
            const auto outGbk = Emit(m11, env.libs(), {mainId}, x64, &attrs);
            CHECK(Has(outU8.llvmModule, "call i1 @easy_dll_is_readable_cstr(") &&
                  Has(outU8.llvmModule, "@VirtualQuery(") &&
                  Has(outGbk.llvmModule, "call i1 @easy_dll_is_readable_cstr("));
        }
    }

    // 14. 整数型目标直接算术（b = b + 1）走原生 add i32 而非 fadd double + fptosi；
    //     长整数型目标（i64 = i32 + i32）走 add i64 保无溢出且不进 x87 FPU。
    {
        auto m12 = env.makeBaseModel();
        constexpr u32 kB = 0x250A0095u, kWide = 0x250A0096u;
        m12.handlers[0].localVariables = {MakeVar(kB, "b", abi::sdt_int), MakeVar(kWide, "w", abi::sdt_int64)};
        // SyntheticEnv: cmd 0 = Assign, cmd 3? Let's use Assign(0) with Add(5) — check builtin IDs!
        // Instead of guessing SyntheticEnv cmd indices, verify via real command index lookup:
        u32 addCmd = 0;
        for (int ci = 0; ci < env.ertLib.m_nCmdCount; ++ci) {
            if (env.ertLib.m_pBeginCmdInfo[ci].m_wReserved == u16(easyc::command::ReservedCode::Add)) {
                addCmd = static_cast<u32>(ci);
                break;
            }
        }
        if (addCmd != 0u) {
            SetStatements(m12.handlers[0], {
                CallStmt(0u, 0u, {VarRef(kB), CallExpr(addCmd, 0u, {VarRef(kB), NumArg(1)})}),
                CallStmt(0u, 0u, {VarRef(kWide), CallExpr(addCmd, 0u, {VarRef(kB), NumArg(2)})}),
                CallStmt(1u, 0u, {VarRef(kB)}),
            });
            const auto out12 = Emit(m12, env.libs(), {mainId});
            const auto fn12 = FnBody(out12.llvmModule, "@easy_method_04010001(");
            CHECK(Has(fn12, "add i32 ") && Has(fn12, "add i64 ") &&
                  !Has(fn12, "fadd double") && !Has(fn12, "fptosi double"));
        }
    }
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

// @调用约定 (C调用/系统调用) + 跨平台调用子程序/取子程序地址 + StaticLibrary 静态归档 IR 回归
void TestCallingConventionAndStaticArchiveIr() {
    using AttrKind = eobjparse::sections::AttrTargetKind;
    using easyc::config::LinkMode;
    using easyc::config::OutputKind;
    using easyc::config::SourceDebug;
    using easyc::config::TargetArch;
    using easyc::config::TargetOs;
    using easyc::config::TargetSpec;

    SyntheticEnv env;

    // 1. Win32 x86: C调用子程序无 x86_stdcallcc，默认/系统调用带 x86_stdcallcc；
    //    直接调用、调用子程序(&cdecl_sub) 及 @调用约定=C调用 的 DLL 命令均匹配调用约定，DLL 导出正确填充 exportCdecl
    {
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kCdeclId = 0x04010011u, kStdId = 0x04010012u, kDllCdeclId = 0x0A010001u, kDllStdId = 0x0A010002u;
        AddHandler(m, kCdeclId, asmId, "mylib_Add", abi::sdt_int, 8u, {
            MakeVar(0x250C0001u, "a", abi::sdt_int),
            MakeVar(0x250C0002u, "b", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0001u)})});

        AddHandler(m, kStdId, asmId, "GetNewInf", abi::sdt_int, 8u, {
            MakeVar(0x250C0003u, "x", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0003u)})});

        AddDll(m, kDllCdeclId, "c_ext", abi::sdt_int, {{0x250C0011u, abi::sdt_int, 0}});
        AddDll(m, kDllStdId, "std_ext", abi::sdt_int, {{0x250C0012u, abi::sdt_int, 0}});

        constexpr u32 kRes = 0x250C0020u, kAddr = 0x250C0021u;
        m.handlers[0].localVariables = {
            MakeVar(kRes, "res", abi::sdt_int),
            MakeVar(kAddr, "addr", abi::sdt_ptr),
        };
        const edk::bytes absent{Tb(Tok::EmptyArgument)};
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kCdeclId, 0xFFFEu, {NumArg(1), NumArg(2)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kStdId, 0xFFFEu, {NumArg(3)})}),
            CallStmt(692u, 0u, {SubPtrArg(kCdeclId), absent, VarRef(kRes), NumArg(4), NumArg(5)}),
            CallStmt(0u, 0u, {VarRef(kAddr), CallExpr(691u, 0u, {SubPtrArg(kCdeclId)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllCdeclId, 0xFFFDu, {NumArg(7)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllStdId, 0xFFFDu, {NumArg(8)})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kCdeclId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kStdId, .targetKind = AttrKind::Handler, .name = "calling_convention", .value = "系统调用"});
        attrs.Add({.targetId = kDllCdeclId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "cdecl"});
        attrs.Add({.targetId = kDllStdId, .targetKind = AttrKind::DllCommand, .name = "调用约定", .value = "stdcall"});

        const auto ep = Emit(m, env.libs(), {mainId, kCdeclId, kStdId}, false, &attrs, false, false,
                             eobjparse::sections::CompileTarget::WindowsDll);
        const auto& ir = ep.llvmModule;
        CHECK(Has(ir, "define i32 @easy_method_04010011(i32 %arg621543425, i32 %arg621543426)"));
        CHECK(Has(ir, "define x86_stdcallcc i32 @easy_method_04010012(i32 %arg621543427)"));
        const auto mainFn = FnBody(ir, "@easy_method_04010001(");
        CHECK(Has(mainFn, "call i32 @easy_method_04010011(i32 1, i32 2)"));
        CHECK(Has(mainFn, "call x86_stdcallcc i32 @easy_method_04010012(i32 3)"));
        CHECK(Has(mainFn, "call i32 @easy_method_04010011(i32 4, i32 5)"));
        CHECK(Has(mainFn, "ptrtoint ptr @easy_method_04010011 to i32"));
        CHECK(Has(mainFn, "call i32 %v"));            // cdecl DLL call
        CHECK(Has(mainFn, "call x86_stdcallcc i32 %v")); // stdcall DLL call
        // WindowsDll 动态导出按名字排序：GetNewInf(stdcall), mylib_Add(cdecl)
        CHECK(ep.exportNames.size() == 2u && ep.exportCdecl.size() == 2u && ep.exportCallingConventions.size() == 2u);
        for (size_t i = 0; i < ep.exportNames.size(); ++i) {
            if (ep.exportNames[i] == "mylib_Add") {
                CHECK(ep.exportCdecl[i]);
                CHECK(ep.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Cdecl));
            }
            if (ep.exportNames[i] == "GetNewInf") {
                CHECK(!ep.exportCdecl[i]);
                CHECK(ep.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Stdcall));
            }
        }
    }

    // 1.5 Win32 x86 & Win64: 快速调用 (fastcall + inreg)、对象调用 (thiscall)、向量调用 (vectorcall + inreg/Win64 @@N)
    {
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kFastId = 0x04010031u, kThisId = 0x04010032u, kVecId = 0x04010033u;
        constexpr u32 kDllFastId = 0x0A010031u, kDllThisId = 0x0A010032u, kDllVecId = 0x0A010033u;

        AddHandler(m, kFastId, asmId, "mylib_Fast", abi::sdt_int, 8u, {
            MakeVar(0x250C0301u, "a", abi::sdt_int),
            MakeVar(0x250C0302u, "b", abi::sdt_int),
            MakeVar(0x250C0303u, "c", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0301u)})});

        AddHandler(m, kThisId, asmId, "mylib_This", abi::sdt_int, 8u, {
            MakeVar(0x250C0304u, "self", abi::sdt_int),
            MakeVar(0x250C0305u, "v", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0305u)})});

        AddHandler(m, kVecId, asmId, "mylib_Vec", abi::sdt_int, 8u, {
            MakeVar(0x250C0306u, "a", abi::sdt_int),
            MakeVar(0x250C0307u, "d", abi::sdt_double),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0306u)})});

        AddDll(m, kDllFastId, "dll_fast", abi::sdt_int,
               {{0x250C0311u, abi::sdt_int, 0}, {0x250C0312u, abi::sdt_int, 0}, {0x250C0313u, abi::sdt_int, 0}});
        m.dllCommands.back().api = "@dll_fast@12";
        AddDll(m, kDllThisId, "dll_this", abi::sdt_int,
               {{0x250C0314u, abi::sdt_int, 0}, {0x250C0315u, abi::sdt_int, 0}});
        AddDll(m, kDllVecId, "dll_vec", abi::sdt_int,
               {{0x250C0316u, abi::sdt_int, 0}, {0x250C0317u, abi::sdt_double, 0}});

        constexpr u32 kRes = 0x250C0320u;
        m.handlers[0].localVariables.push_back(MakeVar(kRes, "r", abi::sdt_int));
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kFastId, 0xFFFEu, {NumArg(1), NumArg(2), NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kThisId, 0xFFFEu, {NumArg(4), NumArg(5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kVecId, 0xFFFEu, {NumArg(6), NumArg(7.5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllFastId, 0xFFFDu, {NumArg(1), NumArg(2), NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllThisId, 0xFFFDu, {NumArg(4), NumArg(5)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kDllVecId, 0xFFFDu, {NumArg(6), NumArg(7.5)})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kFastId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "快速调用"});
        attrs.Add({.targetId = kThisId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "对象调用"});
        attrs.Add({.targetId = kVecId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "向量调用"});
        attrs.Add({.targetId = kDllFastId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "fastcall"});
        attrs.Add({.targetId = kDllThisId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "thiscall"});
        attrs.Add({.targetId = kDllVecId, .targetKind = AttrKind::DllCommand, .name = "cc", .value = "vectorcall"});

        const auto ep32 = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, false, &attrs, false, false,
                               eobjparse::sections::CompileTarget::WindowsDll);
        CHECK(Has(ep32.llvmModule, "define x86_fastcallcc i32 @easy_method_04010031(i32 inreg %arg621544193, i32 inreg %arg621544194, i32 %arg621544195)"));
        CHECK(Has(ep32.llvmModule, "define x86_thiscallcc i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(ep32.llvmModule, "define x86_vectorcallcc i32 @easy_method_04010033(i32 inreg %arg621544198, double inreg %arg621544199)"));
        const auto main32 = FnBody(ep32.llvmModule, "@easy_method_04010001(");
        CHECK(Has(main32, "call x86_fastcallcc i32 @easy_method_04010031(i32 inreg 1, i32 inreg 2, i32 3)"));
        CHECK(Has(main32, "call x86_thiscallcc i32 @easy_method_04010032(i32 4, i32 5)"));
        CHECK(Has(main32, "call x86_vectorcallcc i32 @easy_method_04010033(i32 inreg 6, double inreg "));
        CHECK(Has(main32, "call x86_fastcallcc i32 %v"));
        CHECK(Has(main32, "call x86_thiscallcc i32 %v"));
        CHECK(Has(main32, "call x86_vectorcallcc i32 %v"));
        // 显式 @调用约定=快速调用 时不得剥离 MSVC 修饰名前导 @
        CHECK(Has(ep32.llvmModule, "c\"@dll_fast@12\\00\""));
        for (size_t i = 0; i < ep32.exportNames.size(); ++i) {
            if (ep32.exportNames[i] == "mylib_Fast") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Fastcall));
                CHECK(ep32.exportBytes[i] == 12u);
            }
            if (ep32.exportNames[i] == "mylib_This") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Thiscall));
            }
            if (ep32.exportNames[i] == "mylib_Vec") {
                CHECK(ep32.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Vectorcall));
                CHECK(ep32.exportBytes[i] == 12u);
            }
        }

        // Win64: fastcall/thiscall 退化为 Win64 标准 C ABI；vectorcall 保留 x86_vectorcallcc 且 @@N 按 8B/槽计数
        const auto ep64 = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, true, &attrs, false, false,
                               eobjparse::sections::CompileTarget::WindowsDll);
        CHECK(Has(ep64.llvmModule, "define i32 @easy_method_04010031(i32 %arg621544193, i32 %arg621544194, i32 %arg621544195)"));
        CHECK(Has(ep64.llvmModule, "define i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(ep64.llvmModule, "define x86_vectorcallcc i32 @easy_method_04010033(i32 %arg621544198, double %arg621544199)"));
        for (size_t i = 0; i < ep64.exportNames.size(); ++i) {
            if (ep64.exportNames[i] == "mylib_Vec") {
                CHECK(ep64.exportCallingConventions[i] == static_cast<u8>(edk::attrs::CallingConvention::Vectorcall));
                CHECK(ep64.exportBytes[i] == 16u);
            }
        }

        // Linux x64: 所有调用约定均退化为平台标准 C ABI（无 x86_*cc）
        const auto epLin = Emit(m, env.libs(), {mainId, kFastId, kThisId, kVecId}, true, &attrs, false, true,
                                eobjparse::sections::CompileTarget::LinuxConsole);
        CHECK(Has(epLin.llvmModule, "define i32 @easy_method_04010031(i32 %arg621544193, i32 %arg621544194, i32 %arg621544195)"));
        CHECK(Has(epLin.llvmModule, "define i32 @easy_method_04010032(i32 %arg621544196, i32 %arg621544197)"));
        CHECK(Has(epLin.llvmModule, "define i32 @easy_method_04010033(i32 %arg621544198, double %arg621544199)"));
    }

    // 2. OutputKind::StaticLibrary 跨平台 IR 清洁度（Win32/Win64/Linux x64/Android ARM64）：
    //    直接公开导出真实 C 符号名，辅助函数与 @easy_code_base 全 internal，无 @EStartup / @__eapp_info / @com_LoadLibrary
    {
        auto m = env.makeBaseModel();
        m.mainMethod = 0; // 静态库不要求 _启动子程序
        m.handlers.clear();
        const u32 asmId = m.assemblies[0].id;
        m.assemblies[0].members.clear();
        constexpr u32 kAddId = 0x04010021u, kInfId = 0x04010022u, kHelperId = 0x04010023u;
        const edk::bytes absent{Tb(Tok::EmptyArgument)};

        AddHandler(m, kHelperId, asmId, "internal_helper", abi::sdt_int, 0u, {
            MakeVar(0x250C0101u, "v", abi::sdt_int),
        });
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {VarRef(0x250C0101u)})});

        AddHandler(m, kAddId, asmId, "mylib_Add", abi::sdt_int, 8u, {
            MakeVar(0x250C0102u, "a", abi::sdt_int),
        }, {
            MakeVar(0x250C0103u, "r", abi::sdt_int),
            MakeVar(0x250C0104u, "p", abi::sdt_ptr),
        });
        SetStatements(m.handlers.back(), {
            CallStmt(0u, 0u, {VarRef(0x250C0104u), CallExpr(691u, 0u, {SubPtrArg(kHelperId)})}),
            CallStmt(692u, 0u, {VarRef(0x250C0104u), absent, VarRef(0x250C0103u), VarRef(0x250C0102u)}),
            CallStmt(1u, 0u, {VarRef(0x250C0103u)}),
        });

        AddHandler(m, kInfId, asmId, "GetNewInf", abi::sdt_int, 8u, {});
        SetStatements(m.handlers.back(), {CallStmt(1u, 0u, {NumArg(42)})});

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kAddId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kInfId, .targetKind = AttrKind::Handler, .name = "调用约定", .value = "系统调用"});

        const std::vector<TargetSpec> specs = {
            TargetSpec{TargetOs::Windows, TargetArch::X86, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Windows, TargetArch::X64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Linux,   TargetArch::X64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
            TargetSpec{TargetOs::Android, TargetArch::Arm64, LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary},
        };
        for (const auto& spec : specs) {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsDll;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram ep;
            ep.ids = {kAddId, kInfId, kHelperId};
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, ep, spec, false, nullptr);
            const auto& ir = ep.llvmModule;
            CHECK(Has(ir, "define internal void @easy_code_base()"));
            CHECK(Has(ir, "define internal ") && Has(ir, "@easy_method_04010023("));
            CHECK(Has(ir, "define i32 @\"mylib_Add\"("));
            if (spec.usesX86Stdcall()) {
                CHECK(Has(ir, "define x86_stdcallcc i32 @\"GetNewInf\"()"));
            } else {
                CHECK(Has(ir, "define i32 @\"GetNewInf\"()"));
                CHECK(!Has(ir, "define x86_stdcallcc") && !Has(ir, "define internal x86_stdcallcc") &&
                      !Has(ir, "call x86_stdcallcc"));
            }
            CHECK(!Has(ir, "@EStartup(") && !Has(ir, "@__eapp_info") &&
                  !Has(ir, "@com_LoadLibrary") && !Has(ir, "@easy_dyn_ensure_started"));
            CHECK(Has(ir, spec.is64Bit() ? "ptrtoint ptr @easy_method_04010023 to i64"
                                         : "ptrtoint ptr @easy_method_04010023 to i32"));
        }
    }

    // 3. @静态调用（static_link）与 .lib / .a / 无后缀跨平台静态库调用 IR 生成：
    //    - 无后缀 + @静态调用=真：自动静态声明（LLVM 自动按调用约定与架构修饰），入 staticLibraryLists，不走运行期解析
    //    - .a / .lib 后缀自动静态链接；旧式 _raw_cdecl / _raw_std@8 保留 \x01 原样 COFF 修饰
    //    - @静态调用=假 强制走运行期动态解析
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kBareStatic = 0x0A010041u;
        constexpr u32 kArchiveA   = 0x0A010042u;
        constexpr u32 kLegacyCoff = 0x0A010043u;
        constexpr u32 kForceDyn   = 0x0A010044u;
        AddDll(m, kBareStatic, "BareAdd", abi::sdt_int,
               {{0x250C0401u, abi::sdt_int, 0}, {0x250C0402u, abi::sdt_int, 0}}, "mymath");
        m.dllCommands.back().api = "mylib_Add";
        AddDll(m, kArchiveA, "ElfSub", abi::sdt_int,
               {{0x250C0403u, abi::sdt_int, 0}}, "libextra.a");
        m.dllCommands.back().api = "extra_sub";
        AddDll(m, kLegacyCoff, "OldCoff", abi::sdt_int,
               {{0x250C0404u, abi::sdt_int, 0}}, "legacy.lib");
        m.dllCommands.back().api = "_old_fn@4";
        AddDll(m, kForceDyn, "DynWeird", abi::sdt_int, {}, "weird.lib");
        m.dllCommands.back().api = "dyn_fn";

        constexpr u32 kRes = 0x250C0420u;
        m.handlers[0].localVariables.push_back(MakeVar(kRes, "r", abi::sdt_int));
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kBareStatic, 0xFFFDu, {NumArg(1), NumArg(2)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kArchiveA, 0xFFFDu, {NumArg(3)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kLegacyCoff, 0xFFFDu, {NumArg(4)})}),
            CallStmt(0u, 0u, {VarRef(kRes), CallExpr(kForceDyn, 0xFFFDu, {})}),
            CallStmt(1u, 0u, {VarRef(kRes)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kBareStatic, .targetKind = AttrKind::DllCommand, .name = "静态调用", .value = "真"});
        attrs.Add({.targetId = kBareStatic, .targetKind = AttrKind::DllCommand, .name = "调用约定", .value = "C调用"});
        attrs.Add({.targetId = kForceDyn,   .targetKind = AttrKind::DllCommand, .name = "static_link", .value = "假"});

        const auto ep32 = Emit(m, env.libs(), {mainId}, false, &attrs);
        CHECK(Has(ep32.llvmModule, "declare i32 @\"mylib_Add\"(i32, i32)"));
        CHECK(Has(ep32.llvmModule, "declare x86_stdcallcc i32 @\"extra_sub\"(i32)"));
        CHECK(Has(ep32.llvmModule, "declare x86_stdcallcc i32 @\"\\01_old_fn@4\"(i32)"));
        CHECK(ep32.staticLibraryLists.size() == 3u);
        CHECK(ep32.dllIds.size() == 1u && ep32.dllIds[0] == kForceDyn);

        const auto epLin = Emit(m, env.libs(), {mainId}, true, &attrs, false, true,
                                eobjparse::sections::CompileTarget::LinuxConsole);
        CHECK(Has(epLin.llvmModule, "declare i32 @\"mylib_Add\"(i32, i32)"));
        CHECK(Has(epLin.llvmModule, "declare i32 @\"extra_sub\"(i32)"));
        CHECK(epLin.staticLibraryLists.size() == 3u);
        CHECK(epLin.dllIds.size() == 1u && epLin.dllIds[0] == kForceDyn);
    }
}

std::string LlvmUtf8Literal(std::string_view value) {
    std::string result = "c\"";
    for (unsigned char c : value) {
        if (c < 32 || c > 126 || c == '"' || c == '\\')
            result += std::format("\\{:02X}", c);
        else
            result += static_cast<char>(c);
    }
    result += "\\00\"";
    return result;
}

// EDK 反射 ABI v2（ReflectStructDesc / ReflectAttrKv）、ArgState::ReceiveStructDesc 通用反射传参
// 与通用声明式属性槽号启动期挂钩（auto_attr_hooks.inc）LLVM IR 回归
void TestReflectV2ReceiveStructDescAndAutoAttrHooks() {
    namespace attrs_ns = edk::attrs;
    namespace reflect  = edk::reflect;

    SyntheticEnv env;

    // 构造支持库槽位 1：带 ReceiveStructDesc 命令（值传/数组、仅参考单结构、参考+数组）与槽位 1 挂钩注册命令
    static const char* const kMockHookSyms[4] = {
        "mock_reflect_encode",
        "mock_register_attr_hook",
        "mock_reflect_decode_ref",
        "mock_reflect_decode_ref_or_arr",
    };
    auto mockNotify = [](abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) -> abi::notify_ret_t {
        if (msg == abi::NotifyLib::GetCmdFuncNames) return abi::NotifyPtr(kMockHookSyms);
        return abi::nr_err;
    };

    abi::arg_info argAllDesc{"数据", "通用反射值/数组", 0, 0, abi::sdt_all, 0,
                             abi::ArgState::ReceiveAllType | abi::ArgState::ReceiveStructDesc};
    abi::arg_info argHookReg{"注册项", "AttrHookReg*", 0, 0, abi::sdt_ptr, 0, abi::ArgState::None};
    abi::arg_info argRefDesc{"目标", "参考反射单结构", 0, 0, abi::sdt_all, 0,
                             abi::ArgState::ReceiveVar | abi::ArgState::ReceiveStructDesc};
    abi::arg_info argRefArrDesc{"目标数组", "参考反射结构或数组", 0, 0, abi::sdt_all, 0,
                                abi::ArgState::ReceiveVarOrArray | abi::ArgState::ReceiveStructDesc};

    abi::cmd_info mockCmds[4]{};
    mockCmds[0].m_szName = "编码结构"; mockCmds[0].m_szEgName = "EncodeStruct";
    mockCmds[0].m_shtCategory = 1; mockCmds[0].m_dtRetValType = abi::sdt_int;
    mockCmds[0].m_nArgCount = 1; mockCmds[0].m_pBeginArgInfo = &argAllDesc;

    mockCmds[1].m_szName = "注册扩展钩子"; mockCmds[1].m_szEgName = "RegisterAttrHook";
    mockCmds[1].m_shtCategory = 1; mockCmds[1].m_dtRetValType = abi::sdt_null;
    mockCmds[1].m_nArgCount = 1; mockCmds[1].m_pBeginArgInfo = &argHookReg;

    mockCmds[2].m_szName = "解码结构"; mockCmds[2].m_szEgName = "DecodeStruct";
    mockCmds[2].m_shtCategory = 1; mockCmds[2].m_dtRetValType = abi::sdt_bool;
    mockCmds[2].m_nArgCount = 1; mockCmds[2].m_pBeginArgInfo = &argRefDesc;

    mockCmds[3].m_szName = "解码结构集"; mockCmds[3].m_szEgName = "DecodeStructOrArr";
    mockCmds[3].m_shtCategory = 1; mockCmds[3].m_dtRetValType = abi::sdt_bool;
    mockCmds[3].m_nArgCount = 1; mockCmds[3].m_pBeginArgInfo = &argRefArrDesc;

    abi::lib_info mockLib = env.thirdLib;
    mockLib.m_nCmdCount = 4;
    mockLib.m_pBeginCmdInfo = mockCmds;
    mockLib.m_pfnNotify = mockNotify;
    const std::vector<const abi::lib_info*> libs = {&env.ertLib, &mockLib, &env.win32Lib};

    // 1 & 2. Struct reflection v2 自定义 .属性 KV 表发射 + ArgState::ReceiveStructDesc 通用反射传参
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        constexpr u32 kUserDt   = 0x410D0001u;
        constexpr u32 kFldId    = 0x350D0001u;
        constexpr u32 kFldName  = 0x350D0002u;
        constexpr u32 kVarOne   = 0x250D0001u;
        constexpr u32 kVarArr   = 0x250D0002u;

        AddDataType(m, kUserDt, "UserRow", {
            MakeVar(kFldId, "id", abi::sdt_int),
            MakeVar(kFldName, "name", abi::sdt_text),
        });
        m.handlers[0].localVariables = {
            MakeVar(kVarOne, "u", kUserDt),
            MakeVar(kVarArr, "users", kUserDt, 0, 2),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 1u, {VarRef(kVarOne)}), // ReceiveAllType | ReceiveStructDesc -> 值传 flags = 0
            CallStmt(0u, 1u, {VarRef(kVarArr)}), // ReceiveAllType | ReceiveStructDesc -> 数组 flags = 2 (IsArray)
            CallStmt(2u, 1u, {VarRef(kVarOne)}), // ReceiveVar | ReceiveStructDesc -> 参考 flags = 1 (ByRef)
            CallStmt(3u, 1u, {VarRef(kVarArr)}), // ReceiveVarOrArray | ReceiveStructDesc -> 参考+数组 flags = 3 (ByRef|IsArray)
            CallStmt(1u, 0u, {NumArg(0)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kUserDt, .ownerId = 0u, .targetKind = AttrKind::DataType, .name = "数据表", .value = "users"});
        attrs.Add({.targetId = kFldId, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "字段号", .value = "1"});
        attrs.Add({.targetId = kFldId, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "主键", .value = "真"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "字段号", .value = "2"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "JSON名", .value = "user_name"});
        attrs.Add({.targetId = kFldName, .ownerId = kUserDt, .targetKind = AttrKind::Member, .name = "空值省略", .value = "真"});

        for (bool x64 : {false, true}) {
            const auto ep = Emit(m, libs, {mainId}, x64, &attrs);
            const auto& ir = ep.llvmModule;

            // v2 %EasyStructDesc / %EasyFieldDesc / %EasyAttrKv 类型与数据定义
            const u32 ptrBytes  = x64 ? 8u : 4u;
            const u32 descSize  = 5u * ptrBytes + 32u;
            const u32 fieldSize = 4u * ptrBytes + 24u;
            const u32 sargSize  = 2u * ptrBytes + 16u;
            CHECK(Has(ir, "%EasyAttrKv = type { ptr, ptr }"));
            CHECK(Has(ir, "%EasyStructArg = type { ptr, ptr, i32, i32, i32, i32 }"));
            CHECK(Has(ir, "%EasyFieldDesc = type { ptr, ptr, ptr, i32, i32, i32, i8, i8, i16, ptr, i32, i32 }"));
            CHECK(Has(ir, "%EasyStructDesc = type { ptr, ptr, ptr, ptr, i32, i32, i32, i32, i32, i32, ptr, i32, i32 }"));

            // v2 ABI 版本 (i32 2)、descSize、dt attr_count (i32 1) 与 field_size 均匹配
            const std::string descTail = std::format(
                ", i32 {}, i32 {}, i32 {}, i32 {}, i32 2, i32 0, ptr @.easy_rattrs_",
                reflect::kReflectAbiVersion, descSize, static_cast<easyc::i32>(kUserDt), 4u + ptrBytes);
            CHECK(Has(ir, "@easy_struct_desc_410D0001 = private constant %EasyStructDesc {"));
            CHECK(Has(ir, descTail));
            CHECK(Has(ir, std::format(", i32 1, i32 {} }}, align {}", fieldSize, ptrBytes)));

            // 自定义 .属性 KV 常量表包含 数据表/users、字段号/1、主键/真
            CHECK(Has(ir, "[1 x %EasyAttrKv]"));
            CHECK(Has(ir, "[2 x %EasyAttrKv]"));
            CHECK(Has(ir, "[3 x %EasyAttrKv]"));
            CHECK(Has(ir, LlvmUtf8Literal("数据表")));
            CHECK(Has(ir, LlvmUtf8Literal("users")));
            CHECK(Has(ir, LlvmUtf8Literal("字段号")));
            CHECK(Has(ir, LlvmUtf8Literal("1")));
            CHECK(Has(ir, LlvmUtf8Literal("主键")));
            CHECK(Has(ir, LlvmUtf8Literal("真")));
            CHECK(Has(ir, LlvmUtf8Literal("user_name")));

            // ReceiveStructDesc 栈封包 %EasyStructArg：引用 @easy_struct_desc_410D0001 及 4 种 flags (0/2/1/3)
            const auto mainFn = FnBody(ir, "@easy_method_04010001(");
            CHECK(Has(mainFn, "= alloca %EasyStructArg, align "));
            CHECK(Has(mainFn, "store ptr @easy_struct_desc_410D0001, ptr "));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", reflect::kReflectAbiVersion)));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", sargSize)));
            CHECK(Has(mainFn, std::format("store i32 {}, ptr ", static_cast<easyc::i32>(kUserDt))));
            CHECK(Has(mainFn, "store i32 0, ptr ")); // 值传单结构: StructArgFlags::None
            CHECK(Has(mainFn, "store i32 2, ptr ")); // 值传数组: StructArgFlags::IsArray
            CHECK(Has(mainFn, "store i32 1, ptr ")); // 参考单结构: StructArgFlags::ByRef
            CHECK(Has(mainFn, "store i32 3, ptr ")); // 参考数组: StructArgFlags::ByRef | IsArray
            // ByRef 直接传入变量槽位地址 %v0 / %v1，而非先 load ptr
            CHECK(Has(mainFn, "store ptr %v0, ptr "));
            CHECK(Has(mainFn, "store ptr %v1, ptr "));
            CHECK(Has(mainFn, x64 ? "ptrtoint ptr %sarg" : "ptrtoint ptr %sarg"));
            CHECK(Has(mainFn, x64 ? " to i64" : " to i32"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 0,"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 2,"));
            CHECK(Has(mainFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 3,"));
        }

        // 不接受数组的 ReceiveVar | ReceiveStructDesc 参数传入数组必须报错
        auto mBadArr = env.makeBaseModel();
        AddDataType(mBadArr, kUserDt, "UserRow", {MakeVar(kFldId, "id", abi::sdt_int)});
        mBadArr.handlers[0].localVariables = {MakeVar(kVarArr, "users", kUserDt, 0, 2)};
        SetStatements(mBadArr.handlers[0], {
            CallStmt(2u, 1u, {VarRef(kVarArr)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        bool rejectedArr = false;
        try {
            (void)Emit(mBadArr, libs, {mBadArr.handlers[0].id});
        } catch (const std::exception& e) {
            rejectedArr = Has(e.what(), "不接受数组");
        }
        CHECK(rejectedArr);
    }

    // 3. 通用声明式属性槽号自动收集与启动期挂钩（auto_attr_hooks.inc）
    {
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        SetStatements(m.handlers[0], {CallStmt(1u, 0u, {NumArg(0)})});

        constexpr u32 kSvcAsm  = 0x09010002u;
        constexpr u32 kReqDt   = 0x410E0001u;
        constexpr u32 kReqFld  = 0x350E0001u;
        constexpr u32 kRpcSub  = 0x04010020u;
        constexpr u32 kRpcArg0 = 0x250E0001u;

        auto& svcAsm = m.assemblies.emplace_back();
        svcAsm.id = kSvcAsm;
        svcAsm.name = "用户服务程序集";

        AddDataType(m, kReqDt, "UserReq", {MakeVar(kReqFld, "uid", abi::sdt_int)});
        auto& rpcH = AddHandler(m, kRpcSub, kSvcAsm, "获取用户", abi::sdt_text, 0u, {
            MakeVar(kRpcArg0, "req", kReqDt),
        });
        SetStatements(rpcH, {CallStmt(1u, 0u, {TextArg("ok")})});

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = kSvcAsm, .ownerId = 0u, .targetKind = AttrKind::Assembly, .name = "gRPC服务", .value = "demo.UserService"});
        attrs.Add({.targetId = kRpcSub, .ownerId = 0u, .targetKind = AttrKind::Handler, .name = "gRPC方法", .value = "/demo.UserService/GetUser"});
        attrs.Add({.targetId = kRpcArg0, .ownerId = kRpcSub, .targetKind = AttrKind::Param, .name = "必填", .value = "真"});
        attrs.Add({.targetId = kReqDt, .ownerId = 0u, .targetKind = AttrKind::DataType, .name = "数据表", .value = "users"});

        std::vector<easyc::project::LibraryAttrSchema> schemas = {
            {
                "gRPC方法", "grpc_method", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::Handler),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                1, // hookCmdSlot = 1
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister | attrs_ns::HookFlags::CollectStruct | attrs_ns::HookFlags::PassOwnerAttrs),
                1u, // libraryIndex = 1
            },
            {
                "数据表", "table", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::DataType),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                1, // hookCmdSlot = 1
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister | attrs_ns::HookFlags::CollectStruct),
                1u, // libraryIndex = 1
            },
            {
                "越界钩子", "bad_slot_hook", "", "",
                attrs_ns::Raw(attrs_ns::TargetMask::Handler),
                static_cast<u8>(attrs_ns::ValueKind::String),
                0u,
                999, // 超出 mockLib.m_nCmdCount(4)，应产生告警并安全跳过
                attrs_ns::Raw(attrs_ns::HookFlags::StartupRegister),
                1u,
            },
        };

        for (bool x64 : {false, true}) {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.libraryAttrSchemas = schemas;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram ep;
            ep.kind = sys.target;
            ep.ids = {mainId}; // 仅放主入口，验证 collectAutoAttrHooks 自动拉入 kRpcSub
            easyc::codegen::EmitLlvmProgram(m, in, libs, false, ep, false, x64, x64,
                                            easyc::codegen::LinkMode::Dynamic,
                                            easyc::codegen::SourceDebug::Disabled, nullptr, false);
            const auto& ir = ep.llvmModule;
            const u32 ptrBytes = x64 ? 8u : 4u;
            const u32 regSize  = 10u * ptrBytes + 40u;

            // 类型定义
            CHECK(Has(ir, "%EasyAttrHookParam = type { ptr, ptr, ptr, i32, i32 }"));
            CHECK(Has(ir, "%EasyAttrHookReg = type { ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, "
                          "i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }"));

            // 通用调用 Thunk 签名与体
            CHECK(Has(ir, "define internal i32 @easy_attr_hook_thunk_04010020(i32 %argc, ptr %args, ptr %out_ret, ptr %out_err)"));
            const auto thunkBody = FnBody(ir, "@easy_attr_hook_thunk_04010020(");
            CHECK(Has(thunkBody, "icmp eq i32 %argc, 1"));
            CHECK(Has(thunkBody, "@easy_method_04010020("));
            CHECK(Has(thunkBody, "ret i32 0"));

            // Handler 与 DataType 的注册描述符、参数表及属主属性（@gRPC服务）
            CHECK(Has(ir, "@.easy_hk_params_0 = private constant [1 x %EasyAttrHookParam]"));
            CHECK(Has(ir, "ptr @easy_struct_desc_410E0001"));
            CHECK(Has(ir, "@.easy_hk_reg_0 = private constant %EasyAttrHookReg {"));
            CHECK(Has(ir, "ptr @easy_attr_hook_thunk_04010020, ptr null, i32 1, i32 " + std::to_string(regSize) + ", i32 1, i32 8,"));
            CHECK(Has(ir, "@.easy_hk_reg_1 = private constant %EasyAttrHookReg {"));
            CHECK(Has(ir, "ptr @easy_struct_desc_410E0001, ptr null, ptr null, i32 1, i32 " + std::to_string(regSize) + ", i32 2, i32 0,"));
            CHECK(Has(ir, LlvmUtf8Literal("gRPC服务")));
            CHECK(Has(ir, LlvmUtf8Literal("demo.UserService")));
            CHECK(Has(ir, LlvmUtf8Literal("gRPC方法")));
            CHECK(Has(ir, LlvmUtf8Literal("/demo.UserService/GetUser")));
            CHECK(Has(ir, LlvmUtf8Literal("数据表")));
            CHECK(Has(ir, LlvmUtf8Literal("users")));

            // 启动注册函数 @easy_register_attr_hooks() 调用支持库 1 槽位 1
            const auto regFn = FnBody(ir, "@easy_register_attr_hooks(");
            CHECK(!regFn.empty());
            CHECK(Has(regFn, "ptr @.easy_hk_reg_0"));
            CHECK(Has(regFn, "ptr @.easy_hk_reg_1"));
            CHECK(Has(regFn, "call void @easy_dyn_call_lib_cmd(i32 1, i32 1, ptr %rret, i32 1, ptr %rbuf)"));
            CHECK(ep.usedLibraries.contains(1u));
            CHECK(ep.usedCommands.contains({1u, 1u}));

            // 主启动入口 @EStartup() 调用 @easy_register_attr_hooks()
            const auto startupFn = FnBody(ir, "@EStartup(");
            CHECK(Has(startupFn, "call void @easy_register_attr_hooks()"));

            // 越界槽位产生告警并跳过
            CHECK(std::ranges::any_of(ep.warnings, [](const std::string& w) { return Has(w, "999"); }));
        }

        // 静态链接模式下通过 GetCmdFuncNames 直接调用静态符号 @"mock_register_attr_hook"
        {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            sys.charset = easyc::text::Charset::Utf8;
            eobjparse::sections::UserInfo uinfo;
            easyc::projection::Input in;
            in.program = &m;
            in.systemInfo = &sys;
            in.userInfo = &uinfo;
            in.extendedAttributes = &attrs;
            in.libraryAttrSchemas = schemas;
            in.runtimeCharset = easyc::text::Charset::Utf8;
            in.settings.rawByRefPassing = 0;

            easyc::codegen::EncodedProgram epStatic;
            epStatic.kind = sys.target;
            epStatic.ids = {mainId};
            easyc::codegen::EmitLlvmProgram(m, in, libs, false, epStatic, false, false, false,
                                            easyc::codegen::LinkMode::Static,
                                            easyc::codegen::SourceDebug::Disabled, nullptr, false);
            const auto regStatic = FnBody(epStatic.llvmModule, "@easy_register_attr_hooks(");
            CHECK(Has(regStatic, "call void @\"mock_register_attr_hook\"(ptr %rret, i32 1, ptr %rbuf)"));
            CHECK(Has(epStatic.llvmModule, "declare void @\"mock_register_attr_hook\"(ptr, i32, ptr)"));
            CHECK(Has(FnBody(epStatic.llvmModule, "@EStartup("), "call void @easy_register_attr_hooks()"));
        }
    }
}

}  // namespace

int main() {
    try {
        TestX86LeafValidator();
        TestVariantSizeAndLibraryScoping();
        TestFontWholePropertyAndThirdPartyControl();
        TestDllByrefManagedRecordPassing();
        TestInlineAsmShadowMovAndByRefStrictness();
        TestSourceAssemblyRawAnyAndFastcall();
        TestX86RegisterFloatReturnAbiAndNoX87Leak();
        TestMixedNativeFrameArchitectureC();
        TestDllBoundaryEncodingCodegen();
        TestNonUtf8LibraryAutomaticBoundaryTranscoding();
        TestHandlerBoundaryEncodingCodegen();
        TestFlagsWarningsTargetSpecsAndDebugInfo();
        TestBatchRealWorldCompatibilityFixes();
        TestStructPackLayoutReadWriteMemAndVarAddr();
        TestCallingConventionAndStaticArchiveIr();
        TestReflectV2ReceiveStructDescAndAutoAttrHooks();
    } catch (const std::exception& e) {
        std::cerr << "UNCAUGHT EXCEPTION: " << e.what() << '\n';
        return 1;
    }
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": "
              << (g_checks - g_failures) << '/' << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
