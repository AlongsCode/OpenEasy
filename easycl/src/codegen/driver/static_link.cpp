#include "driver/static_link.hpp"
#include "../../../../tools/toolchain/android_paths.hpp"
#include "driver/android_aar.hpp"
#include "driver/llvm_debug_map.hpp"
#include "driver/pe_link_utils.hpp"
#include "dynamic_bootstrap_objs.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/text.hpp"
#include <edk/attributes.hpp>
#include <edk/lib_package.hpp>
#include <objbase.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>

namespace easyc::codegen {
namespace {
namespace fs = std::filesystem;
using text::Utf8ToWide;

bool readablePtr(const void *p) {
    if (reinterpret_cast<uintptr_t>(p) < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    return mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

edk::bytes readFile(const fs::path &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f.tellg();
    if (!f || size < 0)
        throw std::runtime_error("cannot read " + text::WideToUtf8(path.wstring()));
    edk::bytes out(static_cast<size_t>(size), 0);
    f.seekg(0);
    if (size && !f.read(reinterpret_cast<char *>(out.mutable_data()), size))
        throw std::runtime_error("cannot read " + text::WideToUtf8(path.wstring()));
    return out;
}

void saveBytes(const fs::path &file, std::span<const unsigned char> bytes) {
    std::ofstream out(file, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    if (!bytes.empty())
        out.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    out.close();
}

std::wstring decodeNarrowToWide(const std::string &raw) {
    if (raw.empty()) return {};
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                                    static_cast<int>(raw.size()), nullptr, 0);
    UINT cp = CP_UTF8;
    if (count <= 0) {
        cp = CP_ACP;
        count = MultiByteToWideChar(CP_ACP, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    }
    if (count <= 0) return {};
    std::wstring wide(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(cp, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), count);
    return wide;
}

std::string normalizeToolLineToUtf8(const std::string &line) {
    if (line.empty()) return {};
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line.data(),
                            static_cast<int>(line.size()), nullptr, 0) > 0)
        return line;
    const int count = MultiByteToWideChar(CP_ACP, 0, line.data(), static_cast<int>(line.size()), nullptr, 0);
    if (count <= 0) return line;
    std::wstring wide(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(CP_ACP, 0, line.data(), static_cast<int>(line.size()), wide.data(), count);
    return text::WideToUtf8(wide);
}

// 每次编译独享的临时工作目录，作用域结束自动清理。
struct LinkStageDirectory {
    fs::path path;

    LinkStageDirectory() {
        GUID guid{};
        wchar_t name[40]{};
        if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 40))
            throw std::runtime_error("cannot allocate linker staging directory");
        path = fs::temp_directory_path() / (std::wstring(L"easycl-") + name);
        if (!fs::create_directory(path))
            throw std::runtime_error("cannot create linker staging directory");
    }
    ~LinkStageDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

std::wstring quoteArg(const std::wstring &arg) {
    if (arg.find(L'"') != std::wstring::npos)
        throw std::runtime_error("invalid quote in linker input argument");
    std::wstring out = L"\"" + arg;
    const auto last = arg.find_last_not_of(L'\\');
    out.append(last == std::wstring::npos ? arg.size() : arg.size() - last - 1, L'\\');
    out += L'"';
    return out;
}

std::wstring getEnvWide(const wchar_t *name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (!needed) return {};
    std::wstring value(needed, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, value.data(), needed);
    value.resize(got);
    return value;
}

struct WideCaseInsensitiveLess {
    bool operator()(const std::wstring &a, const std::wstring &b) const {
        const size_t n = std::min(a.size(), b.size());
        for (size_t i = 0; i < n; ++i) {
            const wint_t ca = std::towlower(a[i]);
            const wint_t cb = std::towlower(b[i]);
            if (ca != cb) return ca < cb;
        }
        return a.size() < b.size();
    }
};

// 构造独立子进程 Unicode 环境变量块，避免污染 easycl 自身进程环境。
std::vector<wchar_t> buildChildEnvironment(const std::map<std::wstring, std::wstring> &overrides) {
    std::map<std::wstring, std::wstring, WideCaseInsensitiveLess> env;
    struct EnvStringsGuard {
        LPWCH ptr = GetEnvironmentStringsW();
        ~EnvStringsGuard() { if (ptr) FreeEnvironmentStringsW(ptr); }
    } raw;
    if (raw.ptr) {
        const wchar_t *p = raw.ptr;
        while (*p) {
            const std::wstring entry(p);
            p += entry.size() + 1;
            const size_t eq = entry.find(L'=', 1); // 跳过盘符伪变量（如 =C:=...）的首字符
            if (eq != std::wstring::npos)
                env[entry.substr(0, eq)] = entry.substr(eq + 1);
        }
    }
    for (const auto &[k, v] : overrides)
        env[k] = v;

    std::vector<wchar_t> block;
    for (const auto &[k, v] : env) {
        block.insert(block.end(), k.begin(), k.end());
        block.push_back(L'=');
        block.insert(block.end(), v.begin(), v.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

void runProcess(const fs::path &executable,
                const std::wstring &commandLine,
                const fs::path &cwd,
                const std::vector<wchar_t> *envBlock,
                const fs::path &logPath,
                bool showCommandLine,
                bool printLogOnSuccess) {
    if (showCommandLine)
        std::cout << text::WideToUtf8(commandLine) << std::endl;

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE logHandle = CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (logHandle == INVALID_HANDLE_VALUE)
        throw std::runtime_error("cannot create tool diagnostic log: " + text::WideToUtf8(logPath.wstring()));

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = startup.hStdError = logHandle;

    std::wstring mutableCmd = commandLine;
    PROCESS_INFORMATION process{};
    const DWORD flags = envBlock ? CREATE_UNICODE_ENVIRONMENT : 0;
    void *envPtr = envBlock ? const_cast<wchar_t *>(envBlock->data()) : nullptr;
    const BOOL started = CreateProcessW(executable.c_str(), mutableCmd.data(), nullptr, nullptr, TRUE,
                                        flags, envPtr, cwd.c_str(), &startup, &process);
    const DWORD startError = started ? ERROR_SUCCESS : GetLastError();
    CloseHandle(logHandle);
    if (!started)
        throw std::runtime_error(text::WideToUtf8(executable.wstring()) +
                                 ": cannot start: " + std::to_string(startError));

    CloseHandle(process.hThread);
    DWORD code = 1;
    const bool finished = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                          GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);

    const bool failed = !finished || code != 0;
    if (failed || printLogOnSuccess) {
        std::ifstream log(logPath);
        auto &stream = failed ? std::cerr : std::cout;
        for (std::string line; std::getline(log, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty())
                stream << normalizeToolLineToUtf8(line) << '\n';
        }
        stream.flush();
    }
    if (failed)
        throw std::runtime_error(text::WideToUtf8(executable.wstring()) + ": exit " + std::to_string(code));
}

fs::path resolveClangExecutable(const fs::path &installRoot) {
    const std::wstring exeName = L"clang.exe";
    auto tryCandidate = [&](const fs::path &candidate) -> fs::path {
        if (candidate.empty()) return {};
        if (fs::is_regular_file(candidate)) return candidate;
        if (fs::is_directory(candidate) && fs::is_regular_file(candidate / exeName))
            return candidate / exeName;
        return {};
    };

    if (!installRoot.empty() && fs::is_regular_file(installRoot / L"portable")) {
        if (const auto bundled = tryCandidate(installRoot / L"tools/llvm/bin" / exeName); !bundled.empty())
            return bundled;
    }

    // 1. 环境变量显式覆盖（EASYCORE_CLANG）
    if (const std::wstring envClang = getEnvWide(L"EASYCORE_CLANG"); !envClang.empty()) {
        if (auto found = tryCandidate(fs::path(envClang)); !found.empty()) return found;
    }

    // 2. 工具链安装根目录下的 llvm/bin（支持 --toolchain 指向自定义精简目录）
    if (!installRoot.empty()) {
        for (const fs::path &dir : {installRoot / L"tools\\llvm\\bin", installRoot / L"llvm\\bin"}) {
            if (auto found = tryCandidate(dir / exeName); !found.empty()) return found;
        }
    }

    // 3. 随附目录（easycl.exe 同目录及邻近 llvm/bin）
    wchar_t selfPath[32768] = {};
    const DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, static_cast<DWORD>(std::size(selfPath)));
    if (selfLen > 0 && selfLen < std::size(selfPath)) {
        const fs::path selfDir = fs::path(selfPath).parent_path();
        for (const fs::path &dir : {selfDir, selfDir / L"llvm\\bin", selfDir.parent_path() / L"llvm\\bin",
                                    selfDir.parent_path() / L"tools\\llvm\\bin"}) {
            if (auto found = tryCandidate(dir / exeName); !found.empty()) return found;
        }
    }

    // 4. 系统 PATH
    wchar_t foundPath[32768] = {};
    if (SearchPathW(nullptr, exeName.c_str(), nullptr, static_cast<DWORD>(std::size(foundPath)), foundPath, nullptr) > 0) {
        if (auto found = tryCandidate(foundPath); !found.empty()) return found;
    }

    // 5. 常见系统安装目录动态探测（不硬编码本机路径；x86 进程需同时查 ProgramW6432 与 ProgramFiles）
    for (const wchar_t *envName : {L"ProgramW6432", L"ProgramFiles"}) {
        const std::wstring pf = getEnvWide(envName);
        if (pf.empty()) continue;
        if (auto found = tryCandidate(fs::path(pf) / L"LLVM\\bin" / exeName); !found.empty()) return found;
        const fs::path vsRoot = fs::path(pf) / L"Microsoft Visual Studio";
        std::error_code ec;
        if (fs::is_directory(vsRoot, ec) && !ec) {
            for (const auto &year : fs::directory_iterator(vsRoot, ec)) {
                if (!year.is_directory(ec)) continue;
                for (const auto &ed : fs::directory_iterator(year.path(), ec)) {
                    if (!ed.is_directory(ec)) continue;
                    for (const wchar_t *sub : {L"VC\\Tools\\Llvm\\x64\\bin", L"VC\\Tools\\Llvm\\bin"}) {
                        if (auto found = tryCandidate(ed.path() / sub / exeName); !found.empty())
                            return found;
                    }
                }
            }
        }
    }

    throw std::runtime_error("找不到 " + text::WideToUtf8(exeName) +
                             "：请随附到 tools/llvm/bin、加入 PATH，或设置环境变量 EASYCORE_CLANG。");
}

void compileProgramIr(const fs::path &stagePath, const std::string &llvmModule,
                      const fs::path &installRoot, const config::TargetSpec &spec, bool debug, bool verbose) {
    {
        std::ofstream ir(stagePath / L"program.ll", std::ios::binary);
        ir.exceptions(std::ios::badbit | std::ios::failbit);
        ir << llvmModule;
        ir.close();
    }
    const fs::path clangExe = resolveClangExecutable(installRoot);
    std::vector<std::wstring> args{
        clangExe.wstring(),
        L"--target=" + Utf8ToWide(spec.clangTriple()),
        debug ? L"-O0" : L"-O2",
        L"-Wno-override-module",
    };
    if (spec.isX86() && llvmModule.find("x86_vectorcallcc") == std::string::npos)
        args.insert(args.end(), {L"-mno-sse", L"-mno-sse2"});
    args.insert(args.end(), {L"-fno-addrsig", L"-c", L"program.ll", L"-o", L"program.obj"});

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    runProcess(clangExe, cmd, stagePath, nullptr,
               stagePath / L"clang-output.log", verbose, verbose);
    if (!fs::is_regular_file(stagePath / L"program.obj")) {
        throw std::runtime_error("Clang 编译结束但未生成目标文件 program.obj（所用编译器：" +
                                 text::WideToUtf8(clangExe.wstring()) + "）");
    }
}

fs::path resolveInstallRoot(const config::CommandLine &line) {
    auto root = line.toolchain.empty()
        ? rt::InstallRootForLibraries(fs::path(Utf8ToWide(rt::FindSupportLibraryDirectory())))
        : fs::path(Utf8ToWide(line.toolchain));
    if (root.empty())
        throw std::runtime_error("Easy Language install directory is unavailable");
    root = fs::absolute(root);
    if (!root.has_filename() && root != root.root_path())
        root = root.parent_path();
    return root;
}

fs::path stageOutputFile(const fs::path &stagePath, const config::TargetSpec &spec, const config::CommandLine &line) {
    if (!spec.isDllLike())
        return L"linked.exe";
    fs::create_directory(stagePath / L"image");
    const auto filename = fs::path(Utf8ToWide(line.output)).filename();
    const bool asciiName = std::ranges::all_of(filename.wstring(), [](wchar_t ch) {
        return ch >= 0x20 && ch <= 0x7E;
    });
    return fs::path(L"image") / (asciiName && !filename.empty() ? filename : fs::path(L"linked.dll"));
}

std::vector<fs::path> collectProjectInputs(const EncodedProgram &g,
                                           const config::CommandLine &line,
                                           const config::TargetSpec &spec) {
    const fs::path srcOrigin = fs::absolute(Utf8ToWide(line.SourceOrigin()));
    const fs::path projectDirectory = fs::is_directory(srcOrigin) ? srcOrigin : srcOrigin.parent_path();
    std::set<fs::path> seen;
    std::vector<fs::path> inputs;
    for (const auto &list : g.staticLibraryLists) {
        std::wistringstream stream(Utf8ToWide(list));
        std::wstring item;
        while (std::getline(stream, item, L',')) {
            const auto first = item.find_first_not_of(L" \t");
            if (first == std::wstring::npos) continue;
            fs::path path = item.substr(first, item.find_last_not_of(L" \t") - first + 1);
            if (!path.has_extension()) {
                if (spec.isWindows()) {
                    fs::path withExt = path;
                    withExt += L".lib";
                    if (withExt.has_parent_path() || fs::is_regular_file(projectDirectory / withExt))
                        path = (projectDirectory / withExt).lexically_normal();
                    else
                        path = std::move(withExt);
                } else if (spec.isElf()) {
                    const fs::path dir = path.parent_path();
                    const std::wstring stem = path.filename().wstring();
                    const fs::path libPrefixed = dir / (L"lib" + stem + L".a");
                    const fs::path plainA = dir / (stem + L".a");
                    if (fs::is_regular_file(projectDirectory / libPrefixed))
                        path = (projectDirectory / libPrefixed).lexically_normal();
                    else if (fs::is_regular_file(projectDirectory / plainA))
                        path = (projectDirectory / plainA).lexically_normal();
                    else if (!dir.empty())
                        path = (projectDirectory / libPrefixed).lexically_normal();
                    else
                        path = fs::path(L"-l" + stem);
                }
            } else if (path.has_parent_path() || fs::is_regular_file(projectDirectory / path)) {
                path = (projectDirectory / path).lexically_normal();
            }
            if (seen.insert(path).second)
                inputs.push_back(std::move(path));
        }
    }
    return inputs;
}

std::map<std::string, std::string> writeDllExportsDef(const fs::path &defPath,
                                                      const EncodedProgram &g,
                                                      const config::TargetSpec &spec) {
    std::map<std::string, std::string> publicExports;
    std::ofstream def(defPath, std::ios::binary);
    def.exceptions(std::ios::badbit | std::ios::failbit);
    def << "EXPORTS\r\n";
    auto formatDefRhs = [&](const char *prefix, size_t i) -> std::string {
        const auto cc = i < g.exportCallingConventions.size()
            ? static_cast<edk::attrs::CallingConvention>(g.exportCallingConventions[i])
            : ((i < g.exportCdecl.size() && g.exportCdecl[i])
                   ? edk::attrs::CallingConvention::Cdecl
                   : edk::attrs::CallingConvention::Default);
        const std::string sym = std::string(prefix) + std::to_string(i);
        if (spec.isWindows() && cc == edk::attrs::CallingConvention::Vectorcall)
            return sym + "@@" + std::to_string(g.exportBytes.at(i));
        if (!spec.usesX86Stdcall())
            return sym;
        switch (cc) {
        case edk::attrs::CallingConvention::Cdecl:
        case edk::attrs::CallingConvention::Thiscall:
            return sym;
        case edk::attrs::CallingConvention::Fastcall:
            return "@" + sym + "@" + std::to_string(g.exportBytes.at(i));
        case edk::attrs::CallingConvention::Default:
        case edk::attrs::CallingConvention::Stdcall:
        default:
            return "_" + sym + "@" + std::to_string(g.exportBytes.at(i));
        }
    };
    if (spec.isEpk()) {
        // 易包 (.epk) 导出均为纯 ASCII 符号（__easy_epk_<hex> 与生命周期钩子），无需回写 PE 导出名。
        def << "\tEasyEpkEnsureStarted\r\n";
        def << "\tEasyEpkShutdown\r\n";
        for (size_t i = 0; i < g.exportNames.size(); ++i) {
            const std::string &name = g.exportNames[i];
            if (name.empty()) continue;
            def << "\t" << name << "=" << formatDefRhs("easy_epk_export_", i) << "\r\n";
        }
        def.close();
        return publicExports;
    }
    for (size_t i = 0; i < g.exportNames.size(); ++i) {
        const std::string &name = g.exportNames[i];
        if (name.empty()) continue;
        // LINK 会对 .def 中的非 ASCII 导出名做转码，先用等长以上 ASCII 占位名，链接后再原样回写归档字节名。
        const std::string label = "easy_public_" + std::to_string(i) + std::string(name.size(), '_');
        publicExports.emplace(label, name);
        def << "\t" << label << "=" << formatDefRhs("easy_export_", i) << "\r\n";
    }
    def.close();
    return publicExports;
}

struct LldInvocation {
    fs::path exe;
    std::vector<std::wstring> prefixArgs;
};

bool isMultiCallLld(const fs::path &exe) {
    return !exe.empty() && _wcsicmp(exe.filename().c_str(), L"lld.exe") == 0;
}

LldInvocation makeLldInvocation(const fs::path &exe, const wchar_t *flavor) {
    LldInvocation inv;
    inv.exe = exe;
    if (isMultiCallLld(exe))
        inv.prefixArgs = {L"-flavor", flavor};
    return inv;
}

struct LinkerSelection {
    fs::path vc6Root;
    fs::path linkerPath;
    std::vector<std::wstring> prefixArgs;
};

std::wstring expandAndResolveExtraArgs(const std::string &rawExtraArgs, const fs::path &installRoot) {
    if (rawExtraArgs.empty()) return {};
    const std::string expandedUtf8 = ExpandLinkMacros(rawExtraArgs, {}, installRoot);
    const std::wstring expanded = decodeNarrowToWide(expandedUtf8);

    std::vector<std::wstring> tokens;
    std::wstring current;
    bool inQuote = false;
    for (size_t i = 0; i < expanded.size(); ++i) {
        const wchar_t ch = expanded[i];
        if (ch == L'"') {
            inQuote = !inQuote;
            current.push_back(ch);
        } else if (!inQuote && (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n')) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
        } else {
            current.push_back(ch);
        }
    }
    if (!current.empty()) tokens.push_back(std::move(current));

    auto startsWithLibPath = [](const std::wstring &tok, size_t &prefixLen) -> bool {
        std::wstring unquoted = tok;
        if (unquoted.size() >= 2 && unquoted.front() == L'"' && unquoted.back() == L'"')
            unquoted = unquoted.substr(1, unquoted.size() - 2);
        constexpr std::wstring_view kSlash = L"/libpath:";
        constexpr std::wstring_view kDash = L"-libpath:";
        if (unquoted.size() < kSlash.size()) return false;
        std::wstring head = unquoted.substr(0, kSlash.size());
        for (wchar_t &c : head) c = static_cast<wchar_t>(std::towlower(c));
        if (head == kSlash || head == kDash) {
            prefixLen = kSlash.size();
            return true;
        }
        return false;
    };

    std::wstring out;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i) out += L' ';
        const std::wstring &tok = tokens[i];
        size_t prefixLen = 0;
        if (startsWithLibPath(tok, prefixLen)) {
            std::wstring raw = tok;
            if (raw.size() >= 2 && raw.front() == L'"' && raw.back() == L'"')
                raw = raw.substr(1, raw.size() - 2);
            std::wstring value = raw.substr(prefixLen);
            if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
                value = value.substr(1, value.size() - 2);
            fs::path p(value);
            if (!p.empty() && !p.is_absolute())
                p = (installRoot / p).lexically_normal();
            out += L"/LIBPATH:" + quoteArg(p.wstring());
        } else {
            out += tok;
        }
    }
    return out;
}

LldInvocation resolveLldLinkInvocation(const fs::path &installRoot);

LinkerSelection resolveX86Linker(const fs::path &installRoot, const LinkIni &ini) {
    LinkerSelection sel;
    std::wstring msdev = getEnvWide(L"MSDevDir");
    if (!msdev.empty()) {
        const std::wstring suffix = L"\\Common\\MSDev98";
        if (msdev.size() >= suffix.size() &&
            _wcsicmp(msdev.c_str() + msdev.size() - suffix.size(), suffix.size() ? suffix.c_str() : L"") == 0)
            msdev.resize(msdev.size() - suffix.size());
        sel.vc6Root = msdev;
    } else {
        std::wstring pf = getEnvWide(L"ProgramFiles(x86)");
        if (pf.empty()) pf = getEnvWide(L"ProgramFiles");
        if (!pf.empty()) sel.vc6Root = fs::path(pf) / L"Microsoft Visual Studio";
    }
    sel.linkerPath = sel.vc6Root / L"VC98\\bin\\link.exe";

    auto setCandidate = [&](const fs::path &candidate) {
        sel.linkerPath = candidate;
        sel.prefixArgs.clear();
        if (isMultiCallLld(candidate))
            sel.prefixArgs = {L"-flavor", L"link"};
    };

    if (!ini.linker.empty()) {
        const std::string expanded = ExpandLinkMacros(ini.linker, {}, installRoot);
        fs::path candidate(decodeNarrowToWide(expanded));
        if (!candidate.is_absolute()) {
            const fs::path direct = (installRoot / candidate).lexically_normal();
            const fs::path inTools = (installRoot / L"tools" / candidate).lexically_normal();
            if (fs::is_regular_file(direct))
                candidate = direct;
            else if (fs::is_regular_file(inTools))
                candidate = inTools;
            else
                candidate = direct;
        }
        if (fs::is_regular_file(candidate)) {
            setCandidate(candidate);
            return sel;
        }
    }

    if (!installRoot.empty() && fs::is_regular_file(installRoot / L"portable")) {
        for (const wchar_t *rel : {L"tools\\llvm\\bin\\lld-link.exe", L"tools\\llvm\\bin\\lld.exe"}) {
            const fs::path candidate = (installRoot / rel).lexically_normal();
            if (fs::is_regular_file(candidate)) {
                setCandidate(candidate);
                return sel;
            }
        }
    }

    if (const std::wstring envLld = getEnvWide(L"EASYCORE_LLD_LINK"); !envLld.empty()) {
        std::error_code ec;
        const fs::path p(envLld);
        if (fs::is_regular_file(p, ec) && !ec) {
            setCandidate(p);
            return sel;
        }
        if (fs::is_directory(p, ec) && !ec) {
            for (const wchar_t *exeName : {L"lld-link.exe", L"lld.exe"}) {
                if (fs::is_regular_file(p / exeName, ec) && !ec) {
                    setCandidate(p / exeName);
                    return sel;
                }
            }
        }
    }

    // 未指定 EASYCORE_CLANG 时保留传统 x86 随附 tools\linker\link.exe 兼容；
    // 若已设 EASYCORE_CLANG，则直接走 resolveLldLinkInvocation 确保与指定 Clang 配对同一份 LLD。
    if (getEnvWide(L"EASYCORE_CLANG").empty()) {
        if (!installRoot.empty()) {
            const fs::path candidate = (installRoot / L"tools\\linker\\link.exe").lexically_normal();
            if (fs::is_regular_file(candidate)) {
                setCandidate(candidate);
                return sel;
            }
        }
        wchar_t selfPath[32768] = {};
        const DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, static_cast<DWORD>(std::size(selfPath)));
        if (selfLen > 0 && selfLen < std::size(selfPath)) {
            const fs::path candidate = (fs::path(selfPath).parent_path().parent_path() / L"tools\\linker\\link.exe").lexically_normal();
            if (fs::is_regular_file(candidate)) {
                setCandidate(candidate);
                return sel;
            }
        }
    }
    try {
        if (const LldInvocation lld = resolveLldLinkInvocation(installRoot); !lld.exe.empty()) {
            sel.linkerPath = lld.exe;
            sel.prefixArgs = lld.prefixArgs;
            return sel;
        }
    } catch (const std::runtime_error &) {
    }
    wchar_t selfPath[32768] = {};
    const DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, static_cast<DWORD>(std::size(selfPath)));
    if (selfLen > 0 && selfLen < std::size(selfPath)) {
        const fs::path root = fs::path(selfPath).parent_path().parent_path();
        for (const wchar_t *rel : {L"tools\\llvm\\bin\\lld-link.exe", L"tools\\llvm\\bin\\lld.exe"}) {
            const fs::path candidate = (root / rel).lexically_normal();
            if (fs::is_regular_file(candidate)) {
                setCandidate(candidate);
                return sel;
            }
        }
    }
    return sel;
}

bool isVc6LinkerPath(const fs::path &linkerPath) {
    std::wstring lower = linkerPath.wstring();
    for (wchar_t &ch : lower)
        ch = static_cast<wchar_t>(std::towlower(ch));
    return lower.find(L"\\vc98\\") != std::wstring::npos ||
           lower.find(L"/vc98/") != std::wstring::npos;
}

fs::path findMsvcToolRootFromLinker(const fs::path &linkerPath, bool x64) {
    // ...\VC\Tools\MSVC\<ver>\bin\Hostx86\x86\link.exe -> ...\VC\Tools\MSVC\<ver>
    // 必须校验目标架构的 libcmt.lib，避免标准 LLVM 安装目录（同样含 lib/ 与 include/）被误判为 MSVC。
    const wchar_t *crtRel = x64 ? L"lib/x64/libcmt.lib" : L"lib/x86/libcmt.lib";
    fs::path cur = linkerPath.parent_path();
    for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
        if (fs::is_regular_file(cur / crtRel))
            return cur;
        cur = cur.parent_path();
    }
    return {};
}

