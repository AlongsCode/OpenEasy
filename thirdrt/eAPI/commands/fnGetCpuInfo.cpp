#include "../library.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#if defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || defined(__x86_64__)
#define EAPI_CPU_HAS_X86_CPUID 1
#else
#define EAPI_CPU_HAS_X86_CPUID 0
#endif

#if defined(_WIN32)
#if EAPI_CPU_HAS_X86_CPUID
#include <intrin.h>
#endif
#elif defined(__linux__)
#if EAPI_CPU_HAS_X86_CPUID
#include <cpuid.h>
#endif
#include <dirent.h>
#include <fstream>
#endif

// 命令 17「取CPU信息」

namespace {

struct CpuData {
    std::string  vendor;
    std::string  processorName;
    std::int32_t clockFrequency = 0; // MHz
    std::string  description;
    std::int32_t l1Size = 0;         // KB
    std::int32_t l2Size = 0;         // KB
    std::string  serialNumber;
    std::int32_t bit = 0;
};

[[maybe_unused]] [[nodiscard]] std::int32_t clamp_i32(std::uint64_t v) noexcept {
    constexpr auto kMax = static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)());
    return static_cast<std::int32_t>(v > kMax ? kMax : v);
}

[[maybe_unused]] [[nodiscard]] std::string trim_ascii(std::string_view sv) {
    std::string s;
    s.reserve(sv.size());
    for (unsigned char ch : sv) {
        if (ch == '\0') {
            break;
        }
        if (ch >= 0x20u && ch != 0x7Fu) {
            s.push_back(static_cast<char>(ch));
        } else if (ch == '\t' || ch == '\r' || ch == '\n') {
            s.push_back(' ');
        }
    }
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(' ');
    return s.substr(first, last - first + 1);
}

[[maybe_unused]] [[nodiscard]] std::string format_hex_u32(std::uint32_t v) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out(8, '0');
    for (int i = 7; i >= 0; --i) {
        out[static_cast<std::size_t>(i)] = kHex[v & 0xFu];
        v >>= 4;
    }
    return out;
}

[[maybe_unused]] [[nodiscard]] std::string map_vendor_name(std::string_view raw) {
    struct Entry { const char* id; const char* name; };
    static constexpr Entry kVendors[] = {
        {"GenuineIntel", "Intel Corporation."},
        {"AuthenticAMD", "Advanced Micro Devices."},
        {"AMD ISBETTER", "Advanced Micro Devices."},
        {"HygonGenuine", "Hygon Information Technology."},
        {"Geode By NSC", "National Semiconductor."},
        {"CyrixInstead", "Cyrix Corp., VIA Inc."},
        {"NexGenDriven", "NexGen Inc., Advanced Micro Devices."},
        {"CentaurHauls", "IDT\\Centaur, Via Inc."},
        {"UMC UMC UMC ", "United Microelectronics Corp."},
        {"RiseRiseRise", "Rise."},
        {"GenuineTMx86", "Transmeta."},
        {"TransmetaCPU", "Transmeta."},
    };
    for (const auto& e : kVendors) {
        if (raw == e.id) {
            return e.name;
        }
    }
    std::string trimmed = trim_ascii(raw);
    return trimmed.empty() ? std::string("Unknown Manufacturer.") : trimmed;
}

#if EAPI_CPU_HAS_X86_CPUID

void query_cpuid(std::uint32_t leaf, std::uint32_t subleaf, std::uint32_t regs[4]) noexcept {
#if defined(_WIN32)
    int tmp[4]{};
    __cpuidex(tmp, static_cast<int>(leaf), static_cast<int>(subleaf));
    for (int i = 0; i < 4; ++i) {
        regs[i] = static_cast<std::uint32_t>(tmp[i]);
    }
#elif defined(__linux__)
    unsigned int a = 0, b = 0, c = 0, d = 0;
    __cpuid_count(leaf, subleaf, a, b, c, d);
    regs[0] = a;
    regs[1] = b;
    regs[2] = c;
    regs[3] = d;
#else
    regs[0] = regs[1] = regs[2] = regs[3] = 0;
#endif
}

