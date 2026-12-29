#include "shell.h"
#include "../../branding/product.h"
#include "release.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>
#include <iterator>

using Microsoft::WRL::ComPtr;

std::string utf8(const std::wstring &s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string result(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), result.data(), n, nullptr, nullptr);
    return result;
}
std::wstring wide(const std::string &s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), result.data(), n);
    return result;
}

fs::path executable() {
    wchar_t file[32768]{};
    GetModuleFileNameW(nullptr, file, DWORD(std::size(file)));
    return file;
}
static fs::path folder(REFKNOWNFOLDERID id) {
    PWSTR name{};
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &name))) return {};
    fs::path path(name);
    CoTaskMemFree(name);
    return path;
}
static bool file(const fs::path &p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}
static bool dir_exists(const fs::path &p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}
static std::wstring trim_ws(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\r' || s.front() == L'\n' || s.front() == L'"'))
        s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n' || s.back() == L'"'))
        s.pop_back();
    return s;
}
static fs::path clean_dir_path(const std::wstring &raw) {
    const std::wstring s = trim_ws(raw);
    if (s.empty()) return {};
    fs::path p = fs::path(s).lexically_normal();
    if (p.has_relative_path() && p.filename().empty()) p = p.parent_path();
    if (!p.is_absolute() || p == p.root_path()) return {};
    return p;
}
static std::wstring read_env_var(const wchar_t *name) {
    wchar_t buf[32768]{};
    const DWORD n = GetEnvironmentVariableW(name, buf, DWORD(std::size(buf)));
    if (n > 0 && n < std::size(buf)) return trim_ws(std::wstring(buf, n));
    // 也兜底读取 HKCU\Environment（防止旧进程未刷新环境块）
    DWORD bytes = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Environment", name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                     nullptr, buf, &bytes) == ERROR_SUCCESS) {
        return trim_ws(buf);
    }
    return {};
}
static fs::path normalize_easylens_root_candidate(fs::path p) {
    if (p.empty()) return {};
    if (file(p / OE_IDE_EXE_W) || file(p / L"ert-manifest.json") || file(p / L"Uninstall.exe")) return p;
    // 若环境变量指向 <root>\easycl 或 <root>\tools，自动向上规整到根目录
    if (p.has_parent_path()) {
        const fs::path parent = p.parent_path();
        if (file(parent / OE_IDE_EXE_W) || file(parent / L"ert-manifest.json")) return parent;
    }
    return p;
}
static std::wstring read_changelog_version(const fs::path &dir) {
    const fs::path cl = dir / L"CHANGELOG.md";
    if (!file(cl)) return {};
    HANDLE h = CreateFileW(cl.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    char buf[1024]{};
    DWORD got = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(h);
    if (!ok || got == 0) return {};
    std::string head(buf, got);
    // 解析首节 "## Beta 0.2.1" / "## 0.2.1"
    const size_t pos = head.find("## ");
    if (pos == std::string::npos) return {};
    const size_t eol = head.find_first_of("\r\n", pos);
    const std::string line = head.substr(pos + 3, eol == std::string::npos ? std::string::npos : eol - (pos + 3));
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] >= '0' && line[i] <= '9') {
            size_t j = i;
            int dots = 0;
            while (j < line.size() && ((line[j] >= '0' && line[j] <= '9') || line[j] == '.')) {
                if (line[j] == '.') ++dots;
                ++j;
            }
            if (dots >= 2) return wide(line.substr(i, j - i));
        }
    }
    return {};
}
static constexpr auto uninstall_key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\EasyMaxCore";
static constexpr auto kProgIdEproj  = L"EasyMaxCore.EprojFile";
static constexpr auto kProgIdE      = L"EasyMaxCore.EProject";
static constexpr auto kProgIdEz     = L"EasyMaxCore.EzSource";
static constexpr auto kProgIdFne    = L"EasyMaxCore.FneFile";
static constexpr auto kProgIdEc     = L"EasyMaxCore.EcModule";
static constexpr auto kEnvHomeName  = L"OPENEASY_HOME";

