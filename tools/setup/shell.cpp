#include "setup_shell_internal.hpp"
#include "../../branding/product.h"
#include "release.h"

#include <shobjidl.h>
#include <wrl/client.h>
#include <initializer_list>
#include <iterator>

using Microsoft::WRL::ComPtr;
using namespace setup_internal;

namespace {

constexpr auto kProgIdEproj = L"EasyMaxCore.EprojFile";
constexpr auto kProgIdE     = L"EasyMaxCore.EProject";
constexpr auto kProgIdEz    = L"EasyMaxCore.EzSource";
constexpr auto kProgIdFne   = L"EasyMaxCore.FneFile";
constexpr auto kProgIdEc    = L"EasyMaxCore.EcModule";

void broadcast_env_changed() {
    DWORD_PTR unused = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 1000, &unused);
}

void set_user_env_home(const fs::path &root) {
    if (reg_put_sz(L"Environment", kEnvHomeName, root.native())) {
        SetEnvironmentVariableW(kEnvHomeName, root.c_str());
        broadcast_env_changed();
    }
}

void clear_user_env_home_if_matches(const fs::path &root) {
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

void register_file_assoc(const wchar_t *prog_id, const wchar_t *friendly, const fs::path &exe,
                         std::initializer_list<const wchar_t *> exts) {
    if (!file_exists(exe)) return;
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

void unregister_file_assoc(const wchar_t *prog_id, std::initializer_list<const wchar_t *> exts) {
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

void register_suite_file_associations(const fs::path &root) {
    const fs::path ide = root / OE_IDE_EXE_W;
    const fs::path viewer = root / L"EasyLibView.exe";
    register_file_assoc(kProgIdEproj, L"易镜工程文件 (.eproj)",          ide,    {L".eproj"});
    register_file_assoc(kProgIdE,     L"OpenEasy / 易语言工程源码 (.e)", ide,    {L".e"});
    register_file_assoc(kProgIdEz,    L"OpenEasy 文本源码 (.ez)",        ide,    {L".ez"});
    register_file_assoc(kProgIdFne,   L"OpenEasy 支持库 (.fne/.fnl)",    viewer, {L".fne", L".fnl"});
    register_file_assoc(kProgIdEc,    L"OpenEasy 易模块 (.ec)",          viewer, {L".ec"});
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

void unregister_suite_file_associations() {
    unregister_file_assoc(kProgIdEproj, {L".eproj"});
    unregister_file_assoc(kProgIdE,     {L".e"});
    unregister_file_assoc(kProgIdEz,    {L".ez"});
    unregister_file_assoc(kProgIdFne,   {L".fne", L".fnl"});
    unregister_file_assoc(kProgIdEc,    {L".ec"});
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

bool shortcut_for(const fs::path &root, REFKNOWNFOLDERID id, const wchar_t *link_name,
                  const wchar_t *target_exe, bool erase) {
    auto dir = known_folder(id);
    if (dir.empty()) return false;
    auto path = dir / (std::wstring(link_name) + L".lnk");
    auto target = root / target_exe;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> persist;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&persist)))
        return false;
    if (file_exists(path)) {
        wchar_t existing[MAX_PATH]{};
        if (FAILED(persist->Load(path.c_str(), STGM_READ)) ||
            FAILED(link->GetPath(existing, MAX_PATH, nullptr, SLGP_RAWPATH)) || _wcsicmp(existing, target.c_str()))
            return false;
        return !erase || DeleteFileW(path.c_str());
    }
    if (erase || !file_exists(target)) return true;
    return SUCCEEDED(link->SetPath(target.c_str())) && SUCCEEDED(link->SetWorkingDirectory(root.c_str())) &&
           SUCCEEDED(persist->Save(path.c_str(), TRUE));
}

bool shortcut(const fs::path &root, REFKNOWNFOLDERID id, bool erase) {
    return shortcut_for(root, id, OE_IDE_W, OE_IDE_EXE_W, erase);
}

fs::path registered_install_location() {
    wchar_t value[32768]{};
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr, value,
                     &bytes) != ERROR_SUCCESS)
        return {};
    return value;
}

} // namespace

bool register_install(const fs::path &root) {
    auto old = registered_install_location();
    if (!old.empty() && _wcsicmp(old.c_str(), root.c_str()) != 0 && file_exists(old / L"Uninstall.exe")) return false;
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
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
    if (_wcsicmp(root.c_str(), registered_install_location().c_str()) != 0) return;
    shortcut(root, FOLDERID_Desktop, true);
    shortcut(root, FOLDERID_Programs, true);
    (void)shortcut_for(root, FOLDERID_Programs, L"支持库与模块检查器 (EasyLibView)", L"EasyLibView.exe", true);
    unregister_suite_file_associations();
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
}

void launch(const fs::path &app, const wchar_t *args) {
    if (INT_PTR(ShellExecuteW(nullptr, L"open", app.c_str(), args, app.parent_path().c_str(),
                              SW_SHOWNORMAL)) <= 32)
        MessageBoxW(nullptr, (L"无法打开 " + app.native() + L"\n请检查安装目录是否完整。").c_str(),
                    OE_PRODUCT_W, MB_ICONWARNING);
}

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