void fill_from_x86_cpuid(CpuData& out) {
    std::uint32_t regs[4]{};
    query_cpuid(0, 0, regs);
    const std::uint32_t maxBasicLeaf = regs[0];

    char rawVendor[13]{};
    std::memcpy(rawVendor + 0, &regs[1], 4);
    std::memcpy(rawVendor + 4, &regs[3], 4);
    std::memcpy(rawVendor + 8, &regs[2], 4);
    const std::string_view vendorView(rawVendor, 12);
    out.vendor = map_vendor_name(vendorView);

    query_cpuid(0x80000000u, 0, regs);
    const std::uint32_t maxExtLeaf = regs[0];

    // 64-bit Long Mode bit (EDX bit 29 of leaf 0x80000001) on Intel & AMD
    out.bit = 32;
    if (maxExtLeaf >= 0x80000001u) {
        query_cpuid(0x80000001u, 0, regs);
        if ((regs[3] & (1u << 29)) != 0u) {
            out.bit = 64;
        }
    }

    if (maxExtLeaf >= 0x80000004u) {
        char brand[49]{};
        for (std::uint32_t i = 0; i < 3; ++i) {
            query_cpuid(0x80000002u + i, 0, regs);
            std::memcpy(brand + i * 16, regs, 16);
        }
        out.processorName = trim_ascii(std::string_view(brand, 48));
    }

    if (maxBasicLeaf >= 1u) {
        query_cpuid(1u, 0, regs);
        out.serialNumber = format_hex_u32(regs[3]) + format_hex_u32(regs[0]);

        const std::uint32_t eax = regs[0];
        const std::uint32_t baseFamily = (eax >> 8) & 0xFu;
        const std::uint32_t extFamily = (eax >> 20) & 0xFFu;
        const std::uint32_t baseModel = (eax >> 4) & 0xFu;
        const std::uint32_t extModel = (eax >> 16) & 0xFu;
        const std::uint32_t stepping = eax & 0xFu;

        const std::uint32_t family = (baseFamily == 0xFu) ? (baseFamily + extFamily) : baseFamily;
        const std::uint32_t model =
            (baseFamily == 0x6u || baseFamily == 0xFu) ? ((extModel << 4) + baseModel) : baseModel;

        const char* archPrefix = (out.bit == 64) ? "x86_64" : "x86";
        if (vendorView == "GenuineIntel") {
            archPrefix = (out.bit == 64) ? "Intel64" : "Intelx86";
        } else if (vendorView == "AuthenticAMD" || vendorView == "AMD ISBETTER") {
            archPrefix = (out.bit == 64) ? "AMD64" : "AMDx86";
        } else if (vendorView == "HygonGenuine") {
            archPrefix = (out.bit == 64) ? "Hygon64" : "Hygonx86";
        }

        out.description = std::string(archPrefix) +
                          " Family " + std::to_string(family) +
                          " Model " + std::to_string(model) +
                          " Stepping " + std::to_string(stepping);
    }
}

#endif // EAPI_CPU_HAS_X86_CPUID

#if defined(_WIN32)

[[nodiscard]] std::string read_cpu_reg_str(HKEY hKey, const wchar_t* valueName) {
    DWORD type = 0;
    DWORD bytes = 0;
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        return {};
    }
    std::wstring buf(bytes / sizeof(wchar_t) + 1, L'\0');
    DWORD actual = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (::RegQueryValueExW(
            hKey, valueName, nullptr, &type,
            reinterpret_cast<LPBYTE>(buf.data()), &actual) != ERROR_SUCCESS) {
        return {};
    }
    std::wstring_view wsv(buf.data(), actual / sizeof(wchar_t));
    while (!wsv.empty() && wsv.back() == L'\0') {
        wsv.remove_suffix(1);
    }
    return trim_ascii(edk::os::from_wide(wsv));
}

