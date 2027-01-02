#include "setup_shell_internal.hpp"
#include "../../branding/product.h"

#include <tlhelp32.h>
#include <iterator>

namespace setup_internal {

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR name{};
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &name))) return {};
    fs::path path(name);
    CoTaskMemFree(name);
    return path;
}

bool file_exists(const fs::path &p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

bool dir_exists(const fs::path &p) {
    std::error_code ec;
    return fs::is_directory(p, ec);
}

std::wstring trim_ws(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'\r' || s.front() == L'\n' || s.front() == L'"'))
        s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n' || s.back() == L'"'))
        s.pop_back();
    return s;
}

fs::path clean_dir_path(const std::wstring &raw) {
    const std::wstring s = trim_ws(raw);
    if (s.empty()) return {};
    fs::path p = fs::path(s).lexically_normal();
    if (p.has_relative_path() && p.filename().empty()) p = p.parent_path();
    if (!p.is_absolute() || p == p.root_path()) return {};
    return p;
}

bool reg_put_sz(const std::wstring &subkey, const wchar_t *name, const std::wstring &value) {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return false;
    const LONG rc = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                                   DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

bool reg_read_sz(const std::wstring &subkey, const wchar_t *name, std::wstring &out) {
    wchar_t buf[2048]{};
    DWORD bytes = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &bytes) != ERROR_SUCCESS)
        return false;
    out = buf;
    return true;
}

} // namespace setup_internal

using namespace setup_internal;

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

namespace {

std::wstring read_env_var(const wchar_t *name) {
    wchar_t buf[32768]{};
    const DWORD n = GetEnvironmentVariableW(name, buf, DWORD(std::size(buf)));
    if (n > 0 && n < std::size(buf)) return trim_ws(std::wstring(buf, n));
    DWORD bytes = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Environment", name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                     nullptr, buf, &bytes) == ERROR_SUCCESS) {
        return trim_ws(buf);
    }
    return {};
}

fs::path normalize_easylens_root_candidate(fs::path p) {
    if (p.empty()) return {};
    if (file_exists(p / OE_IDE_EXE_W) || file_exists(p / L"ert-manifest.json") || file_exists(p / L"Uninstall.exe"))
        return p;
    if (p.has_parent_path()) {
        const fs::path parent = p.parent_path();
        if (file_exists(parent / OE_IDE_EXE_W) || file_exists(parent / L"ert-manifest.json")) return parent;
    }
    return p;
}

std::wstring read_changelog_version(const fs::path &dir) {
    const fs::path cl = dir / L"CHANGELOG.md";
    if (!file_exists(cl)) return {};
    HANDLE h = CreateFileW(cl.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    char buf[1024]{};
    DWORD got = 0;
    const BOOL ok = ReadFile(h, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(h);
    if (!ok || got == 0) return {};
    std::string head(buf, got);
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

std::wstring normalize_win_path(std::wstring s) {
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

bool exe_locked(const fs::path &exe) {
    if (!file_exists(exe)) return false;
    auto handle =
        CreateFileW(exe.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                    OPEN_EXISTING, 0, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        return false;
    }
    return GetLastError() == ERROR_SHARING_VIOLATION;
}

} // namespace

bool is_existing_easylens_dir(const fs::path &dir, std::wstring *out_version) {
    if (out_version) out_version->clear();
    if (dir.empty() || !dir_exists(dir)) return false;
    const bool found = file_exists(dir / L"ert-manifest.json") || file_exists(dir / OE_IDE_EXE_W);
    if (!found) return false;
    if (out_version) {
        std::wstring ver = read_changelog_version(dir);
        if (ver.empty()) {
            std::wstring reg_loc, reg_ver;
            if (reg_read_sz(kUninstallKey, L"InstallLocation", reg_loc) &&
                _wcsicmp(clean_dir_path(reg_loc).c_str(), dir.c_str()) == 0 &&
                reg_read_sz(kUninstallKey, L"DisplayVersion", reg_ver)) {
                ver = trim_ws(reg_ver);
            }
        }
        *out_version = std::move(ver);
    }
    return true;
}

ResolvedInstallTarget detect_default_install_target() {
    ResolvedInstallTarget out;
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

    std::wstring reg_loc;
    if (reg_read_sz(kUninstallKey, L"InstallLocation", reg_loc)) {
        const fs::path cand = clean_dir_path(reg_loc);
        if (!cand.empty() && (is_existing_easylens_dir(cand, &out.existing_version) ||
                              (dir_exists(cand) && file_exists(cand / L"Uninstall.exe")))) {
            out.path = cand;
            out.source_hint = L"已安装记录";
            out.existing_install = true;
            if (out.existing_version.empty()) {
                std::wstring rv;
                if (reg_read_sz(kUninstallKey, L"DisplayVersion", rv)) out.existing_version = trim_ws(rv);
            }
            return out;
        }
    }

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

    if (!env_fallback.path.empty())
        return env_fallback;

    out.path = known_folder(FOLDERID_LocalAppData) / L"Programs" / OE_INSTALL_DIR_W;
    out.existing_install = is_existing_easylens_dir(out.path, &out.existing_version);
    if (out.existing_install) out.source_hint = L"默认目录已有安装";
    return out;
}

fs::path default_path() {
    return detect_default_install_target().path;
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
