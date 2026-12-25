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
fs::path default_path() {
    return folder(FOLDERID_LocalAppData) / L"Programs" / OE_INSTALL_DIR_W;
}
static bool file(const fs::path &p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}
static constexpr auto uninstall_key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\EasyMaxCore";
static constexpr auto kProgIdEproj  = L"EasyMaxCore.EprojFile";
static constexpr auto kProgIdE      = L"EasyMaxCore.EProject";
static constexpr auto kProgIdEz     = L"EasyMaxCore.EzSource";
static constexpr auto kProgIdFne    = L"EasyMaxCore.FneFile";
static constexpr auto kProgIdEc     = L"EasyMaxCore.EcModule";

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
    wchar_t buf[1024]{};
    DWORD bytes = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &bytes) != ERROR_SUCCESS)
        return false;
    out = buf;
    return true;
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
    if (!old.empty() && old != root && file(old / L"Uninstall.exe")) return false;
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