fs::path programFilesX86() {
    fs::path path(getEnvWide(L"ProgramFiles(x86)"));
    return path.empty() ? fs::path(getEnvWide(L"ProgramFiles")) : path;
}

fs::path findInstalledMsvc(const fs::path &stagePath, bool x64) {
    const wchar_t *crtRel = x64 ? L"lib/x64/libcmt.lib" : L"lib/x86/libcmt.lib";
    const fs::path envRoot(getEnvWide(L"VCToolsInstallDir"));
    if (!envRoot.empty() && fs::is_regular_file(envRoot / crtRel)) return envRoot;

    const auto programFiles = programFilesX86();
    if (programFiles.empty()) return {};
    const auto vswhere = programFiles / L"Microsoft Visual Studio/Installer/vswhere.exe";
    if (!fs::is_regular_file(vswhere)) return {};
    const auto log = stagePath / L"vswhere.log";
    try {
        runProcess(vswhere, quoteArg(vswhere.wstring()) +
            L" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
            L" -property installationPath -utf8", stagePath, nullptr, log, false, false);
    } catch (const std::runtime_error &) {
        return {};
    }
    std::ifstream installations(log);
    std::string installation, version;
    if (!std::getline(installations, installation) || installation.empty()) return {};
    const fs::path vc = fs::path(decodeNarrowToWide(installation)) / L"VC";
    std::ifstream versionFile(vc / L"Auxiliary/Build/Microsoft.VCToolsVersion.default.txt");
    if (!(versionFile >> version)) return {};
    const auto root = vc / L"Tools/MSVC" / version;
    return fs::is_regular_file(root / crtRel) ? root : fs::path{};
}

