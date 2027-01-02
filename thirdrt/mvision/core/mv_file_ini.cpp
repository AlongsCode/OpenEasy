#include "mvision.hpp"
#include <bcrypt.h>
#include <commdlg.h>
#include <shlobj.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")

namespace mv {

namespace {

std::atomic<int> g_mv_count{0};
std::atomic<int> g_mv_next_id{1};
std::recursive_mutex g_user_cri;

// 加密 INI 辅助：ROOM 解密到临时文件后调用 Win32 INI，写回时重加密
bool load_raw_file(const std::wstring& path, std::vector<std::uint8_t>& out) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hf, &li) || li.QuadPart < 0 || li.QuadPart > 64LL * 1024 * 1024) {
        CloseHandle(hf); return false;
    }
    out.resize(static_cast<std::size_t>(li.QuadPart));
    DWORD rd = 0;
    BOOL ok = (out.empty()) ? TRUE : ::ReadFile(hf, out.data(), static_cast<DWORD>(out.size()), &rd, nullptr);
    CloseHandle(hf);
    return ok != FALSE && rd == out.size();
}

bool save_raw_file(const std::wstring& path, const std::uint8_t* data, std::size_t size) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok = (size == 0) ? TRUE : ::WriteFile(hf, data, static_cast<DWORD>(size), &wr, nullptr);
    CloseHandle(hf);
    return ok != FALSE && wr == size;
}

std::wstring make_temp_ini_from_pwd(const std::wstring& src_path, std::string_view pwd, bool must_exist) {
    wchar_t tmp_dir[MAX_PATH]{}, tmp_file[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp_dir);
    GetTempFileNameW(tmp_dir, L"mvi", 0, tmp_file);
    std::vector<std::uint8_t> raw;
    if (load_raw_file(src_path, raw)) {
        std::size_t off = 0, len = raw.size();
        if (is_encrypted_res(raw.data(), raw.size())) {
            if (!decrypt_res(raw, pwd, off, len)) {
                DeleteFileW(tmp_file);
                return {};
            }
        }
        save_raw_file(tmp_file, raw.data() + off, len);
    } else if (must_exist) {
        DeleteFileW(tmp_file);
        return {};
    }
    return tmp_file;
}

bool flush_temp_ini_to_pwd(const std::wstring& tmp_file, const std::wstring& dst_path, std::string_view pwd) {
    std::vector<std::uint8_t> plain;
    if (!load_raw_file(tmp_file, plain)) return false;
    if (pwd.empty()) return save_raw_file(dst_path, plain.data(), plain.size());
    std::vector<std::uint8_t> enc;
    if (!encrypt_res(plain.data(), plain.size(), pwd, enc)) return false;
    return save_raw_file(dst_path, enc.data(), enc.size());
}

} // namespace

// ==================== 构造、全局配置与屏幕元信息 ====================
MachineVision::MachineVision()
    : id_(g_mv_next_id.fetch_add(1)),
      dicts_(kMaxDicts),
      yolo_models_(kMaxYoloModels) {
    g_mv_count.fetch_add(1);
    wchar_t cur[MAX_PATH * 2]{};
    if (GetCurrentDirectoryW(_countof(cur), cur) > 0) {
        base_path_ = wide_to_utf8(cur);
    }
}

void mv_dec_instance_count() { g_mv_count.fetch_sub(1); }

std::string  MachineVision::Ver() { return "2.0.0-mvision"; }
std::int32_t MachineVision::GetID() { return id_; }
std::int32_t MachineVision::GetDmCount() { return g_mv_count.load(); }

std::int32_t MachineVision::SetPath(std::string_view path) {
    base_path_.assign(path);
    while (!base_path_.empty() && (base_path_.back() == '\\' || base_path_.back() == '/'))
        base_path_.pop_back();
    return 1;
}

std::string MachineVision::GetPath() { return base_path_; }

std::string MachineVision::GetBasePath() {
    HMODULE hm = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&mv_dec_instance_count), &hm);
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(hm, buf, _countof(buf));
    if (n == 0) return {};
    std::wstring p(buf, n);
    auto slash = p.find_last_of(L"\\/");
    if (slash != std::wstring::npos) p.resize(slash + 1);
    return wide_to_utf8(p);
}

std::int32_t MachineVision::SetShowErrorMsg(std::int32_t show) { show_error_msg_ = show ? 1 : 0; return 1; }
std::int32_t MachineVision::GetLastError() { return last_error_; }
std::int32_t MachineVision::SetParam64ToPointer() { return 1; }
std::int32_t MachineVision::ReleaseRef() { return 1; }

