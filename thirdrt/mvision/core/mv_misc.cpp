#include "mvision.hpp"
#include <bcrypt.h>
#include <commdlg.h>
#include <intrin.h>
#include <iphlpapi.h>
#include <mmsystem.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "winmm.lib")

namespace mv {

namespace {

static std::atomic<int> g_mv_count{0};
static std::atomic<int> g_mv_next_id{1};
static std::recursive_mutex g_user_cri;

static inline HWND hwnd_from_i32(std::int32_t h) noexcept {
    return reinterpret_cast<HWND>(static_cast<std::intptr_t>(h));
}

static DWORD resolve_pid(std::int32_t hwnd_or_pid, bool as_pid) {
    if (as_pid) return static_cast<DWORD>(hwnd_or_pid);
    HWND h = hwnd_from_i32(hwnd_or_pid);
    DWORD pid = 0;
    if (IsWindow(h)) GetWindowThreadProcessId(h, &pid);
    else pid = static_cast<DWORD>(hwnd_or_pid);
    return pid;
}

static std::uintptr_t get_module_base_size(DWORD pid, std::wstring_view mod_name, DWORD* out_size = nullptr) {
    if (out_size) *out_size = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    std::uintptr_t base = 0;
    std::wstring target(mod_name);
    if (Module32FirstW(snap, &me)) {
        do {
            if (target.empty() || _wcsicmp(me.szModule, target.c_str()) == 0) {
                base = reinterpret_cast<std::uintptr_t>(me.modBaseAddr);
                if (out_size) *out_size = me.modBaseSize;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return base;
}

static bool resolve_ce_addr(HANDLE hproc, DWORD pid, std::string_view expr, std::uintptr_t& out_addr) {
    std::string s;
    for (char c : expr) if (c != ' ' && c != '\t') s.push_back(c);
    if (s.empty()) return false;

    std::size_t pos = 0;
    auto parse_atom = [&](auto& self_fn) -> std::pair<bool, std::uintptr_t> {
        if (pos < s.size() && s[pos] == '[') {
            ++pos;
            auto inner = self_fn(self_fn);
            if (!inner.first || pos >= s.size() || s[pos] != ']') return {false, 0};
            ++pos;
            std::uintptr_t ptr_val = 0;
            SIZE_T rd = 0;
            if (!ReadProcessMemory(hproc, reinterpret_cast<LPCVOID>(inner.second), &ptr_val, sizeof(ptr_val), &rd) || rd != sizeof(ptr_val))
                return {false, 0};
            return {true, ptr_val};
        }
        std::size_t start = pos;
        while (pos < s.size() && s[pos] != '+' && s[pos] != '-' && s[pos] != ']') ++pos;
        std::string tok = s.substr(start, pos - start);
        if (tok.empty()) return {false, 0};
        bool is_hex = true;
        std::size_t h0 = (tok.size() > 2 && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) ? 2 : 0;
        if (h0 == tok.size()) is_hex = false;
        for (std::size_t i = h0; i < tok.size(); ++i) {
            if (!isxdigit(static_cast<unsigned char>(tok[i]))) { is_hex = false; break; }
        }
        if (is_hex) {
            return {true, static_cast<std::uintptr_t>(std::strtoull(tok.c_str() + h0, nullptr, 16))};
        }
        std::uintptr_t base = get_module_base_size(pid, str_to_wide(tok));
        return {base != 0, base};
    };

    auto parse_expr = [&](auto& self_fn) -> std::pair<bool, std::uintptr_t> {
        auto lhs = parse_atom(self_fn);
        if (!lhs.first) return {false, 0};
        std::uintptr_t acc = lhs.second;
        while (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) {
            char op = s[pos++];
            auto rhs = parse_atom(self_fn);
            if (!rhs.first) return {false, 0};
            if (op == '+') acc += rhs.second;
            else acc -= rhs.second;
        }
        return {true, acc};
    };

    auto res = parse_expr(parse_expr);
    if (!res.first) return false;
    out_addr = res.second;
    return true;
}

static bool read_mem_raw(std::int32_t hwnd, bool as_pid, std::uintptr_t addr, void* buf, std::size_t len) {
    DWORD pid = resolve_pid(hwnd, as_pid);
    if (pid == 0) return false;
    HANDLE hp = ::OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return false;
    SIZE_T rd = 0;
    BOOL ok = ReadProcessMemory(hp, reinterpret_cast<LPCVOID>(addr), buf, len, &rd);
    CloseHandle(hp);
    return ok != FALSE && rd == len;
}

static bool read_mem_expr(std::int32_t hwnd, bool as_pid, std::string_view expr, void* buf, std::size_t len) {
    DWORD pid = resolve_pid(hwnd, as_pid);
    if (pid == 0) return false;
    HANDLE hp = ::OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return false;
    std::uintptr_t addr = 0;
    bool ok = resolve_ce_addr(hp, pid, expr, addr);
    if (ok) {
        SIZE_T rd = 0;
        ok = ReadProcessMemory(hp, reinterpret_cast<LPCVOID>(addr), buf, len, &rd) != FALSE && rd == len;
    }
    CloseHandle(hp);
    return ok;
}

static std::string bytes_to_hex_lower(const std::uint8_t* p, std::size_t n) {
    std::string out;
    out.reserve(n * 3);
    char b[4];
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) out.push_back(' ');
        std::snprintf(b, sizeof(b), "%02x", p[i]);
        out += b;
    }
    return out;
}

static std::string bytes_to_hex_upper(const std::uint8_t* p, std::size_t n) {
    std::string out;
    out.reserve(n * 3);
    char b[4];
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) out.push_back(' ');
        std::snprintf(b, sizeof(b), "%02X", p[i]);
        out += b;
    }
    return out;
}

// 逆向自 sub_10058C40 + sub_10074310：坐标串解析与格式化
struct PosEntry {
    std::string raw;
    int x = 0;
    int y = 0;
};

static std::vector<std::string> split_char(std::string_view s, char sep) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t p = s.find(sep, pos);
        std::string_view tok = (p == std::string_view::npos) ? s.substr(pos) : s.substr(pos, p - pos);
        if (!tok.empty()) out.emplace_back(tok);
        if (p == std::string_view::npos) break;
        pos = p + 1;
    }
    return out;
}