fs::path findWindowsSdkLibRoot(bool x64) {
    const wchar_t *umKernel = x64 ? L"um/x64/kernel32.lib" : L"um/x86/kernel32.lib";
    const wchar_t *ucrtLib = x64 ? L"ucrt/x64/libucrt.lib" : L"ucrt/x86/libucrt.lib";
    const auto usable = [&](const fs::path &root) {
        return fs::is_regular_file(root / umKernel) &&
               fs::is_regular_file(root / ucrtLib);
    };

    const fs::path envSdk(getEnvWide(L"WindowsSdkDir"));
    const auto envVersion = getEnvWide(L"WindowsSDKLibVersion");
    if (!envSdk.empty() && !envVersion.empty()) {
        const auto selected = envSdk / L"Lib" / envVersion;
        if (usable(selected)) return selected;
    }

    const auto findVersion = [&](const fs::path &sdkRoot) {
        fs::path best;
        std::error_code error;
        for (fs::directory_iterator it(sdkRoot / L"Lib", error), end; !error && it != end; it.increment(error)) {
            if (it->path().filename() > best.filename() && usable(it->path())) best = it->path();
        }
        return best;
    };
    if (!envSdk.empty()) {
        if (const auto path = findVersion(envSdk); !path.empty()) return path;
    }

    constexpr auto key = L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots";
    for (const DWORD view : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
        wchar_t value[MAX_PATH] = {};
        DWORD size = sizeof(value);
        if (::RegGetValueW(HKEY_LOCAL_MACHINE, key, L"KitsRoot10", RRF_RT_REG_SZ | view,
                          nullptr, value, &size) == ERROR_SUCCESS && *value) {
            if (const auto path = findVersion(value); !path.empty()) return path;
        }
    }
    const auto programFiles = programFilesX86();
    return programFiles.empty() ? fs::path{} : findVersion(programFiles / L"Windows Kits/10");
}

std::vector<std::wstring> collectLibraryDependencies(const Libraries &libs, const std::set<u32> &usedLibraries,
                                                     const std::map<u32, fs::path> &libStaticDirs,
                                                     const fs::path &legacyStaticLibDir) {
    std::vector<std::wstring> deps;
    for (size_t i = 0; i < libs.info.size(); ++i) {
        if (!usedLibraries.contains(static_cast<u32>(i))) continue;
        const edk::abi::lib_info *info = libs.info[i];
        if (!info || !info->m_pfnNotify) continue;
        const auto *rawDeps = reinterpret_cast<const char *>(
            info->m_pfnNotify(edk::abi::NotifyLib::GetDependentLibs, 0, 0));
        if (!readablePtr(rawDeps)) continue;
        const fs::path pkgDir = [&]() -> fs::path {
            if (auto it = libStaticDirs.find(static_cast<u32>(i)); it != libStaticDirs.end())
                return it->second;
            return {};
        }();
        const char *p = rawDeps;
        while (*p) {
            const std::string dep(p);
            p += dep.size() + 1;
            const std::wstring wideDep = decodeNarrowToWide(dep);
            const bool bare = dep.find_first_of("\\/:") == std::string::npos;
            if (!pkgDir.empty() && fs::is_regular_file(pkgDir / wideDep)) {
                deps.push_back((pkgDir / wideDep).wstring());
            } else if (!legacyStaticLibDir.empty() && fs::is_regular_file(legacyStaticLibDir / wideDep)) {
                deps.push_back((legacyStaticLibDir / wideDep).wstring());
            } else {
                const fs::path base = !pkgDir.empty() ? pkgDir : legacyStaticLibDir;
                deps.push_back(bare ? wideDep : (base / wideDep).wstring());
            }
        }
    }
    return deps;
}

std::vector<wchar_t> buildWindowsLinkerEnv(const fs::path &installRoot,
                                           const fs::path &vc6Root,
                                           const fs::path &linkerPath,
                                           const std::vector<fs::path> &staticLibDirs,
                                           const fs::path &stagePath,
                                           bool x64,
                                           bool *hasCrtOut = nullptr) {
    const bool vc6 = !x64 && isVc6LinkerPath(linkerPath);
    std::vector<fs::path> libraryDirs;
    auto appendLib = [&](const fs::path &dir) {
        if (dir.empty() || !fs::is_directory(dir)) return;
        const auto absolute = fs::absolute(dir).lexically_normal();
        if (std::ranges::none_of(libraryDirs, [&](const fs::path &other) {
                return _wcsicmp(other.c_str(), absolute.c_str()) == 0;
            }))
            libraryDirs.push_back(absolute);
    };
    const auto hasLibrary = [&](const wchar_t *name) {
        return std::ranges::any_of(libraryDirs, [&](const fs::path &dir) {
            return fs::is_regular_file(dir / name);
        });
    };
    if (vc6) {
        if (!vc6Root.empty()) {
            appendLib(vc6Root / L"VC98\\LIB");
        }
    } else {
        const wchar_t *const bundledRels[2] = {
            x64 ? L"tools\\sdk\\lib\\x64" : L"tools\\sdk\\lib\\x86",
            x64 ? L"tools\\lib\\x64" : L"tools\\lib\\x86",
        };
        for (const wchar_t *rel : bundledRels) {
            const fs::path bundledLib = (installRoot / rel).lexically_normal();
            if (fs::is_directory(bundledLib))
                appendLib(bundledLib);
        }
        if (const auto msvcRoot = findMsvcToolRootFromLinker(linkerPath, x64); !msvcRoot.empty())
            appendLib(msvcRoot / (x64 ? L"lib/x64" : L"lib/x86"));
        const auto targetArch = getEnvWide(L"VSCMD_ARG_TGT_ARCH");
        const bool inheritLib = targetArch.empty() ||
            (x64 ? (_wcsicmp(targetArch.c_str(), L"x64") == 0 || _wcsicmp(targetArch.c_str(), L"amd64") == 0)
                 : _wcsicmp(targetArch.c_str(), L"x86") == 0);
        if (inheritLib) {
            std::wistringstream inherited(getEnvWide(L"LIB"));
            for (std::wstring dir; std::getline(inherited, dir, L';');)
                appendLib(dir);
        }
        if (!hasLibrary(L"libcmt.lib") || !hasLibrary(L"libvcruntime.lib") ||
            !hasLibrary(L"libcpmt.lib")) {
            if (const auto msvcRoot = findInstalledMsvc(stagePath, x64); !msvcRoot.empty())
                appendLib(msvcRoot / (x64 ? L"lib/x64" : L"lib/x86"));
        }
        if (!hasLibrary(L"kernel32.lib") || !hasLibrary(L"libucrt.lib")) {
            if (const auto sdk = findWindowsSdkLibRoot(x64); !sdk.empty()) {
                appendLib(sdk / (x64 ? L"um/x64" : L"um/x86"));
                appendLib(sdk / (x64 ? L"ucrt/x64" : L"ucrt/x86"));
            }
        }
    }
    for (const auto &dir : staticLibDirs)
        appendLib(dir);
    if (hasCrtOut) {
        *hasCrtOut = vc6
            ? (hasLibrary(L"libcmt.lib") && hasLibrary(L"kernel32.lib"))
            : (hasLibrary(L"libcmt.lib") && hasLibrary(L"libvcruntime.lib") &&
               hasLibrary(L"libucrt.lib") && hasLibrary(L"kernel32.lib") &&
               hasLibrary(L"user32.lib"));
    }

    std::wstring libEnv;
    for (const auto &dir : libraryDirs) {
        if (!libEnv.empty()) libEnv += L';';
        libEnv += dir.wstring();
    }
    std::wstring pathEnv;
    if (vc6 && !vc6Root.empty()) {
        pathEnv += (vc6Root / L"Common\\MSDev98\\Bin").wstring() + L";" +
                   (vc6Root / L"VC98\\Bin").wstring() + L";";
    } else if (!linkerPath.empty() && linkerPath.has_parent_path()) {
        // 确保便携版 tools\linker\ 下的 link.exe 能找到同目录的 cvtres.exe 与依赖 DLL。
        pathEnv += linkerPath.parent_path().wstring() + L";";
    }
    pathEnv += getEnvWide(L"PATH");

    std::map<std::wstring, std::wstring> overrides{
        {L"LIB", libEnv},
        {L"PATH", pathEnv},
    };
    if (vc6 && !vc6Root.empty())
        overrides[L"MSDevDir"] = (vc6Root / L"Common\\MSDev98").wstring();
    return buildChildEnvironment(overrides);
}