static bool reg_put_sz(const std::wstring &subkey, const wchar_t *name, const std::wstring &value) {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;
    const LONG rc = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                                   DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

static bool reg_read_sz(const std::wstring &subkey, const wchar_t *name, std::wstring &out) {
    wchar_t buf[2048]{};
    DWORD bytes = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &bytes) != ERROR_SUCCESS)
        return false;
    out = buf;
    return true;
}

static void broadcast_env_changed() {
    DWORD_PTR unused = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 1000, &unused);
}

static void set_user_env_home(const fs::path &root) {
    if (reg_put_sz(L"Environment", kEnvHomeName, root.native())) {
        SetEnvironmentVariableW(kEnvHomeName, root.c_str());
        broadcast_env_changed();
    }
}

static void clear_user_env_home_if_matches(const fs::path &root) {
    std::wstring cur;
    if (!reg_read_sz(L"Environment", kEnvHomeName, cur)) return;
    const fs::path p = clean_dir_path(cur);
    if (p.empty() || _wcsicmp(p.c_str(), root.c_str()) != 0) return;
    HKEY key{};
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, kEnvHomeName);
        RegCloseKey(key);
        broadcast_env_changed();
    }
}

bool is_existing_easylens_dir(const fs::path &dir, std::wstring *out_version) {
    if (out_version) out_version->clear();
    if (dir.empty() || !dir_exists(dir)) return false;
    const bool found = file(dir / L"ert-manifest.json") || file(dir / OE_IDE_EXE_W);
    if (!found) return false;
    if (out_version) {
        std::wstring ver = read_changelog_version(dir);
        if (ver.empty()) {
            std::wstring reg_loc, reg_ver;
            if (reg_read_sz(uninstall_key, L"InstallLocation", reg_loc) &&
                _wcsicmp(clean_dir_path(reg_loc).c_str(), dir.c_str()) == 0 &&
                reg_read_sz(uninstall_key, L"DisplayVersion", reg_ver)) {
                ver = trim_ws(reg_ver);
            }
        }
        *out_version = std::move(ver);
    }
    return true;
}

ResolvedInstallTarget detect_default_install_target() {
    ResolvedInstallTarget out;
    // 1) 优先读取环境变量：OPENEASY_HOME -> EASYCORE_HOME -> EASY_TOOLCHAIN_ROOT
    // 仅当目标目录确为已安装的易镜目录时立即采纳；若旧环境变量指向无效/已删目录，则继续检查注册表与 PATH，
    // 防止残留旧 EASYCORE_HOME 劫持已安装目录的覆盖升级识别。
    struct EnvCand { const wchar_t *var; const wchar_t *label; };
    static constexpr EnvCand kEnvs[] = {
        {L"OPENEASY_HOME",       L"环境变量 OPENEASY_HOME"},
        {L"EASYCORE_HOME",       L"环境变量 EASYCORE_HOME"},
        {L"EASY_TOOLCHAIN_ROOT", L"环境变量 EASY_TOOLCHAIN_ROOT"},
    };
    ResolvedInstallTarget env_fallback;
    for (const auto &e : kEnvs) {
        const fs::path raw = clean_dir_path(read_env_var(e.var));
        if (raw.empty()) continue;
        const fs::path cand = normalize_easylens_root_candidate(raw);
        if (cand.empty()) continue;
        std::wstring ver;
        if (is_existing_easylens_dir(cand, &ver)) {
            out.path = cand;
            out.source_hint = e.label;
            out.existing_install = true;
            out.existing_version = std::move(ver);
            return out;
        }
        if (env_fallback.path.empty() && _wcsicmp(e.var, L"OPENEASY_HOME") == 0) {
            env_fallback.path = cand;
            env_fallback.source_hint = e.label;
            env_fallback.existing_install = false;
        }
    }

    // 2) 其次读取已安装注册表记录（HKCU\...\Uninstall\EasyMaxCore\InstallLocation）
    std::wstring reg_loc;
    if (reg_read_sz(uninstall_key, L"InstallLocation", reg_loc)) {
        const fs::path cand = clean_dir_path(reg_loc);
        if (!cand.empty() && (is_existing_easylens_dir(cand, &out.existing_version) ||
                              (dir_exists(cand) && file(cand / L"Uninstall.exe")))) {
            out.path = cand;
            out.source_hint = L"已安装记录";
            out.existing_install = true;
            if (out.existing_version.empty()) {
                std::wstring rv;
                if (reg_read_sz(uninstall_key, L"DisplayVersion", rv)) out.existing_version = trim_ws(rv);
            }
            return out;
        }
    }

    // 3) 再次扫描 PATH 中已有的 EasyLens.exe / easycl.exe
    const std::wstring path_env = read_env_var(L"PATH");
    size_t pos = 0;
    while (pos < path_env.size()) {
        const size_t sep = path_env.find(L';', pos);
        const std::wstring part = (sep == std::wstring::npos) ? path_env.substr(pos) : path_env.substr(pos, sep - pos);
        const fs::path entry = clean_dir_path(part);
        if (!entry.empty()) {
            const fs::path cand = normalize_easylens_root_candidate(entry);
            if (!cand.empty() && is_existing_easylens_dir(cand, &out.existing_version)) {
                out.path = cand;
                out.source_hint = L"PATH 环境变量";
                out.existing_install = true;
                return out;
            }
        }
        if (sep == std::wstring::npos) break;
        pos = sep + 1;
    }

    // 4) 若注册表与 PATH 均未发现已有安装，且用户显式预设了 OPENEASY_HOME，则采用之
    if (!env_fallback.path.empty())
        return env_fallback;

    // 5) 兜底默认路径（%LOCALAPPDATA%\Programs\EasyMaxCore）
    out.path = folder(FOLDERID_LocalAppData) / L"Programs" / OE_INSTALL_DIR_W;
    out.existing_install = is_existing_easylens_dir(out.path, &out.existing_version);
    if (out.existing_install) out.source_hint = L"默认目录已有安装";
    return out;
}