static std::vector<PosEntry> parse_pos_list(std::string_view all_pos, int type) {
    std::vector<PosEntry> entries;
    if (all_pos.empty()) return entries;
    if (type == 1) {
        auto halves = split_char(all_pos, '|');
        if (halves.size() != 2) return entries;
        auto xs = split_char(halves[0], ',');
        auto ys = split_char(halves[1], ',');
        if (xs.size() != ys.size()) return entries;
        for (std::size_t i = 0; i < xs.size(); ++i) {
            int x = std::atoi(xs[i].c_str());
            int y = std::atoi(ys[i].c_str());
            char buf[64];
            std::snprintf(buf, sizeof(buf), "0,%d,%d", x, y);
            entries.push_back({buf, x, y});
        }
        return entries;
    }
    auto items = split_char(all_pos, '|');
    for (const auto& item : items) {
        PosEntry pe;
        pe.raw = item;
        int dummy = 0;
        char prefix[1024]{};
        if (type == 0) {
            std::sscanf(item.c_str(), "%d,%d,%d", &dummy, &pe.x, &pe.y);
        } else if (type == 2) {
            std::sscanf(item.c_str(), "%1023[^$]$%d$%d", prefix, &pe.x, &pe.y);
        } else if (type == 3) {
            std::sscanf(item.c_str(), "%1023[^,],%d,%d", prefix, &pe.x, &pe.y);
        }
        entries.push_back(std::move(pe));
    }
    return entries;
}

static std::string format_pos_list(const std::vector<PosEntry>& entries, int type) {
    if (entries.empty()) return {};
    if (type == 1) {
        std::string xs, ys;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (i > 0) { xs.push_back(','); ys.push_back(','); }
            xs += std::to_string(entries[i].x);
            ys += std::to_string(entries[i].y);
        }
        return xs + "|" + ys;
    }
    std::string out;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (i > 0) out.push_back('|');
        out += entries[i].raw;
    }
    return out;
}

static bool parse_addr_range(std::string_view range, std::uintptr_t& out_start, std::uintptr_t& out_end) {
    auto dash = range.find('-');
    if (dash == std::string_view::npos) return false;
    std::string s0(range.substr(0, dash));
    std::string s1(range.substr(dash + 1));
    out_start = static_cast<std::uintptr_t>(std::strtoull(s0.c_str(), nullptr, 16));
    out_end = static_cast<std::uintptr_t>(std::strtoull(s1.c_str(), nullptr, 16));
    return out_end > out_start;
}

static bool parse_hex_pattern(std::string_view data, std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& mask) {
    bytes.clear(); mask.clear();
    std::size_t i = 0;
    while (i < data.size()) {
        while (i < data.size() && (data[i] == ' ' || data[i] == '\t')) ++i;
        if (i >= data.size()) break;
        if (i + 1 >= data.size()) return false;
        char c0 = data[i], c1 = data[i + 1];
        i += 2;
        if (c0 == '?' && c1 == '?') {
            bytes.push_back(0); mask.push_back(0);
        } else {
            char tmp[3] = {c0, c1, 0};
            unsigned v = 0;
            if (std::sscanf(tmp, "%x", &v) != 1) return false;
            bytes.push_back(static_cast<std::uint8_t>(v));
            mask.push_back(1);
        }
    }
    return !bytes.empty();
}

static std::string scan_process_memory(std::int32_t hwnd, bool as_pid, std::string_view addr_range,
                                       int step, int mode,
                                       const std::function<bool(const std::uint8_t*, std::size_t)>& matcher,
                                       std::size_t match_len, const std::string& result_file) {
    std::uintptr_t start = 0, end = 0;
    if (!parse_addr_range(addr_range, start, end) || match_len == 0) return {};
    DWORD pid = resolve_pid(hwnd, as_pid);
    if (pid == 0) return {};
    HANDLE hp = ::OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return {};

    int st = std::max(1, step);
    std::string out;
    int hit_count = 0;
    constexpr int kMaxHits = 2000;
    std::uintptr_t cur = start;
    MEMORY_BASIC_INFORMATION mbi{};
    std::vector<std::uint8_t> buf;

    while (cur < end && hit_count < kMaxHits && ::VirtualQueryEx(hp, reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        std::uintptr_t reg_base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        std::uintptr_t reg_end = reg_base + mbi.RegionSize;
        if (reg_end <= cur) break;

        bool readable = (mbi.State == MEM_COMMIT) &&
                        !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        if (readable && mode != 0) {
            if ((mode & 1) && !(mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) readable = false;
            if ((mode & 2) && !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) readable = false;
        }

        if (readable) {
            std::uintptr_t scan_beg = std::max(cur, reg_base);
            std::uintptr_t scan_end = std::min(end, reg_end);
            std::size_t chunk_sz = static_cast<std::size_t>(scan_end - scan_beg);
            constexpr std::size_t kMaxChunk = 4 * 1024 * 1024;
            std::size_t off = 0;
            while (off < chunk_sz && hit_count < kMaxHits) {
                std::size_t to_read = std::min(kMaxChunk, chunk_sz - off);
                buf.resize(to_read);
                SIZE_T rd = 0;
                if (ReadProcessMemory(hp, reinterpret_cast<LPCVOID>(scan_beg + off), buf.data(), to_read, &rd) && rd >= match_len) {
                    for (std::size_t i = 0; i + match_len <= rd && hit_count < kMaxHits; i += static_cast<std::size_t>(st)) {
                        if (matcher(buf.data() + i, match_len)) {
                            char abuf[32];
                            std::snprintf(abuf, sizeof(abuf), "%llX", static_cast<unsigned long long>(scan_beg + off + i));
                            if (!out.empty()) out.push_back('|');
                            out += abuf;
                            ++hit_count;
                        }
                    }
                }
                if (to_read <= match_len) break;
                off += to_read - (match_len - 1);
            }
        }
        cur = reg_end;
    }
    CloseHandle(hp);

    if (!result_file.empty() && !out.empty()) {
        std::wstring wf = str_to_wide(result_file);
        HANDLE hf = CreateFileW(wf.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            ::WriteFile(hf, out.data(), static_cast<DWORD>(out.size()), &wr, nullptr);
            CloseHandle(hf);
        }
    }
    return out;
}

// 加密 INI 辅助：ROOM 解密到临时文件后调用 Win32 INI，写回时重加密
static bool load_raw_file(const std::wstring& path, std::vector<std::uint8_t>& out) {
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

static bool save_raw_file(const std::wstring& path, const std::uint8_t* data, std::size_t size) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok = (size == 0) ? TRUE : ::WriteFile(hf, data, static_cast<DWORD>(size), &wr, nullptr);
    CloseHandle(hf);
    return ok != FALSE && wr == size;
}

static std::wstring make_temp_ini_from_pwd(const std::wstring& src_path, std::string_view pwd, bool must_exist) {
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

static bool flush_temp_ini_to_pwd(const std::wstring& tmp_file, const std::wstring& dst_path, std::string_view pwd) {
    std::vector<std::uint8_t> plain;
    if (!load_raw_file(tmp_file, plain)) return false;
    if (pwd.empty()) return save_raw_file(dst_path, plain.data(), plain.size());
    std::vector<std::uint8_t> enc;
    if (!encrypt_res(plain.data(), plain.size(), pwd, enc)) return false;
    return save_raw_file(dst_path, enc.data(), enc.size());
}

} // namespace

// ---- Constructor & Meta ----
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

// ==================== Result / Pos / Data / String Helpers ====================
std::int32_t MachineVision::GetResultCount(std::string_view str) {
    if (str.empty()) return 0;
    auto bar = str.find('|');
    if (bar == std::string_view::npos) return 0;
    std::string_view xs = str.substr(0, bar);
    if (xs.empty()) return 0;
    int cnt = 1;
    for (char c : xs) if (c == ',') ++cnt;
    return cnt;
}

std::int32_t MachineVision::GetResultPos(std::string_view str, std::int32_t index, std::int32_t& x, std::int32_t& y) {
    x = -1; y = -1;
    if (str.empty() || index < 0) return 0;
    auto bar = str.find('|');
    if (bar == std::string_view::npos) return 0;
    auto xs = split_char(str.substr(0, bar), ',');
    auto ys = split_char(str.substr(bar + 1), ',');
    if (static_cast<std::size_t>(index) >= xs.size() || static_cast<std::size_t>(index) >= ys.size()) return 0;
    x = std::atoi(xs[index].c_str());
    y = std::atoi(ys[index].c_str());
    return 1;
}

std::int32_t MachineVision::StrStr(std::string_view s, std::string_view str) {
    if (str.empty()) return 1;
    return (s.find(str) != std::string_view::npos) ? 1 : 0;
}

std::string MachineVision::ExcludePos(std::string_view all_pos, std::int32_t type,
                                      std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    auto entries = parse_pos_list(all_pos, type);
    std::vector<PosEntry> kept;
    for (auto& e : entries) {
        if (e.x < x1 || e.x >= x2 || e.y < y1 || e.y >= y2) {
            kept.push_back(std::move(e));
        }
    }
    return format_pos_list(kept, type);
}

std::string MachineVision::SortPosDistance(std::string_view all_pos, std::int32_t type, std::int32_t x, std::int32_t y) {
    auto entries = parse_pos_list(all_pos, type);
    std::vector<PosEntry> sorted;
    sorted.reserve(entries.size());
    while (!entries.empty()) {
        int best_dist = 0x7FFFFFFF;
        std::size_t best_idx = 0;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            int d = 0;
            if (x == 0xFFFF && y == 0) d = entries[i].x;
            else if (x == 0 && y == 0xFFFF) d = entries[i].y;
            else {
                double dx = static_cast<double>(entries[i].x - x);
                double dy = static_cast<double>(entries[i].y - y);
                d = static_cast<int>(std::sqrt(dx * dx + dy * dy));
            }
            if (d < best_dist) {
                best_dist = d;
                best_idx = i;
            }
        }
        sorted.push_back(std::move(entries[best_idx]));
        entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(best_idx));
    }
    return format_pos_list(sorted, type);
}