edk::bytes finalizeLinkedImage(const fs::path &stageOutputPath,
                                 const std::map<std::string, std::string> &publicExports,
                                 const LinkIni &ini,
                                 const fs::path &installRoot) {
    if (!fs::is_regular_file(stageOutputPath))
        throw std::runtime_error("linker succeeded without producing output image");
    edk::bytes image = readFile(stageOutputPath);
    if (!publicExports.empty())
        FixDllExportNames(image, publicExports);

    if (!ini.postActions.empty()) {
        if (!publicExports.empty())
            saveBytes(stageOutputPath, {image.data(), image.size()});
        for (const auto &[_, action] : ini.postActions) {
            const std::string expanded = ExpandLinkMacros(action, stageOutputPath, installRoot);
            RunPostLinkAction(expanded);
        }
        image = readFile(stageOutputPath);
    }
    return image;
}

fs::path resolveLinkerLogPath(const fs::path &stagePath, const LinkIni &ini) {
    if (!ini.outputFile.empty()) {
        fs::path configured(decodeNarrowToWide(ini.outputFile));
        if (configured.is_absolute()) return configured;
        return stagePath / configured;
    }
    return stagePath / L"link-output.log";
}

LldInvocation resolveLldElfInvocation(const fs::path &clangExe, const fs::path &installRoot) {
    auto tryFile = [](const fs::path &p) -> fs::path {
        std::error_code ec;
        return (!p.empty() && fs::is_regular_file(p, ec) && !ec) ? p : fs::path{};
    };
    auto tryDir = [&](const fs::path &dir) -> fs::path {
        if (dir.empty()) return {};
        if (auto f = tryFile(dir / L"ld.lld.exe"); !f.empty()) return f;
        if (auto f = tryFile(dir / L"lld.exe"); !f.empty()) return f;
        return {};
    };
    if (!installRoot.empty() && fs::is_regular_file(installRoot / L"portable")) {
        if (auto f = tryDir(installRoot / L"tools\\llvm\\bin"); !f.empty())
            return makeLldInvocation(f, L"gnu");
    }
    if (const std::wstring envLld = getEnvWide(L"EASYCORE_LLD"); !envLld.empty()) {
        const fs::path p(envLld);
        if (auto f = tryFile(p); !f.empty()) return makeLldInvocation(f, L"gnu");
        std::error_code ec;
        if (fs::is_directory(p, ec) && !ec) {
            if (auto f = tryDir(p); !f.empty()) return makeLldInvocation(f, L"gnu");
        }
    }
    if (clangExe.has_parent_path()) {
        if (auto f = tryDir(clangExe.parent_path()); !f.empty())
            return makeLldInvocation(f, L"gnu");
    }
    if (!installRoot.empty()) {
        for (const fs::path &dir : {installRoot / L"tools\\llvm\\bin", installRoot / L"llvm\\bin"}) {
            if (auto f = tryDir(dir); !f.empty()) return makeLldInvocation(f, L"gnu");
        }
    }
    for (const wchar_t *exeName : {L"ld.lld.exe", L"lld.exe"}) {
        wchar_t foundPath[32768] = {};
        if (SearchPathW(nullptr, exeName, nullptr, static_cast<DWORD>(std::size(foundPath)), foundPath, nullptr) > 0) {
            if (auto f = tryFile(fs::path(foundPath)); !f.empty()) return makeLldInvocation(f, L"gnu");
        }
    }
    throw std::runtime_error("找不到 ld.lld.exe 或 lld.exe（Linux ELF 交叉链接器）：请随附到 tools/llvm/bin、加入 PATH 或设 EASYCORE_LLD。");
}

LldInvocation resolveLldLinkInvocation(const fs::path &installRoot) {
    auto tryFile = [](const fs::path &p) -> fs::path {
        std::error_code ec;
        return (!p.empty() && fs::is_regular_file(p, ec) && !ec) ? p : fs::path{};
    };
    auto tryDir = [&](const fs::path &dir) -> fs::path {
        if (dir.empty()) return {};
        if (auto f = tryFile(dir / L"lld-link.exe"); !f.empty()) return f;
        if (auto f = tryFile(dir / L"lld.exe"); !f.empty()) return f;
        return {};
    };
    if (!installRoot.empty() && fs::is_regular_file(installRoot / L"portable")) {
        if (auto f = tryDir(installRoot / L"tools\\llvm\\bin"); !f.empty())
            return makeLldInvocation(f, L"link");
    }
    if (const std::wstring envLld = getEnvWide(L"EASYCORE_LLD_LINK"); !envLld.empty()) {
        const fs::path p(envLld);
        if (auto f = tryFile(p); !f.empty()) return makeLldInvocation(f, L"link");
        std::error_code ec;
        if (fs::is_directory(p, ec) && !ec) {
            if (auto f = tryDir(p); !f.empty()) return makeLldInvocation(f, L"link");
        }
    }
    try {
        const fs::path clangExe = resolveClangExecutable(installRoot);
        if (clangExe.has_parent_path()) {
            if (auto f = tryDir(clangExe.parent_path()); !f.empty())
                return makeLldInvocation(f, L"link");
        }
    } catch (const std::runtime_error &) {
    }
    if (!installRoot.empty()) {
        for (const fs::path &dir : {installRoot / L"tools\\llvm\\bin", installRoot / L"llvm\\bin",
                                    installRoot / L"tools\\linker"}) {
            if (auto f = tryDir(dir); !f.empty()) return makeLldInvocation(f, L"link");
        }
    }
    for (const wchar_t *exeName : {L"lld-link.exe", L"lld.exe"}) {
        wchar_t foundPath[32768] = {};
        if (SearchPathW(nullptr, exeName, nullptr, static_cast<DWORD>(std::size(foundPath)), foundPath, nullptr) > 0) {
            if (auto f = tryFile(fs::path(foundPath)); !f.empty()) return makeLldInvocation(f, L"link");
        }
    }
    throw std::runtime_error("找不到 lld-link.exe 或 lld.exe（Windows 链接器）：请随附到 tools/llvm/bin、加入 PATH 或设 EASYCORE_LLD_LINK。");
}

fs::path resolveLinuxSysrootDir(const fs::path &installRoot, const config::TargetSpec &spec) {
    const std::string_view targetSubdir = spec.staticLibSubdir();
    const auto dir = edk::pkg::find_sysroot_dir(installRoot, targetSubdir);
    for (const auto* file : {L"libc.so", L"libc.so.6", L"Scrt1.o"}) {
        if (!fs::is_regular_file(dir / file))
            throw std::runtime_error("Linux x64 工具链缺少 " + text::WideToUtf8((dir / file).wstring()));
    }
    const fs::path ertArchive = edk::pkg::find_static_lib(installRoot, "ert", targetSubdir, false);
    if (ertArchive.empty() || !fs::is_regular_file(ertArchive)) {
        const fs::path expected =
            installRoot / L"libs" / L"ert" / L"native" / Utf8ToWide(targetSubdir) / L"libert_static.a";
        throw std::runtime_error("Linux x64 工具链缺少 " + text::WideToUtf8(expected.wstring()));
    }
    return dir;
}