fs::path default_path() {
    return detect_default_install_target().path;
}

static void register_file_assoc(const wchar_t *prog_id, const wchar_t *friendly, const fs::path &exe,
                                std::initializer_list<const wchar_t *> exts) {
    if (!file(exe)) return;
    const std::wstring exe_w = exe.native();
    const std::wstring base = std::wstring(L"Software\\Classes\\") + prog_id;
    (void)reg_put_sz(base, nullptr, friendly);
    (void)reg_put_sz(base, L"FriendlyTypeName", friendly);
    (void)reg_put_sz(base + L"\\DefaultIcon", nullptr, L"\"" + exe_w + L"\",0");
    (void)reg_put_sz(base + L"\\shell\\open\\command", nullptr, L"\"" + exe_w + L"\" \"%1\"");
    for (const wchar_t *ext : exts) {
        const std::wstring ek = std::wstring(L"Software\\Classes\\") + ext;
        (void)reg_put_sz(ek, nullptr, prog_id);
        (void)reg_put_sz(ek + L"\\OpenWithProgids", prog_id, L"");
    }
}

static void unregister_file_assoc(const wchar_t *prog_id, std::initializer_list<const wchar_t *> exts) {
    for (const wchar_t *ext : exts) {
        const std::wstring ek = std::wstring(L"Software\\Classes\\") + ext;
        std::wstring cur;
        if (reg_read_sz(ek, nullptr, cur) && _wcsicmp(cur.c_str(), prog_id) == 0) {
            RegDeleteTreeW(HKEY_CURRENT_USER, ek.c_str());
        }
    }
    const std::wstring base = std::wstring(L"Software\\Classes\\") + prog_id;
    RegDeleteTreeW(HKEY_CURRENT_USER, base.c_str());
}