std::int32_t MachineVision::Log(std::string_view info) {
    std::wstring msg = str_to_wide(info) + L"\r\n";
    OutputDebugStringW(msg.c_str());
    return 1;
}

std::int32_t MachineVision::SetDisplayInput(std::string_view mode) {
    if (mode.empty()) { display_input_ = "screen"; return 1; }
    if (mode == "screen" || mode.rfind("pic:", 0) == 0 || mode.rfind("mem:", 0) == 0) {
        display_input_.assign(mode);
        return 1;
    }
    return 0;
}

std::int32_t MachineVision::GetScreenWidth() { return GetSystemMetrics(SM_CXSCREEN); }
std::int32_t MachineVision::GetScreenHeight() { return GetSystemMetrics(SM_CYSCREEN); }
std::int32_t MachineVision::GetScreenDepth() {
    HDC dc = GetDC(nullptr);
    int bpp = dc ? GetDeviceCaps(dc, BITSPIXEL) : 32;
    if (dc) ReleaseDC(nullptr, dc);
    return bpp;
}

std::int32_t MachineVision::SetScreen(std::int32_t width, std::int32_t height, std::int32_t depth) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    dm.dmPelsWidth = static_cast<DWORD>(width);
    dm.dmPelsHeight = static_cast<DWORD>(height);
    dm.dmBitsPerPel = static_cast<DWORD>(depth);
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsW(&dm, 0) == DISP_CHANGE_SUCCESSFUL ? 1 : 0;
}

std::int32_t MachineVision::SetAero(std::int32_t /*en*/) { return 1; }

std::int32_t MachineVision::GetDPI() {
    HDC dc = GetDC(nullptr);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return dpi;
}

std::wstring MachineVision::ResolvePath(std::string_view file) const {
    std::wstring wf = str_to_wide(file);
    if (wf.empty()) return {};
    if ((wf.size() >= 2 && wf[1] == L':') || (wf.size() >= 2 && wf[0] == L'\\' && wf[1] == L'\\'))
        return wf;
    if (base_path_.empty()) return wf;
    std::wstring wb = str_to_wide(base_path_);
    if (!wb.empty() && wb.back() != L'\\' && wb.back() != L'/') wb.push_back(L'\\');
    return wb + wf;
}

// ==================== 时间、延时、剪贴板、环境变量与临界区 ====================
std::int32_t MachineVision::GetTime() { return static_cast<std::int32_t>(GetTickCount64() & 0x7FFFFFFFull); }

std::string MachineVision::GetNetTimeByIp(std::string_view /*ip*/) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}
std::string MachineVision::GetNetTime() { return GetNetTimeByIp(""); }
std::string MachineVision::GetNetTimeSafe() { return GetNetTimeByIp(""); }

std::int32_t MachineVision::delay(std::int32_t mis) {
    if (mis > 0) Sleep(static_cast<DWORD>(mis));
    return 1;
}

std::int32_t MachineVision::Delays(std::int32_t min_s, std::int32_t max_s) {
    if (max_s <= min_s) return delay(min_s);
    int d = min_s + (std::rand() % (max_s - min_s + 1));
    return delay(d);
}

std::string MachineVision::GetClipboard() {
    if (!OpenClipboard(nullptr)) return {};
    std::string out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        auto* p = static_cast<const wchar_t*>(GlobalLock(h));
        if (p) { out = wide_to_utf8(p); GlobalUnlock(h); }
    }
    CloseClipboard();
    return out;
}