edk::bytes linkStaticLinuxX64(const LinkStageDirectory &stage, const EncodedProgram &g,
                              const Libraries &libs, const config::CommandLine &line,
                              const config::TargetSpec &spec, const fs::path &installRoot) {
    {
        std::ofstream ir(stage.path / L"program.ll", std::ios::binary);
        ir.exceptions(std::ios::badbit | std::ios::failbit);
        ir << g.llvmModule;
        ir.close();
    }
    const fs::path clangExe = resolveClangExecutable(installRoot);
    const LldInvocation lld = resolveLldElfInvocation(clangExe, installRoot);
    const fs::path sysrootDir = resolveLinuxSysrootDir(installRoot, spec);

    const std::wstring targetTriple = Utf8ToWide(spec.clangTriple());
    const std::wstring picFlag = L" \"-fPIC\"";

    const std::wstring irCmd =
        quoteArg(clangExe.wstring()) +
        L" \"--target=" + targetTriple + L"\"" + picFlag +
        L" \"-O2\" \"-Wno-override-module\" \"-fno-addrsig\""
        L" \"-ffunction-sections\" \"-fdata-sections\" \"-c\" \"program.ll\" \"-o\" \"program.o\"";
    runProcess(clangExe, irCmd, stage.path, nullptr,
               stage.path / L"clang-linux-ir.log", line.verbose, line.verbose);

    const char *startupSource = spec.isEpk() ? R"C(
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
static int g_epk_started = 0;
void EasyEpkEnsureStarted(void) {
    if (!g_epk_started) {
        g_epk_started = 1;
        EStartup();
    }
}
void EasyEpkShutdown(void) {
    if (g_epk_started) {
        g_epk_started = 0;
        krnl_ShutdownUserProgram();
    }
}
)C" : "extern int EStartup(void);\nextern int krnl_RunStaticExe(int (*)(void));\n"
      "int main(void) { return krnl_RunStaticExe(EStartup); }\n";
    saveBytes(stage.path / L"easycl_startup.c",
              {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});

    const std::wstring startupCmd =
        quoteArg(clangExe.wstring()) +
        L" \"--target=" + targetTriple + L"\"" + picFlag +
        L" \"-O2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.o\"";
    runProcess(clangExe, startupCmd, stage.path, nullptr,
               stage.path / L"clang-linux-startup.log", line.verbose, line.verbose);

    std::vector<std::wstring> args = { lld.exe.wstring() };
    args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
    if (spec.isEpk()) {
        // 仅导出易包生命周期钩子与 __easy_epk_* 符号，避免内部运行时符号与宿主冲突。
        const char *versionScript =
            "{\n"
            "  global:\n"
            "    EasyEpkEnsureStarted;\n"
            "    EasyEpkShutdown;\n"
            "    __easy_epk_*;\n"
            "  local:\n"
            "    *;\n"
            "};\n";
        saveBytes(stage.path / L"exports.map",
                  {reinterpret_cast<const unsigned char *>(versionScript), std::strlen(versionScript)});
        args.push_back(L"-shared");
        args.push_back(L"--gc-sections");
        args.push_back(L"--eh-frame-hdr");
        args.push_back(L"--version-script=exports.map");
        args.push_back(L"-L");
        args.push_back(sysrootDir.wstring());
        args.push_back(L"-o");
        args.push_back(L"linked.elf");
        args.push_back((sysrootDir / L"crti.o").wstring());
        args.push_back((sysrootDir / L"crtbeginS.o").wstring());
    } else {
        args.push_back(L"-pie");
        args.push_back(L"-dynamic-linker");
        args.push_back(L"/lib64/ld-linux-x86-64.so.2");
        args.push_back(L"--gc-sections");
        args.push_back(L"--eh-frame-hdr");
        args.push_back(L"--as-needed");
        args.push_back(L"-L");
        args.push_back(sysrootDir.wstring());
        args.push_back(L"-o");
        args.push_back(L"linked.elf");
        args.push_back((sysrootDir / L"Scrt1.o").wstring());
        args.push_back((sysrootDir / L"crti.o").wstring());
        args.push_back((sysrootDir / L"crtbeginS.o").wstring());
    }
    args.push_back(L"easycl_startup.o");
    args.push_back(L"program.o");
    args.push_back(L"--start-group");
    for (const auto &extra : collectProjectInputs(g, line, spec))
        args.push_back(extra.wstring());
    const bool hasRuntimeDebug = spec.debug == config::SourceDebug::RuntimeHooks;
    if (hasRuntimeDebug) {
        const auto runtime = sysrootDir / L"libeasy_source_debug.a";
        if (!fs::is_regular_file(runtime))
            throw std::runtime_error("工具链缺少 Linux 源码调试运行时，请重新同步发行目录。");
        args.push_back(runtime.wstring());
    }
    bool usesAlGui = false;
    for (size_t i = 0; i < libs.files.size(); ++i) {
        if (!g.usedLibraries.contains(static_cast<u32>(i))) continue;
        if (i < libs.info.size() && libs.info[i] && libs.info[i]->m_szGuid &&
            !_stricmp(libs.info[i]->m_szGuid, edk::abi::kAlGuiLibraryGuid))
            usesAlGui = true;
        const std::wstring stem = libs.files[i].stem().wstring();
        const fs::path libA = edk::pkg::find_static_lib(installRoot, text::WideToUtf8(stem), spec.staticLibSubdir(), false);
        if (libA.empty() || !fs::is_regular_file(libA)) {
            const fs::path expected = installRoot / L"libs" / stem / L"native" /
                                      Utf8ToWide(spec.staticLibSubdir()) / (L"lib" + stem + L"_static.a");
            throw std::runtime_error("缺少 Linux x64 (glibc) 静态支持库: " + text::WideToUtf8(expected.wstring()));
        }
        args.push_back(libA.wstring());
    }
    if (usesAlGui) {
        // 目标系统提供 X11/XCB 的间接依赖。可执行文件自身仍需解析所有未定义引用。
        args.push_back(L"--allow-shlib-undefined");
        for (const auto* name : {L"X11", L"xcb", L"fontconfig", L"freetype"})
            args.push_back(std::wstring(L"-l") + name);
    }
    if ((usesAlGui || hasRuntimeDebug) && !fs::is_regular_file(sysrootDir / L"libc++.a") &&
        fs::is_regular_file(sysrootDir / L"libstdc++.a"))
        args.push_back((sysrootDir / L"libstdc++.a").wstring());
    if (fs::is_regular_file(sysrootDir / L"libc++.a"))
        args.push_back((sysrootDir / L"libc++.a").wstring());
    if (fs::is_regular_file(sysrootDir / L"libc++abi.a"))
        args.push_back((sysrootDir / L"libc++abi.a").wstring());
    args.push_back(L"-lgcc_s");
    args.push_back(L"-lgcc");
    if (fs::is_regular_file(sysrootDir / L"libgcc_eh.a"))
        args.push_back((sysrootDir / L"libgcc_eh.a").wstring());
    args.push_back(L"-lpthread");
    args.push_back(L"-ldl");
    args.push_back(L"-lm");
    args.push_back(L"-lrt");
    args.push_back(L"-lc");
    args.push_back(L"--end-group");
    args.push_back((sysrootDir / L"crtendS.o").wstring());
    args.push_back((sysrootDir / L"crtn.o").wstring());

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    runProcess(lld.exe, cmd, stage.path, nullptr,
               stage.path / L"lld-linux.log", line.verbose, line.verbose);
    const fs::path outElf = stage.path / L"linked.elf";
    if (!fs::is_regular_file(outElf))
        throw std::runtime_error("ld.lld succeeded without producing linked.elf");
    return readFile(outElf);
}

edk::bytes packageAndroidLibrary(const fs::path &stage, const std::string &cls,
                                 std::wstring_view abi, bool verbose) {
    const auto write = [&](const fs::path &file, const std::string &value) {
        saveBytes(file, {reinterpret_cast<const u8 *>(value.data()), value.size()});
    };
    const auto jdk = openeasy::android_paths::jdk_home();
    if (jdk.empty())
        throw std::runtime_error("导出 Android AAR 需要 JDK 17+，请在工具链管理器中安装，或设置 JAVA_HOME。");
    const auto run = [&](const wchar_t *name, const std::wstring &args) {
        const auto tool = jdk / L"bin" / name;
        runProcess(tool, quoteArg(tool.wstring()) + L" " + args, stage, nullptr,
                   stage / L"aar-build.log", verbose, verbose);
    };
    const auto archive = stage / L"aar";
    const auto jni = archive / L"jni" / abi;
    fs::create_directories(jni);
    fs::rename(stage / L"linked.so", jni / ("liboe_" + cls + ".so"));
    write(archive / L"AndroidManifest.xml",
          "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\" "
          "package=\"org.alongscode.openeasy.library." + cls + "\">\n"
          "    <uses-sdk android:minSdkVersion=\"28\"/>\n</manifest>\n");
    const auto keep = "-keep class org.alongscode.openeasy.lib." + cls;
    write(archive / L"proguard.txt", keep + " { *; }\n" + keep + "$* { *; }\n");
    run(L"javac.exe", L"-encoding UTF-8 -proc:none --release 8 -classpath . -d classes " + Utf8ToWide(cls) + L".java");
    const std::wstring create = L"--create --date=2020-01-01T00:00:00Z --no-manifest --file ";
    run(L"jar.exe", create + L"aar/classes.jar -C classes .");
    run(L"jar.exe", create + L"library.aar -C aar .");
    return readFile(stage / L"library.aar");
}

