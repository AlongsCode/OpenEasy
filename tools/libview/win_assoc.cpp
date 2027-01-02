#include "win_assoc.hpp"

#include <edk/lib_package.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#endif

#include <algorithm>
#include <array>
#include <cwctype>

namespace libview {

namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring to_lower_w(std::wstring s) {
    for (wchar_t& ch : s) ch = static_cast<wchar_t>(std::towlower(ch));
    return s;
}

bool reg_set_sz(HKEY root, const wchar_t* subkey, const wchar_t* value_name, const std::wstring& data) {
    HKEY key = nullptr;
    const LONG rc = ::RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (rc != ERROR_SUCCESS) return false;
    const LONG wrc = ::RegSetValueExW(
        key, value_name, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(data.c_str()),
        static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    ::RegCloseKey(key);
    return wrc == ERROR_SUCCESS;
}

bool reg_get_sz(HKEY root, const wchar_t* subkey, const wchar_t* value_name, std::wstring& out) {
    DWORD type = 0;
    DWORD bytes = 0;
    LONG rc = ::RegGetValueW(root, subkey, value_name, RRF_RT_REG_SZ, &type, nullptr, &bytes);
    if (rc != ERROR_SUCCESS || bytes < sizeof(wchar_t)) return false;
    out.assign(bytes / sizeof(wchar_t), L'\0');
    rc = ::RegGetValueW(root, subkey, value_name, RRF_RT_REG_SZ, &type, out.data(), &bytes);
    if (rc != ERROR_SUCCESS) return false;
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return true;
}

constexpr const wchar_t* kProgIdFne   = L"EasyMaxCore.FneFile";
constexpr const wchar_t* kProgIdEc    = L"EasyMaxCore.EcModule";
constexpr const wchar_t* kProgIdEproj = L"EasyMaxCore.EprojFile";
constexpr const wchar_t* kProgIdE     = L"EasyMaxCore.EProject";
constexpr const wchar_t* kProgIdEz    = L"EasyMaxCore.EzSource";

bool register_one_progid(const wchar_t* prog_id,
                         const wchar_t* friendly_name,
                         const std::filesystem::path& exe_path,
                         const std::initializer_list<const wchar_t*>& exts) {
    const std::wstring exe_w = exe_path.native();
    const std::wstring icon_w = L"\"" + exe_w + L"\",0";
    const std::wstring cmd_w = L"\"" + exe_w + L"\" \"%1\"";
    const std::wstring base = std::wstring(L"Software\\Classes\\") + prog_id;

    bool ok = true;
    ok &= reg_set_sz(HKEY_CURRENT_USER, base.c_str(), nullptr, friendly_name);
    ok &= reg_set_sz(HKEY_CURRENT_USER, base.c_str(), L"FriendlyTypeName", friendly_name);
    ok &= reg_set_sz(HKEY_CURRENT_USER, (base + L"\\DefaultIcon").c_str(), nullptr, icon_w);
    ok &= reg_set_sz(HKEY_CURRENT_USER, (base + L"\\shell\\open\\command").c_str(), nullptr, cmd_w);
    for (const wchar_t* ext : exts) {
        const std::wstring ek = std::wstring(L"Software\\Classes\\") + ext;
        ok &= reg_set_sz(HKEY_CURRENT_USER, ek.c_str(), nullptr, prog_id);
        ok &= reg_set_sz(HKEY_CURRENT_USER, (ek + L"\\OpenWithProgids").c_str(), prog_id, L"");
    }
    return ok;
}

void unregister_one_progid(const wchar_t* prog_id,
                           const std::initializer_list<const wchar_t*>& exts) {
    for (const wchar_t* ext : exts) {
        const std::wstring ek = std::wstring(L"Software\\Classes\\") + ext;
        std::wstring cur;
        if (reg_get_sz(HKEY_CURRENT_USER, ek.c_str(), nullptr, cur) &&
            to_lower_w(cur) == to_lower_w(prog_id)) {
            ::RegDeleteTreeW(HKEY_CURRENT_USER, ek.c_str());
        }
    }
    const std::wstring base = std::wstring(L"Software\\Classes\\") + prog_id;
    ::RegDeleteTreeW(HKEY_CURRENT_USER, base.c_str());
}

bool is_ext_bound_to(const wchar_t* ext, const wchar_t* prog_id, const std::filesystem::path& exe_path) {
    const std::wstring ek = std::wstring(L"Software\\Classes\\") + ext;
    std::wstring cur;
    if (!reg_get_sz(HKEY_CURRENT_USER, ek.c_str(), nullptr, cur)) return false;
    if (to_lower_w(cur) != to_lower_w(prog_id)) return false;
    const std::wstring cmd_key = std::wstring(L"Software\\Classes\\") + prog_id + L"\\shell\\open\\command";
    std::wstring cmd;
    if (!reg_get_sz(HKEY_CURRENT_USER, cmd_key.c_str(), nullptr, cmd)) return false;
    const std::wstring expected = L"\"" + exe_path.native() + L"\" \"%1\"";
    return to_lower_w(cmd) == to_lower_w(expected);
}
#endif

} // namespace

std::filesystem::path current_executable_path() {
#ifdef _WIN32
    std::wstring buf(32768, L'\0');
    const DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0 || len >= buf.size()) return {};
    buf.resize(len);
    return std::filesystem::path(buf);
#else
    return {};
#endif
}

bool is_viewer_associated_to_self() {
#ifdef _WIN32
    const auto self_exe = current_executable_path();
    if (self_exe.empty()) return false;
    return is_ext_bound_to(L".fne", kProgIdFne, self_exe) &&
           is_ext_bound_to(L".ec", kProgIdEc, self_exe);
#else
    return false;
#endif
}

