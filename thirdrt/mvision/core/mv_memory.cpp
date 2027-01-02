#include "mvision.hpp"
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <utility>

#pragma comment(lib, "psapi.lib")

namespace mv {

namespace {

inline HWND hwnd_from_i32(std::int32_t h) noexcept {
    return reinterpret_cast<HWND>(static_cast<std::intptr_t>(h));
}

DWORD resolve_pid(std::int32_t hwnd_or_pid, bool as_pid) {
    if (as_pid) return static_cast<DWORD>(hwnd_or_pid);
    HWND h = hwnd_from_i32(hwnd_or_pid);
    DWORD pid = 0;
    if (IsWindow(h)) GetWindowThreadProcessId(h, &pid);
    else pid = static_cast<DWORD>(hwnd_or_pid);
    return pid;
}

std::uintptr_t get_module_base_size(DWORD pid, std::wstring_view mod_name, DWORD* out_size = nullptr) {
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

bool resolve_ce_addr(HANDLE hproc, DWORD pid, std::string_view expr, std::uintptr_t& out_addr) {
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
            if (!std::isxdigit(static_cast<unsigned char>(tok[i]))) { is_hex = false; break; }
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

bool read_mem_raw(std::int32_t hwnd, bool as_pid, std::uintptr_t addr, void* buf, std::size_t len) {
    DWORD pid = resolve_pid(hwnd, as_pid);
    if (pid == 0) return false;
    HANDLE hp = ::OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!hp) return false;
    SIZE_T rd = 0;
    BOOL ok = ReadProcessMemory(hp, reinterpret_cast<LPCVOID>(addr), buf, len, &rd);
    CloseHandle(hp);
    return ok != FALSE && rd == len;
}

bool read_mem_expr(std::int32_t hwnd, bool as_pid, std::string_view expr, void* buf, std::size_t len) {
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

bool parse_addr_range(std::string_view range, std::uintptr_t& out_start, std::uintptr_t& out_end) {
    auto dash = range.find('-');
    if (dash == std::string_view::npos) return false;
    std::string s0(range.substr(0, dash));
    std::string s1(range.substr(dash + 1));
    out_start = static_cast<std::uintptr_t>(std::strtoull(s0.c_str(), nullptr, 16));
    out_end = static_cast<std::uintptr_t>(std::strtoull(s1.c_str(), nullptr, 16));
    return out_end > out_start;
}

bool parse_hex_pattern(std::string_view data, std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& mask) {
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

std::string scan_process_memory(std::int32_t hwnd, bool as_pid, std::string_view addr_range,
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

} // namespace

// ==================== 进程与模块管理 ====================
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

// ==================== 只读进程内存读取与搜索 ====================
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

} // namespace mv
