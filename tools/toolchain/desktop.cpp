#include "manager.h"

#if __has_include(<edk/lib_package.hpp>)
#include <edk/lib_package.hpp>
#else
#include "../../edk/include/edk/lib_package.hpp"
#endif

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <fstream>
#include <memory>

namespace tc {
namespace {

bool file(const fs::path &p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec);
}

bool contains(const fs::path &dir, std::initializer_list<const wchar_t *> names) {
    return !dir.empty() && std::ranges::all_of(names, [&](auto name) { return file(dir / name); });
}

std::vector<fs::path> dirs(const fs::path &parent) {
    std::error_code ec;
    std::vector<fs::path> result;
    for (fs::directory_iterator i(parent, ec), end; !ec && i != end; i.increment(ec))
        if (i->is_directory(ec)) result.push_back(i->path());
    return result;
}

fs::path env(const wchar_t *name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return {};
    std::wstring s(n, 0);
    DWORD copied = GetEnvironmentVariableW(name, s.data(), n);
    if (copied >= n) return {};
    s.resize(copied);
    return s;
}

fs::path program_files_x86() {
    PWSTR p = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX86, 0, nullptr, &p))) return {};
    fs::path dir(p);
    CoTaskMemFree(p);
    return dir;
}

// 与 EasyCL 一样查询已注册的 VS 实例，支持自定义安装目录和预览版。
fs::path vswhere(const wchar_t *query) {
    const auto base = program_files_x86();
    const auto exe = base / L"Microsoft Visual Studio/Installer/vswhere.exe";
    if (base.empty() || !file(exe)) return {};
    std::wstring line = L"\"" + exe.native() + L"\" -latest -utf8 -property installationPath " + query;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE input{}, output{};
    // -latest 只返回一条路径。先等待再取管道内容，避免检测工具挂起时阻塞读取。
    if (!CreatePipe(&input, &output, &sa, 128 * 1024)) return {};
    using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
    Handle reader(input, CloseHandle), writer(output, CloseHandle);
    if (!SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0)) return {};
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = output;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                        exe.parent_path().c_str(), &si, &pi))
        return {};
    Handle child(pi.hProcess, CloseHandle);
    CloseHandle(pi.hThread);
    writer.reset();
    DWORD exit = 0, n = 0;
    if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0 || !GetExitCodeProcess(pi.hProcess, &exit) ||
        exit != 0 || !PeekNamedPipe(input, nullptr, 0, nullptr, &n, nullptr) || !n)
        return {};
    std::string path(n, 0);
    if (!ReadFile(input, path.data(), n, &n, nullptr)) return {};
    path.resize(n);
    return wide(path.substr(0, path.find_first_of("\r\n")));
}

fs::path msvc_root() {
    const auto valid = [](const fs::path &p) {
        return contains(p, {L"lib/x86/libcmt.lib", L"lib/x64/libcmt.lib", L"lib/x86/libvcruntime.lib",
                            L"lib/x64/libvcruntime.lib"});
    };
    if (auto p = env(L"VCToolsInstallDir"); valid(p)) return p;
    auto vs = vswhere(L"-prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64");
    if (vs.empty()) return {};
    std::ifstream version_file(vs / L"VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt");
    std::string version;
    if (!(version_file >> version)) return {};
    auto tools = vs / L"VC/Tools/MSVC" / version;
    return valid(tools) ? tools : fs::path{};
}

fs::path sdk_lib() {
    std::vector<fs::path> roots{env(L"WindowsSdkDir")};
    for (auto view : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
        wchar_t path[MAX_PATH]{};
        DWORD size = sizeof(path);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots",
                         L"KitsRoot10", RRF_RT_REG_SZ | view, nullptr, path, &size) == ERROR_SUCCESS)
            roots.emplace_back(path);
    }
    if (auto base = program_files_x86(); !base.empty()) roots.push_back(base / L"Windows Kits/10");
    for (const auto &root : roots) {
        if (root.empty()) continue;
        fs::path best;
        for (auto &version : dirs(root / L"Lib"))
            if (version.filename() > best.filename() &&
                contains(version, {L"um/x86/kernel32.lib", L"um/x64/kernel32.lib", L"ucrt/x86/libucrt.lib",
                                   L"ucrt/x64/libucrt.lib"}))
                best = version;
        if (!best.empty()) return best;
    }
    return {};
}

fs::path from_path(const wchar_t *name) {
    auto path = env(L"PATH");
    std::wstring s(32768, 0);
    if (path.empty()) return {};
    DWORD n = SearchPathW(path.c_str(), name, nullptr, DWORD(s.size()), s.data(), nullptr);
    return n && n < s.size() ? fs::path(s.substr(0, n)) : fs::path{};
}