bool register_fne_association(std::string* out_error) {
#ifdef _WIN32
    const auto self_exe = current_executable_path();
    if (self_exe.empty()) {
        if (out_error) *out_error = "无法获取 EasyLibView.exe 自身路径";
        return false;
    }
    if (!register_one_progid(kProgIdFne, L"易码灵枢支持库 (.fne/.fnl)", self_exe, {L".fne", L".fnl"})) {
        if (out_error) *out_error = "写入 .fne/.fnl 注册表项失败";
        return false;
    }
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

bool unregister_fne_association(std::string* out_error) {
#ifdef _WIN32
    (void)out_error;
    unregister_one_progid(kProgIdFne, {L".fne", L".fnl"});
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

bool register_ec_association(std::string* out_error) {
#ifdef _WIN32
    const auto self_exe = current_executable_path();
    if (self_exe.empty()) {
        if (out_error) *out_error = "无法获取 EasyLibView.exe 自身路径";
        return false;
    }
    if (!register_one_progid(kProgIdEc, L"易码灵枢易模块 (.ec)", self_exe, {L".ec"})) {
        if (out_error) *out_error = "写入 .ec 注册表项失败";
        return false;
    }
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

bool unregister_ec_association(std::string* out_error) {
#ifdef _WIN32
    (void)out_error;
    unregister_one_progid(kProgIdEc, {L".ec"});
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

bool register_viewer_associations(std::string* out_error) {
    return register_fne_association(out_error) && register_ec_association(out_error);
}

bool unregister_viewer_associations(std::string* out_error) {
    (void)unregister_fne_association(out_error);
    (void)unregister_ec_association(out_error);
    return true;
}

bool register_suite_associations(const std::filesystem::path& install_root, std::string* out_error) {
#ifdef _WIN32
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path ide_exe = install_root / L"EasyLens.exe";
    const fs::path viewer_exe = install_root / L"EasyLibView.exe";

    bool ok = true;
    if (fs::is_regular_file(ide_exe, ec) && !ec) {
        ok &= register_one_progid(kProgIdEproj, L"易镜工程文件 (.eproj)", ide_exe, {L".eproj"});
        ok &= register_one_progid(kProgIdE, L"易码灵枢 / 易语言工程源码 (.e)", ide_exe, {L".e"});
        ok &= register_one_progid(kProgIdEz, L"易码灵枢 Easy 文本源码 (.ez)", ide_exe, {L".ez"});
    }
    if (fs::is_regular_file(viewer_exe, ec) && !ec) {
        ok &= register_one_progid(kProgIdFne, L"易码灵枢支持库 (.fne/.fnl)", viewer_exe, {L".fne", L".fnl"});
        ok &= register_one_progid(kProgIdEc, L"易码灵枢易模块 (.ec)", viewer_exe, {L".ec"});
    }
    if (!ok) {
        if (out_error) *out_error = "写入套件文件关联失败";
        return false;
    }
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    (void)install_root;
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

bool unregister_suite_associations(std::string* out_error) {
#ifdef _WIN32
    (void)out_error;
    unregister_one_progid(kProgIdEproj, {L".eproj"});
    unregister_one_progid(kProgIdE, {L".e"});
    unregister_one_progid(kProgIdEz, {L".ez"});
    unregister_one_progid(kProgIdFne, {L".fne", L".fnl"});
    unregister_one_progid(kProgIdEc, {L".ec"});
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
#else
    if (out_error) *out_error = "仅支持 Windows 文件关联";
    return false;
#endif
}

std::filesystem::path show_open_library_dialog(void* owner_hwnd) {
#ifdef _WIN32
    std::array<wchar_t, 4096> file_buf{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(owner_hwnd);
    ofn.lpstrFilter =
        L"支持库、易模块与动态库 (*.fne;*.fnl;*.ec;*.dll;*.so;*.json)\0*.fne;*.fnl;*.ec;*.dll;*.so;*.json\0"
        L"易语言/易码支持库 (*.fne;*.fnl)\0*.fne;*.fnl\0"
        L"易模块 (*.ec)\0*.ec\0"
        L"动态库 PE/ELF (*.dll;*.so)\0*.dll;*.so\0"
        L"EDK v2 元数据清单 (*.json)\0*.json\0"
        L"所有文件 (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file_buf.data();
    ofn.nMaxFile = static_cast<DWORD>(file_buf.size());
    ofn.lpstrTitle = L"选择要查看的支持库、易模块或 DLL/SO (.fne / .ec / .dll / .so)";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (::GetOpenFileNameW(&ofn)) {
        return std::filesystem::path(file_buf.data());
    }
#endif
    return {};
}

std::filesystem::path show_save_json_dialog(void* owner_hwnd,
                                            const std::string& default_filename_utf8) {
#ifdef _WIN32
    std::array<wchar_t, 4096> file_buf{};
    const std::wstring def_w = utf8_to_wide(default_filename_utf8);
    if (!def_w.empty() && def_w.size() < file_buf.size()) {
        std::copy(def_w.begin(), def_w.end(), file_buf.begin());
    }
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(owner_hwnd);
    ofn.lpstrFilter = L"JSON 清单 (*.json)\0*.json\0所有文件 (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file_buf.data();
    ofn.nMaxFile = static_cast<DWORD>(file_buf.size());
    ofn.lpstrDefExt = L"json";
    ofn.lpstrTitle = L"导出元数据摘要 JSON";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (::GetSaveFileNameW(&ofn)) {
        return std::filesystem::path(file_buf.data());
    }
#endif
    return {};
}

} // namespace libview