static void register_suite_file_associations(const fs::path &root) {
    const fs::path ide = root / OE_IDE_EXE_W;
    const fs::path viewer = root / L"EasyLibView.exe";
    register_file_assoc(kProgIdEproj, L"易镜工程文件 (.eproj)",          ide,    {L".eproj"});
    register_file_assoc(kProgIdE,     L"OpenEasy / 易语言工程源码 (.e)", ide,    {L".e"});
    register_file_assoc(kProgIdEz,    L"OpenEasy 文本源码 (.ez)",        ide,    {L".ez"});
    register_file_assoc(kProgIdFne,   L"OpenEasy 支持库 (.fne/.fnl)",    viewer, {L".fne", L".fnl"});
    register_file_assoc(kProgIdEc,    L"OpenEasy 易模块 (.ec)",          viewer, {L".ec"});
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static void unregister_suite_file_associations() {
    unregister_file_assoc(kProgIdEproj, {L".eproj"});
    unregister_file_assoc(kProgIdE,     {L".e"});
    unregister_file_assoc(kProgIdEz,    {L".ez"});
    unregister_file_assoc(kProgIdFne,   {L".fne", L".fnl"});
    unregister_file_assoc(kProgIdEc,    {L".ec"});
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static bool shortcut_for(const fs::path &root, REFKNOWNFOLDERID id, const wchar_t *link_name,
                         const wchar_t *target_exe, bool erase) {
    auto dir = folder(id);
    if (dir.empty()) return false;
    auto path = dir / (std::wstring(link_name) + L".lnk");
    auto target = root / target_exe;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> persist;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&persist)))
        return false;
    if (file(path)) {
        wchar_t existing[MAX_PATH]{};
        if (FAILED(persist->Load(path.c_str(), STGM_READ)) ||
            FAILED(link->GetPath(existing, MAX_PATH, nullptr, SLGP_RAWPATH)) || _wcsicmp(existing, target.c_str()))
            return false;
        return !erase || DeleteFileW(path.c_str());
    }
    if (erase || !file(target)) return true;
    return SUCCEEDED(link->SetPath(target.c_str())) && SUCCEEDED(link->SetWorkingDirectory(root.c_str())) &&
           SUCCEEDED(persist->Save(path.c_str(), TRUE));
}