// 保持与 easycl/src/codegen/driver/static_link.cpp 的优先级一致。尤其是
// ld.lld 从实际选中的 clang 旁边查找，不能拿另一份 VS 中的链接器充数。
fs::path clang_path(const fs::path &root, const wchar_t *name) {
    const auto bundled = root / L"tools/llvm/bin" / name;
    if (file(root / L"portable") && file(bundled)) return bundled;
    auto override_path = env(L"EASYCORE_CLANG");
    if (!override_path.empty()) {
        if (file(override_path)) {
            if (_wcsicmp(override_path.filename().c_str(), L"clang.exe") == 0)
                override_path.replace_filename(name);
            if (file(override_path)) return override_path;
        } else if (file(override_path / name))
            return override_path / name;
    }
    for (auto sub : {L"easycl", L"easycl/llvm/bin", L"llvm/bin", L"tools/llvm/bin"})
        if (auto p = root / sub / name; file(p)) return p;
    if (auto p = from_path(name); !p.empty()) return p;
    for (auto pf : {env(L"ProgramFiles"), program_files_x86()}) {
        if (pf.empty()) continue;
        if (file(pf / L"LLVM/bin" / name)) return pf / L"LLVM/bin" / name;
        for (auto &year : dirs(pf / L"Microsoft Visual Studio"))
            for (auto &edition : dirs(year))
                for (auto sub : {L"VC/Tools/Llvm/x64/bin", L"VC/Tools/Llvm/bin"})
                    if (auto p = edition / sub / name; file(p)) return p;
    }
    return {};
}

void scan_llvm(const fs::path &root, std::vector<Component> &out) {
    auto clang = clang_path(root, L"clang.exe");
    const auto has_any_in_dir = [](const fs::path &dir, std::initializer_list<const wchar_t *> names) {
        if (dir.empty()) return false;
        for (const wchar_t *name : names)
            if (file(dir / name)) return true;
        return false;
    };
    const auto linker = [&](const wchar_t *variable, std::initializer_list<const wchar_t *> names,
                            bool check_tools_linker) {
        if (file(root / L"portable") && has_any_in_dir(root / L"tools/llvm/bin", names))
            return true;
        if (const auto override_path = env(variable); !override_path.empty()) {
            if (file(override_path) || has_any_in_dir(override_path, names))
                return true;
        }
        if (!clang.empty() && has_any_in_dir(clang.parent_path(), names))
            return true;
        if (has_any_in_dir(root / L"tools/llvm/bin", names) || has_any_in_dir(root / L"llvm/bin", names))
            return true;
        if (check_tools_linker && has_any_in_dir(root / L"tools/linker", names))
            return true;
        for (const wchar_t *name : names)
            if (!from_path(name).empty()) return true;
        return false;
    };
    const bool win = !clang.empty() &&
                     linker(L"EASYCORE_LLD_LINK", {L"lld-link.exe", L"lld.exe"}, true);
    const bool linux = !clang.empty() &&
                       linker(L"EASYCORE_LLD", {L"ld.lld.exe", L"lld.exe"}, false);
    const unsigned ready = (win ? unsigned(Windows) : 0u) | (linux ? unsigned(Linux) : 0u);
    const unsigned missing = (Windows | Linux) & ~ready;
    if (ready)
        out.push_back({missing ? L"llvm-found" : L"llvm", L"LLVM · Clang / LLD", clang.parent_path().wstring(),
                       ready, true});
    if (missing)
        out.push_back({L"llvm", L"LLVM · Clang / LLD",
                       L"Win 动态与 Linux 编译仅需 Clang + LLD（放 tools\\llvm\\bin 或安装 LLVM）",
                       missing, false});
}

fs::path find_git_executable(const fs::path &root) {
    const auto portable_git = root / L"tools/git/cmd/git.exe";
    if (file(root / L"portable") && file(portable_git)) return portable_git;
    if (auto p = from_path(L"git.exe"); !p.empty()) return p;
    if (file(portable_git)) return portable_git;
    const auto local_app = env(L"LOCALAPPDATA");
    for (const fs::path &cand : {
             env(L"ProgramFiles") / L"Git/cmd/git.exe",
             program_files_x86() / L"Git/cmd/git.exe",
             local_app.empty() ? fs::path{} : (local_app / L"Programs/Git/cmd/git.exe"),
         }) {
        if (!cand.empty() && file(cand)) return cand;
    }
    return {};
}

void scan_git(const fs::path &root, std::vector<Component> &out) {
    const auto git = find_git_executable(root);
    if (!git.empty()) {
        out.push_back({L"git", L"Git 版本控制", git.wstring(), Git, true});
    } else {
        out.push_back({L"git", L"Git 版本控制 (MinGit)",
                       L"按需下载官方 MinGit 2.56.1 便携版（~50 MiB，解压至 tools\\git，不污染 PATH）",
                       Git, false, true});
    }
}