// Android 由宿主调用导出的 C 入口。目标库独立存放，禁止扫描 Windows 和 glibc 目录。
edk::bytes linkAndroid(const LinkStageDirectory &stage, const EncodedProgram &program,
                       const Libraries &libs, const config::CommandLine &line,
                       const config::TargetSpec &spec, const fs::path &root) {
    const bool arm64 = spec.arch == config::TargetArch::Arm64;
    const bool armv7a = spec.arch == config::TargetArch::Armv7a;
    const bool x64 = spec.arch == config::TargetArch::X64;
    const std::wstring_view abi = arm64 ? L"arm64-v8a" : (armv7a ? L"armeabi-v7a" : L"x86_64");
    const std::string_view targetSubdir = spec.staticLibSubdir();
    std::vector<fs::path> archives;
    std::vector<fs::path> javaAdapters, nativeRecords;
    bool usesAlGui = false;
    for (const auto slot : program.usedLibraries) {
        if (slot >= libs.files.size() || libs.files[slot].empty())
            throw std::runtime_error("Android 支持库缺少声明，库号 " + std::to_string(slot));
        if (slot < libs.info.size() && libs.info[slot] && libs.info[slot]->m_szGuid &&
            !_stricmp(libs.info[slot]->m_szGuid, edk::abi::kAlGuiLibraryGuid))
            usesAlGui = true;
        // Java EDK 的 FNE 只提供签名。只编译程序实际引用的库，普通 Android 原生库仍走静态链接。
        const auto stem = libs.files[slot].stem();
        const std::string stemUtf8 = text::WideToUtf8(stem.wstring());
        const auto java = edk::pkg::find_android_bundle_dir(root, stemUtf8);
        if (slot < libs.info.size() && libs.info[slot] &&
            (edk::abi::Raw(libs.info[slot]->m_dwState) & edk::abi::os_all) == edk::abi::os_android &&
            !java.empty() && fs::is_regular_file(java / L"manifest.json")) {
            if (!fs::is_regular_file(java / L"adapter.cpp") || !fs::is_regular_file(java / L"library.jar"))
                throw std::runtime_error("请重新安装 Java 支持库：" + stemUtf8);
            javaAdapters.push_back(java / L"adapter.cpp");
            continue;
        }
        // Native libraries may use the same dependency record for manifest-only
        // requirements. They never need the Java bridge or an additional JAR.
        if (program.androidLibrary.empty() && !java.empty()) {
            const auto record = java / L"native.cpp";
            if (fs::is_regular_file(record))
                nativeRecords.push_back(record);
        }
        const auto file = edk::pkg::find_static_lib(root, stemUtf8, targetSubdir, false);
        if (file.empty() || !fs::is_regular_file(file)) {
            const fs::path expected = root / L"libs" / stem / L"native" /
                                      Utf8ToWide(targetSubdir) / (L"lib" + stem.wstring() + L"_static.a");
            throw std::runtime_error("缺少 Android 目标静态库：" + text::WideToUtf8(expected.wstring()));
        }
        archives.push_back(file);
    }
    namespace paths = openeasy::android_paths;
    bool forced{};
    const auto ndk = paths::ndk_home(root, paths::sdk_home(), forced);
    if (ndk.empty() || !paths::complete_ndk(ndk, arm64, x64, armv7a))
        throw std::runtime_error(forced ? "指定的 Android NDK 不完整，请检查 ANDROID_NDK_HOME、ANDROID_NDK_ROOT 或 tools/android-ndk。"
                                        : "未找到完整的 Android NDK，请在工具链管理器中安装，或设置 ANDROID_NDK_HOME。");
    const auto clang = fs::absolute(ndk) / L"toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe";
    const auto write = [&](const wchar_t *name, std::string_view text) {
        saveBytes(stage.path / name, {reinterpret_cast<const u8 *>(text.data()), text.size()});
    };
    write(L"program.ll", program.llvmModule);
    const auto &cls = program.androidLibrary;
    if (!cls.empty()) {
        if (usesAlGui || !javaAdapters.empty() || !program.dllIds.empty())
            throw std::runtime_error("AAR 不支持依赖 AlGUI 宿主、Java EDK 或外部 DLL 命令的子程序。");
        const auto sources = android_aar::generate(program);
        write((Utf8ToWide(cls) + L".java").c_str(), sources.java);
        write(L"easy_android.cpp", sources.cpp);
        write(L"android.map", "{ global: JNI_OnLoad; JNI_OnUnload; local: *; };\n");
    } else {
        write(L"easy_android.cpp", R"CPP(
extern "C" int EStartup();
extern "C" int krnl_RunStaticExe(int (*)());
extern "C" __attribute__((visibility("default"))) int easy_android_main() {
    return krnl_RunStaticExe(EStartup);
}
)CPP");
        write(L"android.map", "{ global: easy_android_main; Java_org_alongscode_openeasy_*; JNI_OnLoad*; JNI_OnUnload*; local: *; };\n");
    }
    std::wstring cmd = quoteArg(clang.wstring());
    cmd += L" --target=" + Utf8ToWide(spec.clangTriple());
    if (arm64 || armv7a) cmd += L" -Wl,--pack-dyn-relocs=none";
    cmd += L" -shared -fPIC -O2 -ffunction-sections -fdata-sections -Wno-override-module"
           L" -Wl,--no-undefined,--gc-sections,--version-script=android.map";
    if (!armv7a) cmd += L",-z,max-page-size=16384";
    cmd += L" -static-libstdc++ easy_android.cpp program.ll -Wl,--start-group";
    if (!cls.empty()) {
        const auto sdk = root / L"tools/java-edk";
        if (!fs::is_regular_file(sdk / L"bridge/aar.hpp"))
            throw std::runtime_error("工具链缺少 AAR 导出头文件，请重新同步发行目录。");
        cmd += L" -Wl,-soname,liboe_" + Utf8ToWide(cls) + L".so -std=c++17 -I" +
               quoteArg((sdk / L"include").wstring()) + L" -I" + quoteArg((sdk / L"bridge").wstring());
    }
    if (usesAlGui)
        cmd += L" -Wl,-u,Java_org_alongscode_openeasy_MainActivity_create";
    if (line.sourceDebugToken) {
        const auto runtime = root / L"tools/source_debug/runtime.cpp";
        if (!fs::is_regular_file(runtime))
            throw std::runtime_error("工具链缺少 Android 源码调试运行时，请重新同步发行目录。");
        cmd += L" -std=c++17 -DOE_DEBUG_TOKEN=" + text::Utf8ToWide(*line.sourceDebugToken)
             + L" " + quoteArg(runtime.wstring());
    }
    if (!javaAdapters.empty()) {
        const auto sdk = root / L"tools/java-edk";
        if (!fs::is_regular_file(sdk / L"bridge/bridge.cpp"))
            throw std::runtime_error("工具链缺少 Java EDK 桥接源码，请重新同步发行目录。");
        cmd += L" -std=c++17 -I" + quoteArg((sdk / L"include").wstring())
             + L" -I" + quoteArg((sdk / L"bridge").wstring())
             + L" " + quoteArg((sdk / L"bridge/bridge.cpp").wstring());
        for (const auto &file : javaAdapters)
            cmd += L" " + quoteArg(file.wstring());
    }
    for (const auto &file : nativeRecords)
        cmd += L" " + quoteArg(file.wstring());
    for (const auto &extra : collectProjectInputs(program, line, spec))
        cmd += L" " + quoteArg(extra.wstring());
    for (const auto &file : archives)
        cmd += L" " + quoteArg(file.wstring());
    cmd += L" -Wl,--end-group -ljnigraphics -landroid -llog -ldl -lm -o linked.so";
    runProcess(clang, cmd, stage.path, nullptr, stage.path / L"android-link.log",
               line.verbose && !line.sourceDebugToken, line.verbose);
    auto image = readFile(stage.path / L"linked.so");
    // ELF64 (arm64/x86_64) 或 ELF32 (armeabi-v7a)、little-endian、ET_DYN，架构应与所选 Android ABI 一致。
    const u8 expectedClass = armv7a ? 1u : 2u;
    const u16 expectedMachine = arm64 ? 183u : (armv7a ? 40u : 62u);
    const u16 gotMachine = image.size() >= 20
        ? static_cast<u16>(static_cast<u16>(image[18]) | (static_cast<u16>(image[19]) << 8))
        : 0u;
    if (image.size() < 52 || std::memcmp(image.data(), "\x7f" "ELF", 4) ||
        image[4] != expectedClass || image[5] != 1 ||
        image[16] != 3 || image[17] || gotMachine != expectedMachine)
        throw std::runtime_error("Android 链接产物不是指定架构的 ELF 共享库。");
    if (!cls.empty()) return packageAndroidLibrary(stage.path, cls, abi, line.verbose);
    return image;
}

std::vector<std::string> extractElfDefinedSymbols(const edk::bytes &obj, u8 expectedClass, u16 expectedMachine) {
    auto rd16 = [&](size_t off) -> u16 {
        if (off + 2 > obj.size()) throw std::runtime_error("ELF 目标文件意外截断");
        return static_cast<u16>(static_cast<u16>(obj[off]) | (static_cast<u16>(obj[off + 1]) << 8));
    };
    auto rd32 = [&](size_t off) -> u32 {
        if (off + 4 > obj.size()) throw std::runtime_error("ELF 目标文件意外截断");
        return static_cast<u32>(obj[off]) |
               (static_cast<u32>(obj[off + 1]) << 8) |
               (static_cast<u32>(obj[off + 2]) << 16) |
               (static_cast<u32>(obj[off + 3]) << 24);
    };
    auto rd64 = [&](size_t off) -> u64 {
        return static_cast<u64>(rd32(off)) | (static_cast<u64>(rd32(off + 4)) << 32);
    };

    if (obj.size() < 52 || std::memcmp(obj.data(), "\x7f" "ELF", 4) != 0 ||
        obj[4] != expectedClass || obj[5] != 1)
        throw std::runtime_error("ELF 静态库目标文件头不匹配指定架构");
    const u16 eType = rd16(16);
    const u16 eMachine = rd16(18);
    if (eType != 1u || eMachine != expectedMachine)
        throw std::runtime_error("ELF 静态库目标文件不是指定架构的 ET_REL 可重定位目标");

    std::vector<std::string> symbols;
    const bool is64 = (expectedClass == 2u);
    const u64 shoff = is64 ? rd64(40) : static_cast<u64>(rd32(32));
    const u16 shentsize = is64 ? rd16(58) : rd16(46);
    u64 shnum = is64 ? rd16(60) : rd16(48);
    if (shoff == 0 || shentsize < (is64 ? 64u : 40u))
        return symbols;
    if (shnum == 0)
        shnum = is64 ? rd64(static_cast<size_t>(shoff + 32)) : static_cast<u64>(rd32(static_cast<size_t>(shoff + 20)));
    if (shoff > obj.size() || shnum > (obj.size() - shoff) / shentsize)
        throw std::runtime_error("ELF 节表越界");

    for (u64 i = 0; i < shnum; ++i) {
        const size_t sh = static_cast<size_t>(shoff + i * shentsize);
        const u32 shType = rd32(sh + 4);
        if (shType != 2u) continue; // SHT_SYMTAB
        const u64 symOff = is64 ? rd64(sh + 24) : static_cast<u64>(rd32(sh + 16));
        const u64 symSize = is64 ? rd64(sh + 32) : static_cast<u64>(rd32(sh + 20));
        const u32 strIdx = is64 ? rd32(sh + 40) : rd32(sh + 24);
        const u64 entSize = is64 ? rd64(sh + 56) : static_cast<u64>(rd32(sh + 36));
        const u64 minEnt = is64 ? 24u : 16u;
        if (entSize < minEnt || strIdx >= shnum) continue;
        if (symOff > obj.size() || symSize > obj.size() - symOff) continue;

        const size_t strSh = static_cast<size_t>(shoff + static_cast<u64>(strIdx) * shentsize);
        const u64 strOff = is64 ? rd64(strSh + 24) : static_cast<u64>(rd32(strSh + 16));
        const u64 strSize = is64 ? rd64(strSh + 32) : static_cast<u64>(rd32(strSh + 20));
        if (strOff > obj.size() || strSize > obj.size() - strOff) continue;

        const u64 count = symSize / entSize;
        for (u64 s = 0; s < count; ++s) {
            const size_t entry = static_cast<size_t>(symOff + s * entSize);
            const u32 stName = rd32(entry);
            const u8 stInfo = is64 ? obj[entry + 4] : obj[entry + 12];
            const u16 stShndx = is64 ? rd16(entry + 6) : rd16(entry + 14);
            const u8 bind = stInfo >> 4;
            if ((bind != 1u && bind != 2u && bind != 10u) || stShndx == 0u || stName == 0u || stName >= strSize)
                continue;
            const size_t namePos = static_cast<size_t>(strOff + stName);
            const size_t maxLen = static_cast<size_t>(strSize - stName);
            const void *nul = std::memchr(obj.data() + namePos, '\0', maxLen);
            const size_t len = nul ? static_cast<size_t>(static_cast<const u8 *>(nul) - (obj.data() + namePos)) : maxLen;
            if (len > 0)
                symbols.emplace_back(reinterpret_cast<const char *>(obj.data() + namePos), len);
        }
    }
    return symbols;
}

edk::bytes buildElfStaticArchive(std::string_view memberName, const edk::bytes &obj,
                                 u8 expectedClass, u16 expectedMachine) {
    const auto symbols = extractElfDefinedSymbols(obj, expectedClass, expectedMachine);
    auto appendHeader = [](edk::bytes &out, std::string_view name, std::string_view mode, size_t size) {
        char hdr[60];
        std::memset(hdr, ' ', sizeof(hdr));
        const size_t nlen = std::min<size_t>(name.size(), 16u);
        std::memcpy(hdr, name.data(), nlen);
        hdr[16] = '0'; // mtime
        hdr[28] = '0'; // uid
        hdr[34] = '0'; // gid
        std::memcpy(hdr + 40, mode.data(), std::min<size_t>(mode.size(), 8u));
        const std::string sz = std::to_string(size);
        if (sz.size() > 10u) throw std::runtime_error("归档成员体积超出 GNU ar 头上限");
        std::memcpy(hdr + 48, sz.data(), sz.size());
        hdr[58] = '`';
        hdr[59] = '\n';
        out.insert(out.end(), reinterpret_cast<const u8 *>(hdr), reinterpret_cast<const u8 *>(hdr) + 60);
    };
    auto appendBe32 = [](edk::bytes &out, u32 v) {
        out.push_back(static_cast<u8>((v >> 24) & 0xFFu));
        out.push_back(static_cast<u8>((v >> 16) & 0xFFu));
        out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
        out.push_back(static_cast<u8>(v & 0xFFu));
    };

    edk::bytes archive;
    const char magic[8] = {'!', '<', 'a', 'r', 'c', 'h', '>', '\n'};
    archive.insert(archive.end(), reinterpret_cast<const u8 *>(magic), reinterpret_cast<const u8 *>(magic) + 8);

    if (!symbols.empty()) {
        size_t strBytes = 0;
        for (const auto &s : symbols) strBytes += s.size() + 1u;
        const size_t symtabSize = 4u + 4u * symbols.size() + strBytes;
        const size_t symtabPadded = symtabSize + (symtabSize & 1u);
        const size_t memberOffset = 8u + 60u + symtabPadded;
        if (memberOffset > 0xFFFFFFFFu)
            throw std::runtime_error("归档符号表偏移超出 32 位 ar 索引范围");
        appendHeader(archive, "/", "0", symtabSize);
        appendBe32(archive, static_cast<u32>(symbols.size()));
        for (size_t i = 0; i < symbols.size(); ++i)
            appendBe32(archive, static_cast<u32>(memberOffset));
        for (const auto &s : symbols) {
            archive.insert(archive.end(), reinterpret_cast<const u8 *>(s.data()),
                           reinterpret_cast<const u8 *>(s.data()) + s.size());
            archive.push_back(0u);
        }
        if (symtabSize & 1u)
            archive.push_back('\n');
    }

    const std::string memberField = std::string(memberName) + "/";
    appendHeader(archive, memberField, "100644", obj.size());
    archive.insert(archive.end(), obj.begin(), obj.end());
    if (obj.size() & 1u)
        archive.push_back('\n');
    return archive;
}

} // namespace