void fetch_cpu_info(CpuData& out) {
#if EAPI_CPU_HAS_X86_CPUID
    fill_from_x86_cpuid(out);
#endif

    // Read clock frequency & fallback metadata from CentralProcessor\0
    HKEY hKey = nullptr;
    constexpr const wchar_t* kCpuKey = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, kCpuKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS ||
        ::RegOpenKeyExW(HKEY_LOCAL_MACHINE, kCpuKey, 0, KEY_QUERY_VALUE, &hKey) == ERROR_SUCCESS) {
        DWORD mhz = 0;
        DWORD type = 0;
        DWORD len = sizeof(mhz);
        if (::RegQueryValueExW(
                hKey, L"~MHz", nullptr, &type,
                reinterpret_cast<LPBYTE>(&mhz), &len) == ERROR_SUCCESS &&
            type == REG_DWORD) {
            out.clockFrequency = clamp_i32(mhz);
        }
        if (out.processorName.empty()) {
            out.processorName = read_cpu_reg_str(hKey, L"ProcessorNameString");
        }
        if (out.vendor.empty()) {
            std::string rawVendor = read_cpu_reg_str(hKey, L"VendorIdentifier");
            if (!rawVendor.empty()) {
                out.vendor = map_vendor_name(rawVendor);
            }
        }
        if (out.description.empty()) {
            out.description = read_cpu_reg_str(hKey, L"Identifier");
        }
        ::RegCloseKey(hKey);
    }

    if (out.bit == 0) {
        SYSTEM_INFO si{};
        ::GetNativeSystemInfo(&si);
        const bool is64 = (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
                           si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ||
                           si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64);
        out.bit = is64 ? 64 : 32;
    }

    // L1 / L2 cache sizes (KB) via GetLogicalProcessorInformation
    DWORD bytes = 0;
    ::GetLogicalProcessorInformation(nullptr, &bytes);
    if (::GetLastError() == ERROR_INSUFFICIENT_BUFFER && bytes >= sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION)) {
        std::vector<std::uint8_t> rawBuf(bytes, 0);
        if (::GetLogicalProcessorInformation(
                reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION>(rawBuf.data()), &bytes)) {
            const std::size_t count = bytes / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);
            const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION*>(rawBuf.data());
            std::uint64_t l1Bytes = 0;
            std::uint64_t l2Bytes = 0;
            for (std::size_t i = 0; i < count; ++i) {
                if (info[i].Relationship == RelationCache) {
                    if (info[i].Cache.Level == 1) {
                        l1Bytes += info[i].Cache.Size;
                    } else if (info[i].Cache.Level == 2) {
                        l2Bytes += info[i].Cache.Size;
                    }
                }
            }
            out.l1Size = clamp_i32(l1Bytes / 1024ULL);
            out.l2Size = clamp_i32(l2Bytes / 1024ULL);
        }
    }
}

#elif defined(__linux__)

[[nodiscard]] std::string read_first_line(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    return trim_ascii(line);
}

[[nodiscard]] std::uint64_t parse_cache_size_kb(std::string_view sv) {
    if (sv.empty()) {
        return 0;
    }
    char* endPtr = nullptr;
    const std::string tmp(sv);
    const unsigned long long val = std::strtoull(tmp.c_str(), &endPtr, 10);
    if (endPtr == tmp.c_str()) {
        return 0;
    }
    while (*endPtr == ' ') {
        ++endPtr;
    }
    if (*endPtr == 'K' || *endPtr == 'k') {
        return static_cast<std::uint64_t>(val);
    }
    if (*endPtr == 'M' || *endPtr == 'm') {
        return static_cast<std::uint64_t>(val) * 1024ULL;
    }
    if (*endPtr == 'G' || *endPtr == 'g') {
        return static_cast<std::uint64_t>(val) * 1024ULL * 1024ULL;
    }
    return static_cast<std::uint64_t>(val) / 1024ULL;
}