void install_mingit_portable(const Context &ctx) {
    wchar_t system[MAX_PATH]{};
    const DWORD len = GetSystemDirectoryW(system, MAX_PATH);
    if (!len || len >= MAX_PATH || !file(fs::path(system) / L"tar.exe"))
        throw std::runtime_error("需要 Windows 自带的 tar.exe 来解压 MinGit 便携包");

    const fs::path home = ctx.root / L"tools/git";
    if (file(home / L"cmd/git.exe")) return;

    const fs::path zip = ctx.temp / L"MinGit-2.56.1.2-64-bit.zip";
    download(ctx,
             L"https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/MinGit-2.56.1.2-64-bit.zip",
             zip, L"e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28");
    if (ctx.cancelled && ctx.cancelled()) return;

    const fs::path parent = home.parent_path();
    fs::create_directories(parent);
    const fs::path staging = parent / (L".openeasy-git-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(staging, ec);
    if (!fs::create_directory(staging))
        throw std::runtime_error("临时解压目录被占用，请重试");

    try {
        ctx.log(L"正在解压 MinGit 便携版到 " + home.wstring());
        if (ctx.progress) ctx.progress(-1.0f);
        if (run_hidden(fs::path(system) / L"tar.exe", {L"-xf", zip.wstring(), L"-C", staging.wstring()},
                       ctx.cancelled) != 0 ||
            !file(staging / L"cmd/git.exe")) {
            throw std::runtime_error("MinGit 便携包解压失败或缺少 cmd\\git.exe");
        }
        if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消安装。");
        if (fs::exists(home, ec)) fs::remove_all(home, ec);
        fs::rename(staging, home);
    } catch (...) {
        fs::remove_all(staging, ec);
        fs::remove(zip, ec);
        throw;
    }
    fs::remove(zip, ec);
    if (ctx.progress) ctx.progress(1.0f);
    ctx.log(L"已安装便携版 Git: " + (home / L"cmd/git.exe").wstring());
}

} // namespace

void scan_desktop(const fs::path &root, std::vector<Component> &out) {
    const auto vc = msvc_root(), sdk = sdk_lib();
    const bool local_vc = local_msvc_ready(root);
    const bool local_sdk = local_winsdk_ready(root);
    const bool has_msvc = !vc.empty() || local_vc;
    const bool has_sdk = !sdk.empty() || local_sdk;
    std::wstring desc;
    if (!has_msvc || !has_sdk)
        desc = L"仅静态编译需要，自动从微软官方精简下载 .lib（~300 MiB，免装 VS）";
    else if (local_vc && local_sdk)
        desc = (root / L"tools/sdk/lib").wstring();
    else if (!vc.empty() && !sdk.empty())
        desc = L"MSVC " + vc.filename().wstring() + L" · SDK " + sdk.filename().wstring();
    else if (local_vc)
        desc = (root / L"tools/sdk/lib").wstring() + L" · SDK " + sdk.filename().wstring();
    else
        desc = L"MSVC " + vc.filename().wstring() + L" · " + (root / L"tools/sdk/lib").wstring();
    out.push_back({L"msvc", L"MSVC / Windows SDK", desc, Windows, has_msvc && has_sdk});
    scan_llvm(root, out);
    const auto linux = edk::pkg::find_sysroot_dir(root, "linux-x64-glibc");
    const bool has_ert_static = !edk::pkg::find_static_lib(root, "ert", "linux-x64-glibc", false).empty();
    const bool glibc = has_ert_static &&
                       contains(linux, {L"libc.so", L"libc.so.6", L"Scrt1.o", L"crti.o",
                                        L"crtbeginS.o", L"crtendS.o", L"crtn.o", L"libgcc.a", L"libgcc_s.so"});
    out.push_back({L"glibc", L"Linux x64 · glibc 2.28",
                   glibc ? L"随易镜安装" : L"缺少随包链接文件，请重新安装易镜", Linux, glibc,
                   false});
    scan_git(root, out);
}

void install_desktop(const Context &ctx, const Component &item) {
    if (item.ready || !item.installable) return;
    fs::path installer;
    std::vector<std::wstring> args;
    if (item.id == L"msvc") {
        const bool needMsvc = msvc_root().empty() && !local_msvc_ready(ctx.root);
        const bool needSdk = sdk_lib().empty() && !local_winsdk_ready(ctx.root);
        if (!needMsvc && !needSdk) return;
        install_msvc_sdk(ctx, needMsvc, needSdk, false);
        return;
    } else if (item.id == L"git") {
        install_mingit_portable(ctx);
        return;
    } else if (item.id == L"llvm") {
        installer = ctx.temp / L"LLVM-21.1.8-win64.exe";
        download(ctx,
                 L"https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/LLVM-21.1.8-win64.exe",
                 installer, L"7a5386c26497db1691f320121e5b113364dd0274b98e55f15f4dbc00c0450113");
    } else
        throw std::runtime_error("未知的桌面工具");

    if (ctx.cancelled && ctx.cancelled()) return;
    ctx.log(L"请在安装程序中确认 " + item.name);
    const auto result = run(installer, args, true);
    std::error_code ec;
    fs::remove(installer, ec);
    if (result == ERROR_SUCCESS_REBOOT_REQUIRED)
        ctx.log(L"安装程序提示需要重启，请重启后重新检测");
    else if (result != ERROR_SUCCESS)
        throw std::runtime_error(utf8(item.name) + " 安装未完成，退出码 " + std::to_string(result));
}

} // namespace tc
