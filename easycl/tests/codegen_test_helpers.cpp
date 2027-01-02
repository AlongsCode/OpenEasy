#include "codegen_test_helpers.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::tests::codegen {

int g_failures = 0;
int g_checks = 0;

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

edk::bytes VarRef(u32 id, const std::vector<std::pair<u32, u32>>& members) {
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
                u16 flags, u32 receiver) {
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

edk::bytes CallStmt(u32 cmd, u16 lib, const std::vector<edk::bytes>& args,
                    u16 flags, u32 receiver) {
    return Call(Tb(Tok::CallStatement), cmd, lib, args, flags, receiver);
}

edk::bytes CallExpr(u32 cmd, u16 lib, const std::vector<edk::bytes>& args, u32 receiver) {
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

easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags, u32 arrLen) {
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
                                    const char* name, u32 retType, u32 flags,
                                    std::vector<easyc::program::Variable> args,
                                    std::vector<easyc::program::Variable> locals) {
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
            std::vector<std::tuple<u32, u32, u16>> params, const char* lib) {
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

SyntheticEnv::SyntheticEnv() {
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

std::vector<const abi::lib_info*> SyntheticEnv::libs() const { return {&ertLib, &thirdLib, &win32Lib}; }

eobjparse::sections::LibraryDescriptor SyntheticEnv::mkLib(const char* file, const char* guid, u32 maj, u32 min) {
    eobjparse::sections::LibraryDescriptor d;
    d.file = file; d.guid = guid; d.major = maj; d.minor = min; d.wellFormed = true;
    return d;
}

easyc::program::ProgramModel SyntheticEnv::makeBaseModel() const {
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

easyc::codegen::EncodedProgram Emit(const easyc::program::ProgramModel& model,
                                    const std::vector<const abi::lib_info*>& libs,
                                    std::vector<u32> ids,
                                    bool x64,
                                    const eobjparse::sections::ExtendedAttributes* attrs,
                                    bool checkBounds,
                                    bool targetLinux,
                                    eobjparse::sections::CompileTarget target,
                                    int llvmMajorVersion) {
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
    in.llvmMajorVersion = llvmMajorVersion;
    in.settings.rawByRefPassing = 0;

    easyc::codegen::EncodedProgram out;
    out.kind = target;
    out.ids = std::move(ids);
    easyc::codegen::EmitLlvmProgram(model, in, libs, checkBounds, out, false, x64, x64,
                                    easyc::codegen::LinkMode::Dynamic,
                                    easyc::codegen::SourceDebug::Disabled, nullptr, targetLinux);
    return out;
}

int DetectClangMajorVersion() {
#if !defined(EASYCL_CLANG_PATH) || !defined(_WIN32)
    return 0;
#else
    static const int cached = []() -> int {
        namespace fs = std::filesystem;
        const fs::path clangExe(easyc::text::Utf8ToWide(EASYCL_CLANG_PATH));
        std::error_code ec;
        if (clangExe.empty() || !fs::is_regular_file(clangExe, ec))
            return 0;
        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE rd = nullptr, wr = nullptr;
        if (!::CreatePipe(&rd, &wr, &sa, 0))
            return 0;
        ::SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        std::wstring cmd = L"\"" + clangExe.wstring() + L"\" --version";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = wr;
        si.hStdError = wr;
        PROCESS_INFORMATION pi{};
        const BOOL launched = ::CreateProcessW(
            clangExe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        ::CloseHandle(wr);
        if (!launched) {
            ::CloseHandle(rd);
            return 0;
        }
        std::string output;
        char buf[1024];
        DWORD n = 0;
        while (::ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0)
            output.append(buf, n);
        ::CloseHandle(rd);
        ::WaitForSingleObject(pi.hProcess, 15000);
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);

        const auto pos = output.find("version ");
        if (pos == std::string::npos)
            return 0;
        std::size_t i = pos + 8;
        int major = 0;
        while (i < output.size() && output[i] >= '0' && output[i] <= '9') {
            major = major * 10 + (output[i] - '0');
            ++i;
        }
        return major;
    }();
    return cached;
#endif
}

bool VerifyLlvmIrWithClang(std::string_view llvmIr,
                           std::string_view targetTriple,
                           std::string* stderrOut) {
    if (stderrOut) stderrOut->clear();
#if !defined(EASYCL_CLANG_PATH)
    if (stderrOut) *stderrOut = "EASYCL_CLANG_PATH 未定义";
    return false;
#elif !defined(_WIN32)
    (void)llvmIr;
    (void)targetTriple;
    if (stderrOut) *stderrOut = "当前测试辅助函数仅在 Windows 环境运行";
    return false;
#else
    namespace fs = std::filesystem;
    const fs::path clangExe(easyc::text::Utf8ToWide(EASYCL_CLANG_PATH));
    std::error_code ec;
    if (clangExe.empty() || !fs::is_regular_file(clangExe, ec)) {
        if (stderrOut) *stderrOut = std::string("找不到 clang 可执行文件: ") + EASYCL_CLANG_PATH;
        return false;
    }

    static std::atomic<u32> counter{0};
    const fs::path tmpPath = fs::temp_directory_path(ec) /
        (L"easycl-ir-verify-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
         std::to_wstring(counter.fetch_add(1u)) + L".ll");
    struct TempCleanup {
        fs::path p;
        ~TempCleanup() { std::error_code ignored; fs::remove(p, ignored); }
    } cleanup{tmpPath};

    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        out.write(llvmIr.data(), static_cast<std::streamsize>(llvmIr.size()));
        if (!out) {
            if (stderrOut) *stderrOut = "写入临时 .ll 文件失败";
            return false;
        }
    }

    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!::CreatePipe(&rd, &wr, &sa, 0)) {
        if (stderrOut) *stderrOut = "创建 clang 输出管道失败";
        return false;
    }
    ::SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    const std::wstring triple = easyc::text::Utf8ToWide(
        targetTriple.empty() ? std::string_view("i686-pc-windows-msvc") : targetTriple);
    std::wstring cmd = L"\"" + clangExe.wstring() + L"\" --target=" + triple +
                       L" -Wno-override-module -x ir -S -emit-llvm -o nul \"" +
                       tmpPath.wstring() + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    const BOOL launched = ::CreateProcessW(
        clangExe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(wr);
    if (!launched) {
        ::CloseHandle(rd);
        if (stderrOut) *stderrOut = "启动 clang 进程失败";
        return false;
    }

    std::string output;
    char buf[4096];
    DWORD n = 0;
    while (::ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0)
        output.append(buf, n);
    ::CloseHandle(rd);

    ::WaitForSingleObject(pi.hProcess, 30000);
    DWORD exitCode = 1;
    ::GetExitCodeProcess(pi.hProcess, &exitCode);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    if (stderrOut) *stderrOut = std::move(output);
    return exitCode == 0;
#endif
}

} // namespace easyc::tests::codegen