std::string MachineVision::FindNearestPos(std::string_view all_pos, std::int32_t type, std::int32_t x, std::int32_t y) {
    std::string sorted = SortPosDistance(all_pos, type, x, y);
    auto entries = parse_pos_list(sorted, type);
    if (entries.empty()) return {};
    if (type == 1) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%d,%d", entries[0].x, entries[0].y);
        return buf;
    }
    return entries[0].raw;
}

std::string MachineVision::IntToData(std::int64_t int_value, std::int32_t type) {
    std::uint8_t buf[8]{};
    std::size_t n = 4;
    if (type == 0) { std::int32_t v = static_cast<std::int32_t>(int_value); std::memcpy(buf, &v, 4); n = 4; }
    else if (type == 1) { std::int16_t v = static_cast<std::int16_t>(int_value); std::memcpy(buf, &v, 2); n = 2; }
    else if (type == 2) { buf[0] = static_cast<std::uint8_t>(int_value & 0xFF); n = 1; }
    else if (type == 3) { std::memcpy(buf, &int_value, 8); n = 8; }
    else return {};
    return bytes_to_hex_lower(buf, n);
}

std::string MachineVision::FloatToData(float float_value) {
    std::uint8_t buf[4]{};
    std::memcpy(buf, &float_value, 4);
    return bytes_to_hex_lower(buf, 4);
}

std::string MachineVision::DoubleToData(double double_value) {
    std::uint8_t buf[8]{};
    std::memcpy(buf, &double_value, 8);
    return bytes_to_hex_lower(buf, 8);
}

std::string MachineVision::StringToData(std::string_view string_value, std::int32_t type) {
    if (string_value.empty()) return {};
    if (type == 1) {
        std::wstring w = str_to_wide(string_value);
        return bytes_to_hex_lower(reinterpret_cast<const std::uint8_t*>(w.data()), w.size() * 2);
    }
    if (type == 2) {
        return bytes_to_hex_lower(reinterpret_cast<const std::uint8_t*>(string_value.data()), string_value.size());
    }
    std::string gbk = is_valid_utf8(string_value) ? utf8_to_gbk(string_value) : std::string(string_value);
    return bytes_to_hex_lower(reinterpret_cast<const std::uint8_t*>(gbk.data()), gbk.size());
}

std::int32_t MachineVision::Int64ToInt32(std::int64_t v) { return static_cast<std::int32_t>(v); }

std::string MachineVision::Hex32(std::int32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%X", static_cast<std::uint32_t>(v));
    return buf;
}

std::string MachineVision::Hex64(std::int64_t v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%llX", static_cast<unsigned long long>(v));
    return buf;
}

// ==================== Time / Delay / Clipboard / Env / Cri ====================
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

// ==================== File / Folder / INI / Crypto ====================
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

// ==================== System, Shell, Audio, Process ====================
std::int32_t MachineVision::RunApp(std::string_view path, std::int32_t mode) {
    std::wstring wp = str_to_wide(path);
    HINSTANCE r = ShellExecuteW(nullptr, L"open", wp.c_str(), nullptr, nullptr, mode == 0 ? SW_SHOWNORMAL : SW_HIDE);
    return reinterpret_cast<std::uintptr_t>(r) > 32 ? 1 : 0;
}