edk::bytes LinkStaticArchive(const EncodedProgram &g,
                             const config::CommandLine &line,
                             const config::TargetSpec &spec) {
    LinkStageDirectory stage;
    const fs::path installRoot = resolveInstallRoot(line);

    if (spec.isWindows()) {
        compileProgramIr(stage.path, g.llvmModule, installRoot, spec, false, line.verbose);
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        std::vector<std::wstring> args = { lld.exe.wstring() };
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            L"/lib",
            L"/nologo",
            L"/out:output.lib",
            L"program.obj",
        });
        for (const auto &extra : collectProjectInputs(g, line, spec))
            args.push_back(extra.wstring());
        std::wstring cmd;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i) cmd += L' ';
            cmd += quoteArg(args[i]);
        }
        runProcess(lld.exe, cmd, stage.path, nullptr,
                   stage.path / L"lld-lib.log", line.verbose, line.verbose);
        const fs::path outLib = stage.path / L"output.lib";
        if (!fs::is_regular_file(outLib))
            throw std::runtime_error("lld-link /lib succeeded without producing output.lib");
        auto archive = readFile(outLib);
        if (archive.size() < 8 || std::memcmp(archive.data(), "!<arch>\n", 8) != 0)
            throw std::runtime_error("生成的 Windows 静态库归档格式无效");
        return archive;
    }

    if (spec.isElf()) {
        saveBytes(stage.path / L"program.ll",
                  {reinterpret_cast<const u8 *>(g.llvmModule.data()), g.llvmModule.size()});
        const fs::path clangExe = resolveClangExecutable(installRoot);
        const std::wstring targetTriple = Utf8ToWide(spec.clangTriple());
        const std::wstring irCmd =
            quoteArg(clangExe.wstring()) +
            L" \"--target=" + targetTriple + L"\" \"-fPIC\""
            L" \"-O2\" \"-Wno-override-module\" \"-fno-addrsig\""
            L" \"-ffunction-sections\" \"-fdata-sections\" \"-c\" \"program.ll\" \"-o\" \"program.o\"";
        runProcess(clangExe, irCmd, stage.path, nullptr,
                   stage.path / L"clang-elf-archive.log", line.verbose, line.verbose);
        const fs::path outObj = stage.path / L"program.o";
        if (!fs::is_regular_file(outObj))
            throw std::runtime_error("clang succeeded without producing program.o");
        const auto objBytes = readFile(outObj);
        const u8 expectedClass = spec.is64Bit() ? 2u : 1u;
        const u16 expectedMachine =
            spec.arch == config::TargetArch::Arm64  ? 183u :
            spec.arch == config::TargetArch::Armv7a ? 40u  :
            spec.arch == config::TargetArch::X64    ? 62u  : 3u;
        return buildElfStaticArchive("program.o", objBytes, expectedClass, expectedMachine);
    }

    throw std::runtime_error("暂不支持为目标平台生成静态库归档：" + std::string(spec.clangTriple()));
}

edk::bytes LinkStatic(const EncodedProgram &g, const Libraries &libs,
                        const config::CommandLine &line,
                        const config::TargetSpec &spec,
                        const edk::bytes &icon, const edk::bytes &manifest) {
    LinkStageDirectory stage;
    const fs::path installRoot = resolveInstallRoot(line);
    if (spec.isAndroid())
        return linkAndroid(stage, g, libs, line, spec, installRoot);
    if (spec.isLinux())
        return linkStaticLinuxX64(stage, g, libs, line, spec, installRoot);
    if (!spec.isWindows())
        throw std::runtime_error("暂不支持直接静态链接目标平台：" + std::string(spec.clangTriple()));

    const bool x64 = spec.is64Bit();
    const bool isDll = spec.isDllLike();
    const bool isConsole = g.kind == eobjparse::sections::CompileTarget::WindowsConsole;

    const std::string_view targetSubdir = spec.staticLibSubdir();
    const fs::path legacyStaticLibDir = installRoot / L"static_lib" / Utf8ToWide(targetSubdir);

    LinkIni ini;
    // OpenEasy 统一使用自带或工具链管理器定位的 LLVM LLD，不再读取旧版易语言 tools\link.ini，
    // 避免被第三方链接器包装器（如易核 EasyMaxCore / VC6 link.exe）劫持。

    std::vector<fs::path> libResFiles;
    std::vector<fs::path> libStaticFiles;
    std::map<u32, fs::path> libStaticDirBySlot;
    std::vector<fs::path> staticLibDirs;
    auto pushStaticDir = [&](const fs::path &dir) {
        if (dir.empty() || !fs::is_directory(dir)) return;
        const fs::path norm = dir.lexically_normal();
        if (std::ranges::none_of(staticLibDirs, [&](const fs::path &existing) {
                return _wcsicmp(existing.c_str(), norm.c_str()) == 0;
            })) {
            staticLibDirs.push_back(norm);
        }
    };
    for (size_t i = 0; i < libs.files.size(); ++i) {
        if (!g.usedLibraries.contains(static_cast<u32>(i))) continue;
        const auto &file = libs.files[i];
        const std::wstring stem = file.stem().wstring();
        const std::string stemUtf8 = text::WideToUtf8(stem);
        const std::wstring staticName = stem + L"_static.lib";
        auto staticFile = edk::pkg::find_static_lib(installRoot, stemUtf8, targetSubdir, true);
        if (staticFile.empty() || !fs::is_regular_file(staticFile)) {
            const std::string arch = x64 ? "x64" : "x86";
            throw std::runtime_error("支持库 " + stemUtf8 +
                                     " 未提供 Windows " + arch + " 静态链接版本（缺少 " +
                                     text::WideToUtf8(staticName) + "）。");
        }
        libStaticDirBySlot[static_cast<u32>(i)] = staticFile.parent_path();
        pushStaticDir(staticFile.parent_path());
        libStaticFiles.push_back(std::move(staticFile));
        const fs::path resCandidate = edk::pkg::find_static_res(installRoot, stemUtf8, targetSubdir);
        if (!resCandidate.empty() && fs::is_regular_file(resCandidate))
            libResFiles.push_back(resCandidate);
    }
    if (g.usesOdbc) {
        // ERT 已内置全部 ODBC 接口与动态加载 odbc32.dll，
        // 仅当搜索目录中存在独立的 odbcdb_static.lib 时才附加链接。
        const fs::path odbcLib = edk::pkg::find_static_lib(installRoot, "odbcdb", targetSubdir, true);
        if (!odbcLib.empty() && fs::is_regular_file(odbcLib)) {
            pushStaticDir(odbcLib.parent_path());
            libStaticFiles.push_back(odbcLib);
        }
    }
    pushStaticDir(legacyStaticLibDir);

    compileProgramIr(stage.path, g.llvmModule, installRoot, spec, false, line.verbose);
    const edk::bytes resBytes = BuildAppResourceFile(icon, manifest, libResFiles);
    saveBytes(stage.path / L"app.res", {resBytes.data(), resBytes.size()});

    const fs::path relOutput = stageOutputFile(stage.path, spec, line);
    std::map<std::string, std::string> publicExports;
    if (isDll)
        publicExports = writeDllExportsDef(stage.path / L"exports.def", g, spec);

    const auto depLibs = collectLibraryDependencies(libs, g.usedLibraries, libStaticDirBySlot, legacyStaticLibDir);
    const auto projectInputs = collectProjectInputs(g, line, spec);

    fs::path linkerExe;
    std::vector<std::wstring> args;
    std::vector<wchar_t> childEnv;
    const std::vector<wchar_t> *envPtr = nullptr;

    if (x64) {
        const char *startupSource = isDll ? R"C(
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
extern int _DllMainCRTStartup(void *, unsigned long, void *);
static int started;
int EasyStaticDllEntry(void *module, unsigned long reason, void *reserved) {
    if (reason == 0 && started) {
        started = 0;
        krnl_ShutdownUserProgram();
    }
    if (!_DllMainCRTStartup(module, reason, reserved)) return 0;
    if (reason == 1) {
        started = EStartup() != 0;
        return started;
    }
    return 1;
}
)C" : "extern int EStartup(void);\nextern int krnl_RunStaticExe(int (*)(void));\n"
      "int main(void) { return krnl_RunStaticExe(EStartup); }\n";
        saveBytes(stage.path / L"easycl_startup.c",
                  {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});

        const fs::path clangExe = resolveClangExecutable(installRoot);
        const std::wstring startupCmd =
            quoteArg(clangExe.wstring()) +
            L" \"--target=" + Utf8ToWide(spec.clangTriple()) +
            L"\" \"-O2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.obj\"";
        runProcess(clangExe, startupCmd, stage.path, nullptr,
                   stage.path / L"clang-startup.log", line.verbose, line.verbose);

        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        childEnv = buildWindowsLinkerEnv(installRoot, {}, lld.exe, staticLibDirs, stage.path, true);
        envPtr = &childEnv;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {L"easycl_startup.obj", L"program.obj"});
    } else {
        const char *startupSource = isDll ? R"C(
extern const void __eapp_info;
extern void krnl_SetStaticEAppInfo(const void *);
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
extern int __stdcall _DllMainCRTStartup(void *, unsigned long, void *);
static int started;
int __stdcall EasyStaticDllEntry(void *module, unsigned long reason, void *reserved) {
    if (reason == 0 && started) {
        started = 0;
        krnl_ShutdownUserProgram();
    }
    if (!_DllMainCRTStartup(module, reason, reserved)) return 0;
    if (reason == 1) {
        krnl_SetStaticEAppInfo(&__eapp_info);
        started = EStartup() != 0;
        return started;
    }
    return 1;
}
)C" : R"C(
extern const void __eapp_info;
extern void krnl_SetStaticEAppInfo(const void *);
extern int EStartup(void);
extern int krnl_RunStaticExe(int (*)(void));
int main(void) {
    krnl_SetStaticEAppInfo(&__eapp_info);
    return krnl_RunStaticExe(EStartup);
}
)C";
        saveBytes(stage.path / L"easycl_startup.c",
                  {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});
        const fs::path clangExe = resolveClangExecutable(installRoot);
        const std::wstring startupCmd =
            quoteArg(clangExe.wstring()) +
            L" \"--target=" + Utf8ToWide(spec.clangTriple()) +
            L"\" \"-O2\" \"-mno-sse\" \"-mno-sse2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.obj\"";
        runProcess(clangExe, startupCmd, stage.path, nullptr,
                   stage.path / L"clang-startup.log", line.verbose, line.verbose);

        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            (stage.path / L"easycl_startup.obj").wstring(),
            (stage.path / L"program.obj").wstring(),
        });
        childEnv = buildWindowsLinkerEnv(installRoot, {}, linkerExe, staticLibDirs, stage.path, false);
        envPtr = &childEnv;

        for (const auto &libFile : libStaticFiles) args.push_back(libFile.wstring());
        for (const auto &dep : depLibs) args.push_back(dep);
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        args.insert(args.end(), {
            L"kernel32.lib", L"user32.lib", L"gdi32.lib", L"comctl32.lib", L"ws2_32.lib",
            L"userenv.lib", L"bcrypt.lib", L"ntdll.lib", L"synchronization.lib",
            L"winmm.lib", L"msimg32.lib", L"winspool.lib", L"comdlg32.lib",
            L"advapi32.lib", L"shell32.lib", L"ole32.lib", L"oleaut32.lib",
            L"uuid.lib", L"odbc32.lib", L"odbccp32.lib",
            L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib",
            (stage.path / L"app.res").wstring(),
            L"/nologo",
            L"/machine:I386",
            L"/safeseh:no",
            // 兼容旧易语言模块通过 CallWindowProcA 直接执行字节集机器码（如 Bzw/精易等）
            L"/nxcompat:no",
        });
        for (const auto &dir : staticLibDirs)
            args.push_back(L"/LIBPATH:" + dir.wstring());
        if (isDll) {
            args.insert(args.end(), {
                L"/dll",
                L"/entry:EasyStaticDllEntry@12",
                L"/def:" + (stage.path / L"exports.def").wstring(),
            });
        } else if (isConsole) {
            args.insert(args.end(), {L"/subsystem:console", L"/entry:mainCRTStartup"});
        } else {
            args.insert(args.end(), {L"/subsystem:windows", L"/entry:mainCRTStartup"});
        }
        args.push_back(L"/out:" + (stage.path / relOutput).wstring());
    }

    if (x64) {
        for (const auto &libFile : libStaticFiles) args.push_back(libFile.wstring());
        for (const auto &dep : depLibs) args.push_back(dep);
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        args.insert(args.end(), {
            L"kernel32.lib", L"user32.lib", L"gdi32.lib", L"comctl32.lib", L"ws2_32.lib",
            L"userenv.lib", L"bcrypt.lib", L"ntdll.lib", L"synchronization.lib",
            L"winmm.lib", L"msimg32.lib", L"winspool.lib", L"comdlg32.lib",
            L"advapi32.lib", L"shell32.lib", L"ole32.lib", L"oleaut32.lib",
            L"uuid.lib", L"odbc32.lib", L"odbccp32.lib",
            L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib",
            L"app.res",
            L"/nologo",
            L"/machine:x64",
            L"/nxcompat:no",
        });
        for (const auto &dir : staticLibDirs)
            args.push_back(L"/LIBPATH:" + dir.wstring());
        if (isDll) {
            args.insert(args.end(), {
                L"/dll", L"/entry:EasyStaticDllEntry", L"/def:exports.def",
            });
        } else if (isConsole) {
            args.insert(args.end(), {L"/subsystem:console", L"/entry:mainCRTStartup"});
        } else {
            args.insert(args.end(), {L"/subsystem:windows", L"/entry:mainCRTStartup"});
        }
        args.push_back(L"/out:" + relOutput.wstring());
    }

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    if (!x64 && !ini.extraArgs.empty()) {
        cmd += L' ' + expandAndResolveExtraArgs(ini.extraArgs, installRoot);
        // link.ini 可能默认指定 /SUBSYSTEM:WINDOWS，控制台工程在末尾强制切回 CONSOLE。
        if (isConsole && !isDll)
            cmd += L" /SUBSYSTEM:CONSOLE";
    }

    const fs::path logPath = resolveLinkerLogPath(stage.path, ini);
    runProcess(linkerExe, cmd, stage.path, envPtr, logPath,
               line.verbose || ini.showCommandLine,
               line.verbose || ini.showWarning);

    return finalizeLinkedImage(stage.path / relOutput, publicExports, ini, installRoot);
}