void fetch_cpu_info(CpuData& out) {
#if EAPI_CPU_HAS_X86_CPUID
    fill_from_x86_cpuid(out);
#endif

    // Clock frequency from sysfs cpufreq (kHz -> MHz)
    for (const char* freqPath : {
             "/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq",
             "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq"}) {
        const std::string s = read_first_line(freqPath);
        if (!s.empty()) {
            const unsigned long long khz = std::strtoull(s.c_str(), nullptr, 10);
            if (khz > 0) {
                out.clockFrequency = clamp_i32((khz + 500ULL) / 1000ULL);
                break;
            }
        }
    }

    // L1 & L2 cache sizes from /sys/devices/system/cpu/cpu0/cache/index*
    std::uint64_t l1Kb = 0;
    std::uint64_t l2Kb = 0;
    if (DIR* dir = ::opendir("/sys/devices/system/cpu/cpu0/cache")) {
        while (const dirent* ent = ::readdir(dir)) {
            const std::string_view name(ent->d_name);
            if (!name.starts_with("index")) {
                continue;
            }
            const std::string base = "/sys/devices/system/cpu/cpu0/cache/" + std::string(name);
            const std::string levelStr = read_first_line(base + "/level");
            const std::string sizeStr = read_first_line(base + "/size");
            const int level = static_cast<int>(std::strtol(levelStr.c_str(), nullptr, 10));
            const std::uint64_t kb = parse_cache_size_kb(sizeStr);
            if (level == 1) {
                l1Kb += kb;
            } else if (level == 2) {
                l2Kb += kb;
            }
        }
        ::closedir(dir);
    }
    out.l1Size = clamp_i32(l1Kb);
    out.l2Size = clamp_i32(l2Kb);

    // Parse /proc/cpuinfo for missing fields (and non-x86 architectures)
    std::string procFamily;
    std::string procModel;
    std::string procStepping;
    std::uint64_t procCacheKb = 0;
    {
        std::ifstream ifs("/proc/cpuinfo");
        std::string line;
        bool inFirstProc = true;
        while (std::getline(ifs, line)) {
            if (line.empty()) {
                if (!out.processorName.empty() || !out.vendor.empty()) {
                    inFirstProc = false;
                }
                continue;
            }
            const auto colon = line.find(':');
            if (colon == std::string::npos) {
                continue;
            }
            const std::string key = trim_ascii(std::string_view(line).substr(0, colon));
            const std::string val = trim_ascii(std::string_view(line).substr(colon + 1));
            if (key == "Serial" && out.serialNumber.empty()) {
                out.serialNumber = val;
            } else if (key == "Hardware" && out.processorName.empty()) {
                out.processorName = val;
            }
            if (!inFirstProc) {
                continue;
            }
            if (key == "vendor_id" && out.vendor.empty()) {
                out.vendor = map_vendor_name(val);
            } else if ((key == "model name" || key == "Model") && out.processorName.empty()) {
                out.processorName = val;
            } else if (key == "cpu MHz" && out.clockFrequency == 0) {
                const double mhz = std::strtod(val.c_str(), nullptr);
                if (mhz > 0.0) {
                    out.clockFrequency = clamp_i32(static_cast<std::uint64_t>(std::llround(mhz)));
                }
            } else if (key == "cache size" && procCacheKb == 0) {
                procCacheKb = parse_cache_size_kb(val);
            } else if (key == "cpu family" && procFamily.empty()) {
                procFamily = val;
            } else if (key == "model" && procModel.empty()) {
                procModel = val;
            } else if (key == "stepping" && procStepping.empty()) {
                procStepping = val;
            }
        }
    }

    if (out.l2Size == 0 && procCacheKb > 0) {
        out.l2Size = clamp_i32(procCacheKb);
    }
    if (out.bit == 0) {
        out.bit = (sizeof(void*) == 8) ? 64 : 32;
    }
    if (out.description.empty() && !procFamily.empty()) {
        out.description = "Family " + procFamily + " Model " + procModel + " Stepping " + procStepping;
    }
}

#else

void fetch_cpu_info(CpuData& out) {
    out.bit = (sizeof(void*) == 8) ? 64 : 32;
}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        *result = {};
    }
    auto* out = edk::get_compound_param<eapi::CPUInfo>(args, argc, 0);
    if (!out) {
        return;
    }

    CpuData data{};
    fetch_cpu_info(data);

    edk::set_text_field(out->Vendor, data.vendor);
    edk::set_text_field(out->ProcessorName, data.processorName);
    out->ClockFrequency = data.clockFrequency;
    edk::set_text_field(out->Description, data.description);
    out->L1Size = data.l1Size;
    out->L2Size = data.l2Size;
    edk::set_text_field(out->SerialNumber, data.serialNumber);
    out->Bit = data.bit;
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "CPU信息",
        .m_szExplain = "待取得的CPU信息。",
        .m_dtType = abi::local_type(2),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取CPU信息",
    .m_szEgName = "GetCpuInfo",
    .m_szExplain = "取CPU信息。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 17, eapi_fnGetCpuInfo,
    implement, command)
