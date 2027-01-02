#include "driver/static_link_internal.hpp"
#include "../../../../tools/toolchain/desktop_paths.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/text.hpp"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <cwctype>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace easyc::codegen::link_detail {
namespace {
namespace fs = std::filesystem;
using text::Utf8ToWide;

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

} // namespace

LinkStageDirectory::LinkStageDirectory() {
    GUID guid{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 40))
        throw std::runtime_error("cannot allocate linker staging directory");
    path = fs::temp_directory_path() / (std::wstring(L"easycl-") + name);
    if (!fs::create_directory(path))
        throw std::runtime_error("cannot create linker staging directory");
}

LinkStageDirectory::~LinkStageDirectory() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
}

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

fs::path currentExecutableDir() {
    wchar_t selfPath[32768] = {};
    const DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, static_cast<DWORD>(std::size(selfPath)));
    if (selfLen > 0 && selfLen < std::size(selfPath))
        return fs::path(selfPath).parent_path();
    return {};
}

fs::path resolveClangExecutable(const fs::path &installRoot) {
    const auto probe = openeasy::desktop_paths::find_clang(installRoot, currentExecutableDir());
    if (!probe.exe.empty())
        return probe.exe;
    std::string msg = "找不到兼容的 clang.exe（需要 LLVM 15+）：请随附到 tools/llvm/bin、加入 PATH，或设置 OPENEASY_CLANG。";
    if (!probe.skipped.empty())
        msg += " 已跳过旧版：" + text::WideToUtf8(probe.skipped.front());
    throw std::runtime_error(msg);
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

} // namespace easyc::codegen::link_detail