static bool shortcut(const fs::path &root, REFKNOWNFOLDERID id, bool erase) {
    return shortcut_for(root, id, OE_IDE_W, OE_IDE_EXE_W, erase);
}
static fs::path registered() {
    wchar_t value[32768]{};
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, uninstall_key, L"InstallLocation", RRF_RT_REG_SZ, nullptr, value,
                     &bytes) != ERROR_SUCCESS)
        return {};
    return value;
}
bool register_install(const fs::path &root) {
    auto old = registered();
    if (!old.empty() && _wcsicmp(old.c_str(), root.c_str()) != 0 && file(old / L"Uninstall.exe")) return false;
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, uninstall_key, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;
    bool ok = true;
    auto put = [&](const wchar_t *name, const std::wstring &value) {
        ok &= RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                             DWORD((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    put(L"DisplayName", OE_PRODUCT_W);
    put(L"DisplayVersion", OE_WIDE_LITERAL(OE_VERSION));
    put(L"Publisher", OE_SUITE_W);
    put(L"InstallLocation", root.native());
    put(L"DisplayIcon", (root / OE_IDE_EXE_W).native());
    put(L"UninstallString", L"\"" + (root / L"Uninstall.exe").native() + L"\"");
    const DWORD kib = DWORD(installed_size / 1024);
    RegSetValueExW(key, L"EstimatedSize", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&kib), sizeof(kib));
    RegCloseKey(key);
    set_user_env_home(root);
    register_suite_file_associations(root);
    return ok;
}
bool create_shortcuts(const fs::path &root, bool desktop, bool start) {
    bool ok = true;
    if (desktop) ok &= shortcut(root, FOLDERID_Desktop, false);
    if (start) {
        ok &= shortcut(root, FOLDERID_Programs, false);
        (void)shortcut_for(root, FOLDERID_Programs, L"支持库与模块检查器 (EasyLibView)", L"EasyLibView.exe", false);
    }
    return ok;
}
void unregister_install(const fs::path &root) {
    clear_user_env_home_if_matches(root);
    if (_wcsicmp(root.c_str(), registered().c_str()) != 0) return;
    shortcut(root, FOLDERID_Desktop, true);
    shortcut(root, FOLDERID_Programs, true);
    (void)shortcut_for(root, FOLDERID_Programs, L"支持库与模块检查器 (EasyLibView)", L"EasyLibView.exe", true);
    unregister_suite_file_associations();
    RegDeleteKeyW(HKEY_CURRENT_USER, uninstall_key);
}
void launch(const fs::path &app, const wchar_t *args) {
    if (INT_PTR(ShellExecuteW(nullptr, L"open", app.c_str(), args, app.parent_path().c_str(),
                              SW_SHOWNORMAL)) <= 32)
        MessageBoxW(nullptr, (L"无法打开 " + app.native() + L"\n请检查安装目录是否完整。").c_str(),
                    OE_PRODUCT_W, MB_ICONWARNING);
}
static std::wstring normalize_win_path(std::wstring s) {
    if (s.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        s = L"\\\\" + s.substr(8);
    } else if (s.rfind(L"\\\\?\\", 0) == 0) {
        s.erase(0, 4);
    }
    for (auto &ch : s) {
        if (ch == L'/') ch = L'\\';
    }
    return s;
}
static bool exe_locked(const fs::path &exe) {
    if (!file(exe)) return false;
    auto handle =
        CreateFileW(exe.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                    OPEN_EXISTING, 0, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        return false;
    }
    // A read-only executable returns ERROR_ACCESS_DENIED even when not running;
    // only treat an actual sharing violation as an active process lock.
    return GetLastError() == ERROR_SHARING_VIOLATION;
}
bool running(const fs::path &root) {
    std::error_code ec;
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) return false;
    static constexpr const wchar_t *kExecutables[] = {
        OE_IDE_EXE_W,
        L"EasyLibView.exe",
        L"easy_fne_host.exe",
        L"easy_fne_host32.exe",
        L"easy_fne_host64.exe",
        L"easy_migrate.exe",
        L"easycl\\easycl.exe",
        L"easycl\\sdkprobe.exe",
        L"easycl\\sdkprobe64.exe",
        L"tools\\easy_toolchain.exe",
        L"tools\\easy_android.exe",
        L"tools\\java-edk\\easy_java_edk.exe",
    };
    for (const wchar_t *rel : kExecutables) {
        if (exe_locked(root / rel)) return true;
    }
    fs::path resolved = fs::weakly_canonical(root, ec);
    if (ec || resolved.empty()) resolved = fs::absolute(root, ec).lexically_normal();
    std::wstring prefix = normalize_win_path(resolved.native());
    if (prefix.empty()) return false;
    if (prefix.back() != L'\\') prefix.push_back(L'\\');
    const std::wstring uninstaller = prefix + L"Uninstall.exe";
    const DWORD self_pid = GetCurrentProcessId();
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool active = false;
    if (Process32FirstW(snapshot, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self_pid) continue;
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (!proc) continue;
            wchar_t buf[32768]{};
            DWORD len = DWORD(std::size(buf));
            const bool got = QueryFullProcessImageNameW(proc, 0, buf, &len) != 0;
            CloseHandle(proc);
            if (!got) continue;
            std::wstring img = normalize_win_path(std::wstring(buf, len));
            if (img.size() > prefix.size() && _wcsnicmp(img.c_str(), prefix.c_str(), prefix.size()) == 0 &&
                _wcsicmp(img.c_str(), uninstaller.c_str()) != 0) {
                active = true;
                break;
            }
        } while (Process32NextW(snapshot, &pe));
    }
    CloseHandle(snapshot);
    return active;
}
// Execute the small uninstaller from TEMP so the installed copy can be removed.
int launch_remover(const fs::path &root) {
    auto prompt =
        L"卸载以下目录中的" OE_IDE_W L"？\n\n" + root.native() + L"\n\n保留已修改的文件和自行添加的项目。";
    if (MessageBoxW(nullptr, prompt.c_str(), L"卸载" OE_IDE_W, MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) !=
        IDOK)
        return 0;
    auto temp = fs::temp_directory_path();
    auto helper = temp / (L"EasyMaxCore-uninstall-" + std::to_wstring(GetCurrentProcessId()) + L".exe");
    auto args = L"--remove \"" + root.native() + L"\"";
    if (CopyFileW(executable().c_str(), helper.c_str(), TRUE) &&
        INT_PTR(ShellExecuteW(nullptr, L"open", helper.c_str(), args.c_str(), temp.c_str(), SW_SHOWNORMAL)) >
            32)
        return 0;
    MessageBoxW(nullptr, L"无法启动卸载程序。", OE_PRODUCT_W, MB_ICONERROR);
    return 1;
}