std::string MachineVision::ExecuteCmd(std::string_view cmd, std::string_view current_dir, std::int32_t time_out) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rpipe = nullptr, wpipe = nullptr;
    if (!CreatePipe(&rpipe, &wpipe, &sa, 0)) return {};
    SetHandleInformation(rpipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wpipe;
    si.hStdError = wpipe;

    std::wstring cmdline = L"cmd.exe /C " + str_to_wide(cmd);
    std::wstring cwd = current_dir.empty() ? L"" : str_to_wide(current_dir);
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(wpipe);
    if (!ok) { CloseHandle(rpipe); return {}; }

    std::string out;
    DWORD wait_ms = (time_out > 0) ? static_cast<DWORD>(time_out) : 10000u;
    ULONGLONG t0 = GetTickCount64();
    char buf[4096];
    while (true) {
        DWORD avail = 0;
        if (PeekNamedPipe(rpipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD rd = 0;
            if (::ReadFile(rpipe, buf, std::min<DWORD>(avail, sizeof(buf)), &rd, nullptr) && rd > 0) {
                out.append(buf, rd);
            }
        } else {
            if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) {
                while (PeekNamedPipe(rpipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    DWORD rd = 0;
                    if (!::ReadFile(rpipe, buf, std::min<DWORD>(avail, sizeof(buf)), &rd, nullptr) || rd == 0) break;
                    out.append(buf, rd);
                }
                break;
            }
            if (GetTickCount64() - t0 >= wait_ms) {
                ::TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
    }
    CloseHandle(rpipe);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return is_valid_utf8(out) ? out : gbk_to_utf8(out);
}

std::int32_t MachineVision::Beep(std::int32_t fre, std::int32_t delay_ms) {
    return ::Beep(static_cast<DWORD>(std::clamp(fre, 37, 32767)), static_cast<DWORD>(std::max(1, delay_ms))) ? 1 : 0;
}

std::int32_t MachineVision::Play(std::string_view file) {
    std::wstring wp = ResolvePath(file);
    int id = next_play_id_++;
    std::wstring alias = L"mvplay_" + std::to_wstring(id);
    std::wstring open_cmd = L"open \"" + wp + L"\" alias " + alias;
    if (mciSendStringW(open_cmd.c_str(), nullptr, 0, nullptr) != 0) return 0;
    std::wstring play_cmd = L"play " + alias;
    if (mciSendStringW(play_cmd.c_str(), nullptr, 0, nullptr) != 0) {
        mciSendStringW((L"close " + alias).c_str(), nullptr, 0, nullptr);
        return 0;
    }
    play_aliases_[id] = alias;
    return id;
}

std::int32_t MachineVision::Stop(std::int32_t id) {
    auto it = play_aliases_.find(id);
    if (it == play_aliases_.end()) return 0;
    mciSendStringW((L"stop " + it->second).c_str(), nullptr, 0, nullptr);
    mciSendStringW((L"close " + it->second).c_str(), nullptr, 0, nullptr);
    play_aliases_.erase(it);
    return 1;
}

std::string MachineVision::GetDir(std::int32_t type) {
    wchar_t buf[MAX_PATH * 2]{};
    switch (type) {
        case 0: GetCurrentDirectoryW(_countof(buf), buf); return wide_to_utf8(buf);
        case 1: GetSystemDirectoryW(buf, _countof(buf)); return wide_to_utf8(buf);
        case 2: GetWindowsDirectoryW(buf, _countof(buf)); return wide_to_utf8(buf);
        case 3: GetTempPathW(_countof(buf), buf); return wide_to_utf8(buf);
        case 4: {
            DWORD n = GetModuleFileNameW(nullptr, buf, _countof(buf));
            std::wstring s(buf, n);
            auto sl = s.find_last_of(L"\\/");
            if (sl != std::wstring::npos) s.resize(sl);
            return wide_to_utf8(s);
        }
        default: return {};
    }
}

std::int32_t MachineVision::GetOsBuildNumber() {
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    if (fn) {
        RTL_OSVERSIONINFOW vi{};
        vi.dwOSVersionInfoSize = sizeof(vi);
        if (fn(&vi) == 0) return static_cast<std::int32_t>(vi.dwBuildNumber);
    }
    return 0;
}

std::int32_t MachineVision::GetOsType() {
    int build = GetOsBuildNumber();
    if (build >= 22000) return 7; // Windows 11
    if (build >= 10240) return 6; // Windows 10
    if (build >= 9200)  return 5; // Windows 8/8.1
    if (build >= 7600)  return 3; // Windows 7
    return 6;
}

std::int32_t MachineVision::Is64Bit() {
#if defined(_WIN64)
    return 1;
#else
    BOOL wow = FALSE;
    return (IsWow64Process(GetCurrentProcess(), &wow) && wow) ? 1 : 0;
#endif
}

std::int32_t MachineVision::GetCpuType() {
    int info[4]{};
    __cpuid(info, 0);
    char vendor[13]{};
    std::memcpy(vendor + 0, &info[1], 4);
    std::memcpy(vendor + 4, &info[3], 4);
    std::memcpy(vendor + 8, &info[2], 4);
    if (std::strcmp(vendor, "GenuineIntel") == 0) return 0;
    if (std::strcmp(vendor, "AuthenticAMD") == 0) return 1;
    return 2;
}

std::int32_t MachineVision::GetCpuUsage() {
    FILETIME i1{}, k1{}, u1{}, i2{}, k2{}, u2{};
    if (!GetSystemTimes(&i1, &k1, &u1)) return 0;
    Sleep(100);
    if (!GetSystemTimes(&i2, &k2, &u2)) return 0;
    auto to64 = [](FILETIME f) { return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    std::uint64_t idle = to64(i2) - to64(i1);
    std::uint64_t total = (to64(k2) - to64(k1)) + (to64(u2) - to64(u1));
    if (total == 0) return 0;
    return static_cast<std::int32_t>(std::clamp<std::uint64_t>((total - idle) * 100 / total, 0, 100));
}

std::int32_t MachineVision::GetMemoryUsage() {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    return GlobalMemoryStatusEx(&ms) ? static_cast<std::int32_t>(ms.dwMemoryLoad) : 0;
}

std::int32_t MachineVision::IsSurrpotVt() {
    int info[4]{};
    __cpuid(info, 1);
    if (info[2] & (1 << 5)) return 1; // Intel VMX
    __cpuid(info, static_cast<int>(0x80000001u));
    if (info[2] & (1 << 2)) return 1; // AMD SVM
    return 0;
}

std::string MachineVision::GetDiskSerial(std::int32_t /*index*/) {
    DWORD serial = 0;
    if (!GetVolumeInformationW(L"C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) return {};
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", serial);
    return buf;
}
std::string MachineVision::GetDiskModel(std::int32_t /*index*/) { return "WindowsDisk"; }
std::string MachineVision::GetDiskReversion(std::int32_t /*index*/) { return "1.0"; }

std::string MachineVision::GetMac() {
    ULONG sz = 0;
    GetAdaptersInfo(nullptr, &sz);
    if (sz == 0) return {};
    std::vector<std::uint8_t> buf(sz);
    auto* info = reinterpret_cast<PIP_ADAPTER_INFO>(buf.data());
    if (GetAdaptersInfo(info, &sz) != ERROR_SUCCESS) return {};
    for (auto* p = info; p; p = p->Next) {
        if (p->AddressLength == 6) {
            char mac[32];
            std::snprintf(mac, sizeof(mac), "%02x-%02x-%02x-%02x-%02x-%02x",
                          p->Address[0], p->Address[1], p->Address[2], p->Address[3], p->Address[4], p->Address[5]);
            return mac;
        }
    }
    return {};
}

std::int32_t MachineVision::GetLocale() { return static_cast<std::int32_t>(GetUserDefaultLCID()); }
std::int32_t MachineVision::SetLocale() { return SetThreadLocale(MAKELCID(MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), SORT_DEFAULT)) ? 1 : 0; }

std::string MachineVision::GetSystemInfo(std::string_view type, std::int32_t /*method*/) {
    if (type == "disk") return GetDiskSerial(0);
    if (type == "mac") return GetMac();
    if (type == "cpu") return GetCpuType() == 0 ? "GenuineIntel" : "AuthenticAMD";
    wchar_t name[256]{};
    DWORD n = _countof(name);
    if (GetComputerNameW(name, &n)) return wide_to_utf8(std::wstring_view(name, n));
    return {};
}

std::int32_t MachineVision::CheckUAC() {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", 0, KEY_READ, &hk) != ERROR_SUCCESS)
        return 0;
    DWORD val = 0, sz = sizeof(val);
    LONG r = RegQueryValueExW(hk, L"EnableLUA", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz);
    RegCloseKey(hk);
    return (r == ERROR_SUCCESS && val != 0) ? 1 : 0;
}

std::int32_t MachineVision::CheckFontSmooth() {
    BOOL smooth = FALSE;
    return (SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &smooth, 0) && smooth) ? 1 : 0;
}
std::int32_t MachineVision::EnableFontSmooth() {
    return SystemParametersInfoW(SPI_SETFONTSMOOTHING, TRUE, nullptr, SPIF_SENDCHANGE) ? 1 : 0;
}
std::int32_t MachineVision::DisableFontSmooth() {
    return SystemParametersInfoW(SPI_SETFONTSMOOTHING, FALSE, nullptr, SPIF_SENDCHANGE) ? 1 : 0;
}
std::int32_t MachineVision::DisableScreenSave() {
    return SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, FALSE, nullptr, SPIF_SENDCHANGE) ? 1 : 0;
}
std::int32_t MachineVision::DisablePowerSave() {
    return SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) != 0 ? 1 : 0;
}
std::int32_t MachineVision::DisableCloseDisplayAndSleep() {
    return SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) != 0 ? 1 : 0;
}
std::int32_t MachineVision::ExitOs(std::int32_t /*type*/) {
    // 安全空操作，不触发关机或重启
    return 0;
}

std::string MachineVision::EnumProcess(std::string_view name) {
    std::wstring target = str_to_wide(name);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    std::string out;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (target.empty() || _wcsicmp(pe.szExeFile, target.c_str()) == 0) {
                if (!out.empty()) out.push_back(',');
                out += std::to_string(pe.th32ProcessID);
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return out;
}

std::string MachineVision::GetProcessInfo(std::int32_t pid) {
    HANDLE hp = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, static_cast<DWORD>(pid));
    if (!hp) hp = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!hp) return {};
    wchar_t path[MAX_PATH * 2]{};
    DWORD sz = _countof(path);
    std::string pstr;
    if (QueryFullProcessImageNameW(hp, 0, path, &sz)) pstr = wide_to_utf8(std::wstring_view(path, sz));
    PROCESS_MEMORY_COUNTERS pmc{};
    std::size_t mem_kb = 0;
    if (GetProcessMemoryInfo(hp, &pmc, sizeof(pmc))) mem_kb = pmc.WorkingSetSize / 1024;
    CloseHandle(hp);
    auto slash = pstr.find_last_of("\\/");
    std::string pname = (slash == std::string::npos) ? pstr : pstr.substr(slash + 1);
    return pname + "|" + pstr + "|0|" + std::to_string(mem_kb);
}