std::int32_t MachineVision::SetClipboard(std::string_view data) {
    if (!OpenClipboard(nullptr)) return 0;
    EmptyClipboard();
    std::wstring w = str_to_wide(data);
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (!hg) { CloseClipboard(); return 0; }
    auto* dst = static_cast<wchar_t*>(GlobalLock(hg));
    std::memcpy(dst, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(hg);
    SetClipboardData(CF_UNICODETEXT, hg);
    CloseClipboard();
    return 1;
}

std::string MachineVision::GetEnv(std::int32_t index, std::string_view name) {
    auto it = env_store_.find(index);
    if (it == env_store_.end()) return {};
    auto kv = it->second.find(std::string(name));
    return (kv == it->second.end()) ? std::string{} : kv->second;
}

std::int32_t MachineVision::SetEnv(std::int32_t index, std::string_view name, std::string_view value) {
    env_store_[index][std::string(name)] = std::string(value);
    return 1;
}

std::int32_t MachineVision::DelEnv(std::int32_t index, std::string_view name) {
    auto it = env_store_.find(index);
    if (it == env_store_.end()) return 0;
    return it->second.erase(std::string(name)) > 0 ? 1 : 0;
}

std::int32_t MachineVision::InitCri() { return 1; }
std::int32_t MachineVision::EnterCri() { g_user_cri.lock(); return 1; }
std::int32_t MachineVision::LeaveCri() { g_user_cri.unlock(); return 1; }

// ==================== 文件、目录、下载、INI 与哈希 ====================
std::string MachineVision::ReadFile(std::string_view file) {
    std::vector<std::uint8_t> raw;
    if (!load_raw_file(ResolvePath(file), raw)) return {};
    return std::string(reinterpret_cast<const char*>(raw.data()), raw.size());
}

std::string MachineVision::ReadFileData(std::string_view file, std::int32_t start_pos, std::int32_t end_pos) {
    if (start_pos < 0 || end_pos <= start_pos) return {};
    std::vector<std::uint8_t> raw;
    if (!load_raw_file(ResolvePath(file), raw)) return {};
    std::size_t s = std::min<std::size_t>(static_cast<std::size_t>(start_pos), raw.size());
    std::size_t e = std::min<std::size_t>(static_cast<std::size_t>(end_pos), raw.size());
    if (e <= s) return {};
    return bytes_to_hex_upper(raw.data() + s, e - s);
}

std::int32_t MachineVision::WriteFile(std::string_view file, std::string_view content) {
    std::wstring wp = ResolvePath(file);
    HANDLE hf = CreateFileW(wp.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
                            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    DWORD wr = 0;
    BOOL ok = ::WriteFile(hf, content.data(), static_cast<DWORD>(content.size()), &wr, nullptr);
    CloseHandle(hf);
    return ok ? 1 : 0;
}

std::int32_t MachineVision::IsFileExist(std::string_view file) {
    DWORD attr = GetFileAttributesW(ResolvePath(file).c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

std::int32_t MachineVision::IsFolderExist(std::string_view folder) {
    DWORD attr = GetFileAttributesW(ResolvePath(folder).c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

std::int32_t MachineVision::DeleteFile(std::string_view file) { return DeleteFileW(ResolvePath(file).c_str()) ? 1 : 0; }
std::int32_t MachineVision::CopyFile(std::string_view src_file, std::string_view dst_file, std::int32_t over) {
    return CopyFileW(ResolvePath(src_file).c_str(), ResolvePath(dst_file).c_str(), over ? FALSE : TRUE) ? 1 : 0;
}
std::int32_t MachineVision::MoveFile(std::string_view src_file, std::string_view dst_file) {
    return MoveFileExW(ResolvePath(src_file).c_str(), ResolvePath(dst_file).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) ? 1 : 0;
}
std::int32_t MachineVision::CreateFolder(std::string_view folder_name) {
    std::error_code ec;
    auto p = ResolvePath(folder_name);
    return (std::filesystem::create_directories(p, ec) || std::filesystem::is_directory(p, ec)) ? 1 : 0;
}
std::int32_t MachineVision::DeleteFolder(std::string_view folder_name) {
    std::error_code ec;
    std::filesystem::remove_all(ResolvePath(folder_name), ec);
    return ec ? 0 : 1;
}
std::int32_t MachineVision::GetFileLength(std::string_view file) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(ResolvePath(file).c_str(), GetFileExInfoStandard, &fad)) return 0;
    return static_cast<std::int32_t>(fad.nFileSizeLow);
}

std::int32_t MachineVision::EncodeFile(std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return 0;
    std::wstring wp = ResolvePath(file);
    std::vector<std::uint8_t> raw;
    if (!load_raw_file(wp, raw)) return 0;
    if (is_encrypted_res(raw.data(), raw.size())) return 1;
    std::vector<std::uint8_t> enc;
    if (!encrypt_res(raw.data(), raw.size(), pwd, enc)) return 0;
    return save_raw_file(wp, enc.data(), enc.size()) ? 1 : 0;
}

std::int32_t MachineVision::DecodeFile(std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return 0;
    std::wstring wp = ResolvePath(file);
    std::vector<std::uint8_t> raw;
    if (!load_raw_file(wp, raw)) return 0;
    if (!is_encrypted_res(raw.data(), raw.size())) return 1;
    std::size_t off = 0, len = 0;
    if (!decrypt_res(raw, pwd, off, len)) return 0;
    return save_raw_file(wp, raw.data() + off, len) ? 1 : 0;
}

std::string MachineVision::SelectFile() {
    wchar_t buf[MAX_PATH * 4]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFile = buf;
    ofn.nMaxFile = _countof(buf);
    ofn.lpstrFilter = L"All Files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? wide_to_utf8(buf) : std::string{};
}

std::string MachineVision::SelectDirectory() {
    BROWSEINFOW bi{};
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return {};
    wchar_t buf[MAX_PATH * 2]{};
    bool ok = SHGetPathFromIDListW(pidl, buf) != FALSE;
    CoTaskMemFree(pidl);
    return ok ? wide_to_utf8(buf) : std::string{};
}

std::int32_t MachineVision::DownloadFile(std::string_view url, std::string_view save_file, std::int32_t timeout) {
    std::wstring wurl = str_to_wide(url);
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256]{}, path[2048]{};
    uc.lpszHostName = host; uc.dwHostNameLength = _countof(host);
    uc.lpszUrlPath = path; uc.dwUrlPathLength = _countof(path);
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) return -1;

    HINTERNET hs = WinHttpOpen(L"MachineVision/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!hs) return -1;
    if (timeout > 0) {
        int ms = timeout * 1000;
        WinHttpSetTimeouts(hs, ms, ms, ms, ms);
    }
    HINTERNET hc = WinHttpConnect(hs, host, uc.nPort, 0);
    if (!hc) { WinHttpCloseHandle(hs); return -1; }
    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hr = WinHttpOpenRequest(hc, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hr) { WinHttpCloseHandle(hc); WinHttpCloseHandle(hs); return -1; }

    std::int32_t ret = -1;
    if (WinHttpSendRequest(hr, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(hr, nullptr)) {
        HANDLE hf = CreateFileW(ResolvePath(save_file).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            std::vector<std::uint8_t> chunk(16384);
            DWORD avail = 0;
            bool ok = true;
            while (WinHttpQueryDataAvailable(hr, &avail) && avail > 0) {
                if (avail > chunk.size()) chunk.resize(avail);
                DWORD rd = 0, wr = 0;
                if (!WinHttpReadData(hr, chunk.data(), avail, &rd)) { ok = false; break; }
                if (rd == 0) break;
                if (!::WriteFile(hf, chunk.data(), rd, &wr, nullptr) || wr != rd) { ok = false; break; }
            }
            CloseHandle(hf);
            ret = ok ? 1 : -2;
        }
    }
    WinHttpCloseHandle(hr);
    WinHttpCloseHandle(hc);
    WinHttpCloseHandle(hs);
    return ret;
}

std::string MachineVision::ReadIni(std::string_view section, std::string_view key, std::string_view file) {
    wchar_t buf[4096]{};
    DWORD n = GetPrivateProfileStringW(str_to_wide(section).c_str(), str_to_wide(key).c_str(), L"",
                                       buf, _countof(buf), ResolvePath(file).c_str());
    return wide_to_utf8(std::wstring_view(buf, n));
}

std::int32_t MachineVision::WriteIni(std::string_view section, std::string_view key, std::string_view v, std::string_view file) {
    return WritePrivateProfileStringW(str_to_wide(section).c_str(), str_to_wide(key).c_str(),
                                      str_to_wide(v).c_str(), ResolvePath(file).c_str()) ? 1 : 0;
}

std::int32_t MachineVision::DeleteIni(std::string_view section, std::string_view key, std::string_view file) {
    std::wstring wsec = str_to_wide(section);
    std::wstring wpath = ResolvePath(file);
    if (key.empty()) return WritePrivateProfileStringW(wsec.c_str(), nullptr, nullptr, wpath.c_str()) ? 1 : 0;
    return WritePrivateProfileStringW(wsec.c_str(), str_to_wide(key).c_str(), nullptr, wpath.c_str()) ? 1 : 0;
}

std::string MachineVision::EnumIniKey(std::string_view section, std::string_view file) {
    std::vector<wchar_t> buf(16384, 0);
    DWORD n = GetPrivateProfileStringW(str_to_wide(section).c_str(), nullptr, L"",
                                       buf.data(), static_cast<DWORD>(buf.size()), ResolvePath(file).c_str());
    std::string out;
    for (DWORD i = 0; i < n;) {
        std::wstring_view s(buf.data() + i);
        if (s.empty()) break;
        if (!out.empty()) out.push_back('|');
        out += wide_to_utf8(s);
        i += static_cast<DWORD>(s.size()) + 1;
    }
    return out;
}

std::string MachineVision::EnumIniSection(std::string_view file) {
    std::vector<wchar_t> buf(16384, 0);
    DWORD n = GetPrivateProfileSectionNamesW(buf.data(), static_cast<DWORD>(buf.size()), ResolvePath(file).c_str());
    std::string out;
    for (DWORD i = 0; i < n;) {
        std::wstring_view s(buf.data() + i);
        if (s.empty()) break;
        if (!out.empty()) out.push_back('|');
        out += wide_to_utf8(s);
        i += static_cast<DWORD>(s.size()) + 1;
    }
    return out;
}

std::string MachineVision::ReadIniPwd(std::string_view section, std::string_view key, std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return ReadIni(section, key, file);
    std::wstring tmp = make_temp_ini_from_pwd(ResolvePath(file), pwd, true);
    if (tmp.empty()) return {};
    wchar_t buf[4096]{};
    DWORD n = GetPrivateProfileStringW(str_to_wide(section).c_str(), str_to_wide(key).c_str(), L"", buf, _countof(buf), tmp.c_str());
    DeleteFileW(tmp.c_str());
    return wide_to_utf8(std::wstring_view(buf, n));
}

std::int32_t MachineVision::WriteIniPwd(std::string_view section, std::string_view key, std::string_view v, std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return WriteIni(section, key, v, file);
    std::wstring dst = ResolvePath(file);
    std::wstring tmp = make_temp_ini_from_pwd(dst, pwd, false);
    if (tmp.empty()) return 0;
    BOOL ok = WritePrivateProfileStringW(str_to_wide(section).c_str(), str_to_wide(key).c_str(), str_to_wide(v).c_str(), tmp.c_str());
    bool flushed = ok && flush_temp_ini_to_pwd(tmp, dst, pwd);
    DeleteFileW(tmp.c_str());
    return flushed ? 1 : 0;
}

std::int32_t MachineVision::DeleteIniPwd(std::string_view section, std::string_view key, std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return DeleteIni(section, key, file);
    std::wstring dst = ResolvePath(file);
    std::wstring tmp = make_temp_ini_from_pwd(dst, pwd, true);
    if (tmp.empty()) return 0;
    std::wstring wsec = str_to_wide(section);
    BOOL ok = key.empty() ? WritePrivateProfileStringW(wsec.c_str(), nullptr, nullptr, tmp.c_str())
                          : WritePrivateProfileStringW(wsec.c_str(), str_to_wide(key).c_str(), nullptr, tmp.c_str());
    bool flushed = ok && flush_temp_ini_to_pwd(tmp, dst, pwd);
    DeleteFileW(tmp.c_str());
    return flushed ? 1 : 0;
}

std::string MachineVision::EnumIniSectionPwd(std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return EnumIniSection(file);
    std::wstring tmp = make_temp_ini_from_pwd(ResolvePath(file), pwd, true);
    if (tmp.empty()) return {};
    std::string res = EnumIniSection(wide_to_utf8(tmp));
    DeleteFileW(tmp.c_str());
    return res;
}

std::string MachineVision::EnumIniKeyPwd(std::string_view section, std::string_view file, std::string_view pwd) {
    if (pwd.empty()) return EnumIniKey(section, file);
    std::wstring tmp = make_temp_ini_from_pwd(ResolvePath(file), pwd, true);
    if (tmp.empty()) return {};
    std::string res = EnumIniKey(section, wide_to_utf8(tmp));
    DeleteFileW(tmp.c_str());
    return res;
}

std::string MachineVision::Md5(std::string_view str) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) != 0) return {};
    DWORD obj_len = 0, cb = 0;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb, 0);
    std::vector<UCHAR> obj(obj_len);
    UCHAR digest[16]{};
    if (BCryptCreateHash(alg, &hash, obj.data(), obj_len, nullptr, 0, 0) == 0) {
        BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(str.data())), static_cast<ULONG>(str.size()), 0);
        BCryptFinishHash(hash, digest, sizeof(digest), 0);
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    char hex[33]{};
    for (int i = 0; i < 16; ++i) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}

} // namespace mv
