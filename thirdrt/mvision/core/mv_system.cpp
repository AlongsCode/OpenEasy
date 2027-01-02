#include "mvision.hpp"
#include <intrin.h>
#include <iphlpapi.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winmm.lib")

namespace mv {

FoobarWindow::~FoobarWindow() {
    if (font) DeleteObject(font);
    if (bmp) DeleteObject(bmp);
    if (mem_dc) DeleteDC(mem_dc);
    if (hwnd && IsWindow(hwnd)) DestroyWindow(hwnd);
}

std::string bytes_to_hex_lower(const std::uint8_t* p, std::size_t n) {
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

std::string bytes_to_hex_upper(const std::uint8_t* p, std::size_t n) {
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

namespace {

// 坐标串解析与格式化
struct PosEntry {
    std::string raw;
    int x = 0;
    int y = 0;
};

std::vector<std::string> split_char(std::string_view s, char sep) {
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

std::vector<PosEntry> parse_pos_list(std::string_view all_pos, int type) {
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

std::string format_pos_list(const std::vector<PosEntry>& entries, int type) {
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

} // namespace

// ==================== 坐标结果、数据编码与字符串工具 ====================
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

// ==================== 系统环境、命令行、音频与硬件信息 ====================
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
    return 0;
}

// ==================== 授权、驱动、注入与写内存兼容空桩 ====================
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