std::string MachineVision::GetCommandLine(std::int32_t hwnd) {
    DWORD pid = resolve_pid(hwnd, mem_hwnd_as_pid_);
    if (pid == GetCurrentProcessId()) return wide_to_utf8(GetCommandLineW());
    return {};
}

std::int64_t MachineVision::GetModuleBaseAddr(std::int32_t hwnd, std::string_view module_name) {
    DWORD pid = resolve_pid(hwnd, mem_hwnd_as_pid_);
    if (!pid) return 0;
    return static_cast<std::int64_t>(get_module_base_size(pid, str_to_wide(module_name)));
}

std::int32_t MachineVision::GetModuleSize(std::int32_t hwnd, std::string_view module_name) {
    DWORD pid = resolve_pid(hwnd, mem_hwnd_as_pid_);
    if (!pid) return 0;
    DWORD sz = 0;
    get_module_base_size(pid, str_to_wide(module_name), &sz);
    return static_cast<std::int32_t>(sz);
}

std::int32_t MachineVision::OpenProcess(std::int32_t pid) {
    HANDLE hp = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, static_cast<DWORD>(pid));
    return static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(hp));
}

std::int32_t MachineVision::TerminateProcess(std::int32_t pid) {
    HANDLE hp = ::OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!hp) return 0;
    BOOL ok = ::TerminateProcess(hp, 0);
    CloseHandle(hp);
    return ok ? 1 : 0;
}

std::int32_t MachineVision::TerminateProcessTree(std::int32_t pid) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ParentProcessID == static_cast<DWORD>(pid)) {
                    TerminateProcessTree(static_cast<std::int32_t>(pe.th32ProcessID));
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    return TerminateProcess(pid);
}