edk::bytes LinkDynamic(const EncodedProgram &g, const config::CommandLine &line,
                         const config::TargetSpec &spec,
                         const edk::bytes &icon, const edk::bytes &manifest,
                         edk::bytes *debugPayloadOut) {
    if (!spec.isWindows())
        throw std::runtime_error("动态链接仅支持 Windows 目标。");
    LinkStageDirectory stage;
    const bool x64 = spec.is64Bit();
    const bool debug = debugPayloadOut != nullptr;
    const bool isDll = spec.isDllLike();
    const bool isConsole = g.kind == eobjparse::sections::CompileTarget::WindowsConsole;

    const fs::path installRoot = resolveInstallRoot(line);
    const bool portable = !installRoot.empty() && fs::is_regular_file(installRoot / L"portable");
    compileProgramIr(stage.path, g.llvmModule, installRoot, spec, debug, line.verbose);

    const std::span<const unsigned char> bootstrap = x64
        ? (isDll ? std::span<const unsigned char>{embedded::kDynamicBootstrapDllX64}
                 : std::span<const unsigned char>{embedded::kDynamicBootstrapExeX64})
        : (isDll ? std::span<const unsigned char>{embedded::kDynamicBootstrapDllX86}
                 : std::span<const unsigned char>{embedded::kDynamicBootstrapExeX86});
    saveBytes(stage.path / L"dyn_bootstrap.obj", bootstrap);

    const edk::bytes resBytes = BuildAppResourceFile(icon, manifest, {});
    saveBytes(stage.path / L"app.res", {resBytes.data(), resBytes.size()});

    const fs::path relOutput = stageOutputFile(stage.path, spec, line);
    std::map<std::string, std::string> publicExports;
    if (isDll)
        publicExports = writeDllExportsDef(stage.path / L"exports.def", g, spec);

    const auto projectInputs = collectProjectInputs(g, line, spec);

    LinkIni ini;
    fs::path linkerExe;
    std::vector<std::wstring> args;
    std::vector<wchar_t> childEnv;
    const std::vector<wchar_t> *envPtr = nullptr;

    if (x64) {
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        bool freestanding = portable || projectInputs.empty();
        if (!freestanding) {
            bool hasCrt = false;
            childEnv = buildWindowsLinkerEnv(installRoot, {}, lld.exe, {}, stage.path, true, &hasCrt);
            if (!hasCrt)
                freestanding = true;
        }
        if (freestanding)
            childEnv = buildChildEnvironment({{L"LIB", L""}, {L"LIBPATH", L""}, {L"LINK", L""}, {L"_LINK_", L""}});
        envPtr = &childEnv;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {L"dyn_bootstrap.obj", L"program.obj"});
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        if (freestanding) {
            const struct {
                const wchar_t *name;
                std::span<const unsigned char> contents;
            } imports[] = {
                {L"easy_win64_kernel32.lib", embedded::kWin32Kernel32ImportX64},
                {L"easy_win64_user32.lib", embedded::kWin32User32ImportX64},
                {L"easy_win64_msvcrt.lib", embedded::kWin32MsvcrtImportX64},
                {L"easy_win64_ntdll.lib", embedded::kWin32NtdllImportX64},
            };
            for (const auto &[name, contents] : imports) {
                saveBytes(stage.path / name, contents);
                args.emplace_back(name);
            }
            args.push_back(L"/nodefaultlib");
        } else {
            args.insert(args.end(), {
                L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib", L"kernel32.lib", L"user32.lib",
            });
        }
        args.insert(args.end(), {
            L"app.res",
            L"/nologo",
            L"/machine:x64",
            L"/nxcompat:no",
        });
        if (isDll) {
            args.insert(args.end(), {L"/dll", L"/def:exports.def"});
            if (freestanding)
                args.push_back(L"/entry:DllMain");
        } else {
            args.push_back(isConsole ? L"/subsystem:console" : L"/subsystem:windows");
            args.push_back(freestanding ? L"/entry:EasyDynamicExeEntry" : L"/entry:mainCRTStartup");
        }
        args.push_back(L"/out:" + relOutput.wstring());
    } else {
        // Windows x86 动态/调试编译与 x64 一致，统一直接使用 LLD，不读取旧易语言 tools\link.ini。
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        bool freestanding = portable || projectInputs.empty();
        if (!freestanding) {
            bool hasCrt = false;
            childEnv = buildWindowsLinkerEnv(installRoot, {}, linkerExe, {}, stage.path, false, &hasCrt);
            if (!hasCrt)
                freestanding = true;
        }
        if (freestanding) {
            std::map<std::wstring, std::wstring> overrides{
                {L"LIB", L""}, {L"LIBPATH", L""}, {L"LINK", L""}, {L"_LINK_", L""},
            };
            if (!linkerExe.empty() && linkerExe.has_parent_path())
                overrides[L"PATH"] = linkerExe.parent_path().wstring() + L";" + getEnvWide(L"PATH");
            childEnv = buildChildEnvironment(overrides);
        }
        envPtr = &childEnv;

        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            (stage.path / L"dyn_bootstrap.obj").wstring(),
            (stage.path / L"program.obj").wstring(),
        });
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        if (freestanding) {
            const struct {
                const wchar_t *name;
                std::span<const unsigned char> contents;
            } imports[] = {
                {L"easy_win32_kernel32.lib", embedded::kWin32Kernel32ImportX86},
                {L"easy_win32_user32.lib", embedded::kWin32User32ImportX86},
                {L"easy_win32_msvcrt.lib", embedded::kWin32MsvcrtImportX86},
                {L"easy_win32_ntdll.lib", embedded::kWin32NtdllImportX86},
            };
            for (const auto &[name, contents] : imports) {
                saveBytes(stage.path / name, contents);
                args.emplace_back((stage.path / name).wstring());
            }
            args.push_back(L"/nodefaultlib");
        } else {
            args.insert(args.end(), {
                L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib", L"kernel32.lib", L"user32.lib",
            });
        }
        args.insert(args.end(), {
            (stage.path / L"app.res").wstring(),
            L"/nologo",
            L"/machine:I386",
            L"/safeseh:no",
            L"/nxcompat:no",
        });
        if (isDll) {
            args.insert(args.end(), {L"/dll", L"/def:" + (stage.path / L"exports.def").wstring()});
            if (freestanding)
                args.push_back(L"/entry:DllMain@12");
        } else {
            args.push_back(isConsole ? L"/subsystem:console" : L"/subsystem:windows");
            args.push_back(freestanding ? L"/entry:EasyDynamicExeEntry" : L"/entry:mainCRTStartup");
        }
        args.push_back(L"/out:" + (stage.path / relOutput).wstring());
    }

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    if (!x64 && !ini.extraArgs.empty()) {
        cmd += L' ' + expandAndResolveExtraArgs(ini.extraArgs, installRoot);
        if (isConsole && !isDll)
            cmd += L" /SUBSYSTEM:CONSOLE";
    }

    const fs::path logPath = resolveLinkerLogPath(stage.path, ini);
    runProcess(linkerExe, cmd, stage.path, envPtr, logPath,
               line.verbose || ini.showCommandLine,
               line.verbose || ini.showWarning);

    edk::bytes image = finalizeLinkedImage(stage.path / relOutput, publicExports, ini, installRoot);
    if (debugPayloadOut) {
        const auto obj = readFile(stage.path / L"program.obj");
        *debugPayloadOut = BuildLlvmDebugPayload(obj, image, g);
    }
    return image;
}

} // namespace easyc::codegen