std::int32_t MachineVision::FreeProcessMemory(std::int32_t hwnd) {
    DWORD pid = resolve_pid(hwnd, mem_hwnd_as_pid_);
    if (!pid) return 0;
    HANDLE hp = ::OpenProcess(PROCESS_SET_QUOTA | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return 0;
    BOOL ok = EmptyWorkingSet(hp);
    CloseHandle(hp);
    return ok ? 1 : 0;
}

// ==================== Read-Only Memory Inspection & Search ====================
std::int32_t MachineVision::SetMemoryHwndAsProcessId(std::int32_t en) { mem_hwnd_as_pid_ = (en != 0); return 1; }
std::int32_t MachineVision::SetMemoryFindResultToFile(std::string_view file) { mem_find_result_file_.assign(file); return 1; }
std::int32_t MachineVision::SetReadDataMemoryData(std::int64_t addr, std::int32_t len) {
    read_data_mem_addr_ = addr; read_data_mem_len_ = len; return 1;
}

std::int64_t MachineVision::ReadInt(std::int32_t hwnd, std::string_view addr, std::int32_t type) {
    std::uint8_t buf[8]{};
    std::size_t sz = (type == 0 || type == 4) ? 4 : ((type == 1 || type == 5) ? 2 : ((type == 2 || type == 6) ? 1 : 8));
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, buf, sz)) { last_error_ = -101; return 0; }
    switch (type) {
        case 0: { std::int32_t v; std::memcpy(&v, buf, 4); return v; }
        case 4: { std::uint32_t v; std::memcpy(&v, buf, 4); return v; }
        case 1: { std::int16_t v; std::memcpy(&v, buf, 2); return v; }
        case 5: { std::uint16_t v; std::memcpy(&v, buf, 2); return v; }
        case 2: case 6: return buf[0];
        case 3: { std::int64_t v; std::memcpy(&v, buf, 8); return v; }
        default: return 0;
    }
}

std::int64_t MachineVision::ReadIntAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type) {
    std::uint8_t buf[8]{};
    std::size_t sz = (type == 0 || type == 4) ? 4 : ((type == 1 || type == 5) ? 2 : ((type == 2 || type == 6) ? 1 : 8));
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), buf, sz)) { last_error_ = -101; return 0; }
    switch (type) {
        case 0: { std::int32_t v; std::memcpy(&v, buf, 4); return v; }
        case 4: { std::uint32_t v; std::memcpy(&v, buf, 4); return v; }
        case 1: { std::int16_t v; std::memcpy(&v, buf, 2); return v; }
        case 5: { std::uint16_t v; std::memcpy(&v, buf, 2); return v; }
        case 2: case 6: return buf[0];
        case 3: { std::int64_t v; std::memcpy(&v, buf, 8); return v; }
        default: return 0;
    }
}

float MachineVision::ReadFloat(std::int32_t hwnd, std::string_view addr) {
    float v = 0.0f;
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, &v, sizeof(v))) { last_error_ = -101; return 0.0f; }
    return v;
}
float MachineVision::ReadFloatAddr(std::int32_t hwnd, std::int64_t addr) {
    float v = 0.0f;
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), &v, sizeof(v))) { last_error_ = -101; return 0.0f; }
    return v;
}
double MachineVision::ReadDouble(std::int32_t hwnd, std::string_view addr) {
    double v = 0.0;
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, &v, sizeof(v))) { last_error_ = -101; return 0.0; }
    return v;
}
double MachineVision::ReadDoubleAddr(std::int32_t hwnd, std::int64_t addr) {
    double v = 0.0;
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), &v, sizeof(v))) { last_error_ = -101; return 0.0; }
    return v;
}

std::string MachineVision::ReadString(std::int32_t hwnd, std::string_view addr, std::int32_t type, std::int32_t len) {
    int n = (len <= 0) ? 256 : std::min(len, 4096);
    if (type == 1) {
        std::vector<wchar_t> buf(n + 1, 0);
        if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, buf.data(), static_cast<std::size_t>(n) * 2)) return {};
        return wide_to_utf8(buf.data());
    }
    std::vector<char> buf(n + 1, 0);
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, buf.data(), static_cast<std::size_t>(n))) return {};
    std::string raw(buf.data());
    return (type == 2 || is_valid_utf8(raw)) ? raw : gbk_to_utf8(raw);
}

std::string MachineVision::ReadStringAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type, std::int32_t len) {
    int n = (len <= 0) ? 256 : std::min(len, 4096);
    if (type == 1) {
        std::vector<wchar_t> buf(n + 1, 0);
        if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), buf.data(), static_cast<std::size_t>(n) * 2)) return {};
        return wide_to_utf8(buf.data());
    }
    std::vector<char> buf(n + 1, 0);
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), buf.data(), static_cast<std::size_t>(n))) return {};
    std::string raw(buf.data());
    return (type == 2 || is_valid_utf8(raw)) ? raw : gbk_to_utf8(raw);
}

std::string MachineVision::ReadData(std::int32_t hwnd, std::string_view addr, std::int32_t len) {
    if (len <= 0 || len > 4096) return {};
    std::vector<std::uint8_t> buf(len);
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, buf.data(), static_cast<std::size_t>(len))) return {};
    return bytes_to_hex_upper(buf.data(), buf.size());
}

std::string MachineVision::ReadDataAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t len) {
    if (len <= 0 || len > 4096) return {};
    std::vector<std::uint8_t> buf(len);
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), buf.data(), static_cast<std::size_t>(len))) return {};
    return bytes_to_hex_upper(buf.data(), buf.size());
}

std::int32_t MachineVision::ReadDataToBin(std::int32_t hwnd, std::string_view addr, std::int32_t len) {
    if (len <= 0 || len > 16 * 1024 * 1024) return 0;
    if (last_read_bin_handle_ != 0) { FreeOwnedBuffer(last_read_bin_handle_); last_read_bin_handle_ = 0; }
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(len));
    if (!read_mem_expr(hwnd, mem_hwnd_as_pid_, addr, buf.data(), buf.size())) return 0;
    last_read_bin_handle_ = RegisterOwnedBuffer(std::move(buf));
    return last_read_bin_handle_;
}

std::int32_t MachineVision::ReadDataAddrToBin(std::int32_t hwnd, std::int64_t addr, std::int32_t len) {
    if (len <= 0 || len > 16 * 1024 * 1024) return 0;
    if (last_read_bin_handle_ != 0) { FreeOwnedBuffer(last_read_bin_handle_); last_read_bin_handle_ = 0; }
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(len));
    if (!read_mem_raw(hwnd, mem_hwnd_as_pid_, static_cast<std::uintptr_t>(addr), buf.data(), buf.size())) return 0;
    last_read_bin_handle_ = RegisterOwnedBuffer(std::move(buf));
    return last_read_bin_handle_;
}

std::string MachineVision::FindIntEx(std::int32_t hwnd, std::string_view addr_range,
                                     std::int64_t int_value_min, std::int64_t int_value_max, std::int32_t type,
                                     std::int32_t step, std::int32_t /*multi_thread*/, std::int32_t mode) {
    std::size_t sz = (type == 0 || type == 4) ? 4 : ((type == 1 || type == 5) ? 2 : ((type == 2 || type == 6) ? 1 : 8));
    auto matcher = [&](const std::uint8_t* p, std::size_t) -> bool {
        std::int64_t v = 0;
        switch (type) {
            case 0: { std::int32_t t; std::memcpy(&t, p, 4); v = t; break; }
            case 4: { std::uint32_t t; std::memcpy(&t, p, 4); v = t; break; }
            case 1: { std::int16_t t; std::memcpy(&t, p, 2); v = t; break; }
            case 5: { std::uint16_t t; std::memcpy(&t, p, 2); v = t; break; }
            case 2: case 6: v = p[0]; break;
            case 3: std::memcpy(&v, p, 8); break;
            default: return false;
        }
        return v >= int_value_min && v <= int_value_max;
    };
    return scan_process_memory(hwnd, mem_hwnd_as_pid_, addr_range, step, mode, matcher, sz, mem_find_result_file_);
}

std::string MachineVision::FindInt(std::int32_t hwnd, std::string_view addr_range,
                                   std::int64_t int_value_min, std::int64_t int_value_max, std::int32_t type) {
    return FindIntEx(hwnd, addr_range, int_value_min, int_value_max, type, 1, 0, 0);
}

std::string MachineVision::FindFloatEx(std::int32_t hwnd, std::string_view addr_range,
                                       float float_value_min, float float_value_max,
                                       std::int32_t step, std::int32_t /*multi_thread*/, std::int32_t mode) {
    auto matcher = [&](const std::uint8_t* p, std::size_t) -> bool {
        float v = 0.0f; std::memcpy(&v, p, 4);
        return v >= float_value_min && v <= float_value_max;
    };
    return scan_process_memory(hwnd, mem_hwnd_as_pid_, addr_range, step, mode, matcher, 4, mem_find_result_file_);
}
std::string MachineVision::FindFloat(std::int32_t hwnd, std::string_view addr_range, float float_value_min, float float_value_max) {
    return FindFloatEx(hwnd, addr_range, float_value_min, float_value_max, 1, 0, 0);
}

std::string MachineVision::FindDoubleEx(std::int32_t hwnd, std::string_view addr_range,
                                        double double_value_min, double double_value_max,
                                        std::int32_t step, std::int32_t /*multi_thread*/, std::int32_t mode) {
    auto matcher = [&](const std::uint8_t* p, std::size_t) -> bool {
        double v = 0.0; std::memcpy(&v, p, 8);
        return v >= double_value_min && v <= double_value_max;
    };
    return scan_process_memory(hwnd, mem_hwnd_as_pid_, addr_range, step, mode, matcher, 8, mem_find_result_file_);
}
std::string MachineVision::FindDouble(std::int32_t hwnd, std::string_view addr_range, double double_value_min, double double_value_max) {
    return FindDoubleEx(hwnd, addr_range, double_value_min, double_value_max, 1, 0, 0);
}

std::string MachineVision::FindStringEx(std::int32_t hwnd, std::string_view addr_range,
                                        std::string_view string_value, std::int32_t type,
                                        std::int32_t step, std::int32_t /*multi_thread*/, std::int32_t mode) {
    std::vector<std::uint8_t> needle;
    if (type == 1) {
        std::wstring w = str_to_wide(string_value);
        needle.assign(reinterpret_cast<const std::uint8_t*>(w.data()),
                      reinterpret_cast<const std::uint8_t*>(w.data()) + w.size() * 2);
    } else if (type == 2) {
        needle.assign(reinterpret_cast<const std::uint8_t*>(string_value.data()),
                      reinterpret_cast<const std::uint8_t*>(string_value.data()) + string_value.size());
    } else {
        std::string g = is_valid_utf8(string_value) ? utf8_to_gbk(string_value) : std::string(string_value);
        needle.assign(reinterpret_cast<const std::uint8_t*>(g.data()),
                      reinterpret_cast<const std::uint8_t*>(g.data()) + g.size());
    }
    if (needle.empty()) return {};
    auto matcher = [&](const std::uint8_t* p, std::size_t n) -> bool {
        return std::memcmp(p, needle.data(), n) == 0;
    };
    return scan_process_memory(hwnd, mem_hwnd_as_pid_, addr_range, step, mode, matcher, needle.size(), mem_find_result_file_);
}
std::string MachineVision::FindString(std::int32_t hwnd, std::string_view addr_range, std::string_view string_value, std::int32_t type) {
    return FindStringEx(hwnd, addr_range, string_value, type, 1, 0, 0);
}

std::string MachineVision::FindDataEx(std::int32_t hwnd, std::string_view addr_range, std::string_view data,
                                      std::int32_t step, std::int32_t /*multi_thread*/, std::int32_t mode) {
    std::vector<std::uint8_t> pat, mask;
    if (!parse_hex_pattern(data, pat, mask)) return {};
    auto matcher = [&](const std::uint8_t* p, std::size_t n) -> bool {
        for (std::size_t i = 0; i < n; ++i) {
            if (mask[i] && p[i] != pat[i]) return false;
        }
        return true;
    };
    return scan_process_memory(hwnd, mem_hwnd_as_pid_, addr_range, step, mode, matcher, pat.size(), mem_find_result_file_);
}
std::string MachineVision::FindData(std::int32_t hwnd, std::string_view addr_range, std::string_view data) {
    return FindDataEx(hwnd, addr_range, data, 1, 0, 0);
}

std::string MachineVision::VirtualQueryEx(std::int32_t hwnd, std::int64_t addr, std::int32_t /*pmbi*/) {
    DWORD pid = resolve_pid(hwnd, mem_hwnd_as_pid_);
    if (!pid) return {};
    HANDLE hp = ::OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return {};
    MEMORY_BASIC_INFORMATION mbi{};
    SIZE_T r = ::VirtualQueryEx(hp, reinterpret_cast<LPCVOID>(static_cast<std::uintptr_t>(addr)), &mbi, sizeof(mbi));
    CloseHandle(hp);
    if (r == 0) return {};
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%llX,%llX,%lX,%lX,%lX",
                  static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(mbi.BaseAddress)),
                  static_cast<unsigned long long>(mbi.RegionSize),
                  mbi.State, mbi.Protect, mbi.Type);
    return buf;
}

// 授权、驱动、注入与写内存兼容空桩
std::int32_t MachineVision::Reg(std::string_view, std::string_view) { return 1; }
std::int32_t MachineVision::RegEx(std::string_view, std::string_view, std::string_view) { return 1; }
std::int32_t MachineVision::RegNoMac(std::string_view, std::string_view) { return 1; }
std::int32_t MachineVision::RegExNoMac(std::string_view, std::string_view, std::string_view) { return 1; }
std::string  MachineVision::GetMachineCode() { return Md5(GetDiskSerial(0) + "|" + GetMac()); }
std::string  MachineVision::GetMachineCodeNoMac() { return Md5(GetDiskSerial(0)); }

std::int32_t MachineVision::DmGuard(std::int32_t, std::string_view) { return 0; }
std::string  MachineVision::DmGuardParams(std::string_view, std::string_view, std::string_view) { return {}; }
std::int32_t MachineVision::DmGuardExtract(std::string_view, std::string_view) { return 0; }
std::int32_t MachineVision::DmGuardLoadCustom(std::string_view, std::string_view) { return 0; }
std::int32_t MachineVision::UnLoadDriver() { return 0; }
std::string  MachineVision::GetRealPath(std::string_view path) { return std::string(path); }
std::int32_t MachineVision::HackSpeed(double) { return 0; }
std::int32_t MachineVision::SpeedNormalGraphic(std::int32_t) { return 0; }
std::int32_t MachineVision::SetSimMode(std::int32_t) { return 0; }
std::int32_t MachineVision::AsmAdd(std::string_view) { return 0; }
std::int32_t MachineVision::AsmClear() { return 0; }
std::int64_t MachineVision::AsmCall(std::int32_t, std::int32_t) { return 0; }
std::int64_t MachineVision::AsmCallEx(std::int32_t, std::int32_t, std::string_view) { return 0; }
std::int32_t MachineVision::AsmSetTimeout(std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::SetShowAsmErrorMsg(std::int32_t) { return 0; }
std::int32_t MachineVision::SetAsmHwndAsProcessId(std::int32_t) { return 0; }
std::string  MachineVision::Assemble(std::int64_t, std::int32_t) { return {}; }
std::string  MachineVision::DisAssemble(std::string_view, std::int64_t, std::int32_t) { return {}; }
std::int64_t MachineVision::GetRemoteApiAddress(std::int32_t, std::int64_t, std::string_view) { return 0; }
std::int32_t MachineVision::WriteInt(std::int32_t, std::string_view, std::int32_t, std::int64_t) { return 0; }
std::int32_t MachineVision::WriteFloat(std::int32_t, std::string_view, float) { return 0; }
std::int32_t MachineVision::WriteDouble(std::int32_t, std::string_view, double) { return 0; }
std::int32_t MachineVision::WriteString(std::int32_t, std::string_view, std::int32_t, std::string_view) { return 0; }
std::int32_t MachineVision::WriteData(std::int32_t, std::string_view, std::string_view) { return 0; }
std::int32_t MachineVision::WriteDataFromBin(std::int32_t, std::string_view, std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::WriteIntAddr(std::int32_t, std::int64_t, std::int32_t, std::int64_t) { return 0; }
std::int32_t MachineVision::WriteFloatAddr(std::int32_t, std::int64_t, float) { return 0; }
std::int32_t MachineVision::WriteDoubleAddr(std::int32_t, std::int64_t, double) { return 0; }
std::int32_t MachineVision::WriteStringAddr(std::int32_t, std::int64_t, std::int32_t, std::string_view) { return 0; }
std::int32_t MachineVision::WriteDataAddr(std::int32_t, std::int64_t, std::string_view) { return 0; }
std::int32_t MachineVision::WriteDataAddrFromBin(std::int32_t, std::int64_t, std::int32_t, std::int32_t) { return 0; }
std::int64_t MachineVision::VirtualAllocEx(std::int32_t, std::int64_t, std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::VirtualFreeEx(std::int32_t, std::int64_t) { return 0; }
std::int32_t MachineVision::VirtualProtectEx(std::int32_t, std::int64_t, std::int32_t, std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::DownCpu(std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::SetUAC(std::int32_t) { return 0; }
std::int32_t MachineVision::SetDisplayAcceler(std::int32_t) { return 0; }
std::int32_t MachineVision::MoveDD(std::int32_t dx, std::int32_t dy) { return MoveR(dx, dy); }
std::int32_t MachineVision::SendCommand(std::string_view) { return 0; }
std::int32_t MachineVision::LockInput(std::int32_t) { return 0; }
std::int32_t MachineVision::EnableKeypadPatch(std::int32_t) { return 0; }
std::int32_t MachineVision::EnableKeypadSync(std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::EnableKeypadMsg(std::int32_t) { return 0; }
std::int32_t MachineVision::EnableMouseSync(std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::EnableMouseMsg(std::int32_t) { return 0; }
std::int32_t MachineVision::EnableFakeActive(std::int32_t) { return 0; }
std::int32_t MachineVision::EnableSpeedDx(std::int32_t) { return 0; }
std::int32_t MachineVision::SetExitThread(std::int32_t) { return 0; }
std::int32_t MachineVision::FaqCapture(std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t) { return 0; }
std::int32_t MachineVision::FaqCaptureFromFile(std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::string_view, std::int32_t) { return 0; }
std::int32_t MachineVision::FaqCaptureString(std::string_view) { return 0; }
std::int32_t MachineVision::FaqRelease(std::int32_t) { return 0; }
std::string  MachineVision::FaqSend(std::string_view, std::int32_t, std::int32_t, std::int32_t) { return {}; }
std::int32_t MachineVision::FaqPost(std::string_view, std::int32_t, std::int32_t, std::int32_t) { return 0; }
std::string  MachineVision::FaqFetch() { return {}; }
std::int32_t MachineVision::FaqGetSize(std::int32_t) { return 0; }
std::int32_t MachineVision::FaqIsPosted() { return 0; }
std::int32_t MachineVision::FaqCancel() { return 0; }

} // namespace mv
