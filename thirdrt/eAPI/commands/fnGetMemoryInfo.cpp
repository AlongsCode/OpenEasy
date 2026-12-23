#include "../library.hpp"

#include <cstdint>
#include <limits>
#include <optional>

#if defined(__linux__)
#include <fstream>
#include <sstream>
#include <string>
#endif

// 命令 19「取内存容量信息」

namespace {

[[maybe_unused]] [[nodiscard]] std::int32_t clamp_mb(std::uint64_t mb) noexcept {
    constexpr auto kMax = static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)());
    return static_cast<std::int32_t>(mb > kMax ? kMax : mb);
}

// 0=总物理内存, 1=可用物理内存, 2=总虚拟内存, 3=可用虚拟内存, 4=总页面文件, 5=可用页面文件
std::int32_t fnGetMemoryInfo(std::optional<std::int32_t> 内存类型) {
    std::int32_t memType = 0;
    if (内存类型.has_value() && *内存类型 >= 0 && *内存类型 <= 5) {
        memType = *内存类型;
    }

#if defined(_WIN32)
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (!::GlobalMemoryStatusEx(&ms)) {
        return 0;
    }
    std::uint64_t bytes = 0;
    switch (memType) {
    case 1: bytes = ms.ullAvailPhys; break;
    case 2: bytes = ms.ullTotalVirtual; break;
    case 3: bytes = ms.ullAvailVirtual; break;
    case 4: bytes = ms.ullTotalPageFile; break;
    case 5: bytes = ms.ullAvailPageFile; break;
    case 0:
    default:
        bytes = ms.ullTotalPhys;
        break;
    }
    return clamp_mb(bytes >> 20);

#elif defined(__linux__)
    std::ifstream ifs("/proc/meminfo");
    if (!ifs) {
        return 0;
    }
    std::uint64_t memTotalKb = 0;
    std::uint64_t memAvailableKb = 0;
    std::uint64_t memFreeKb = 0;
    std::uint64_t buffersKb = 0;
    std::uint64_t cachedKb = 0;
    std::uint64_t swapTotalKb = 0;
    std::uint64_t swapFreeKb = 0;
    bool hasMemAvailable = false;

    std::string line;
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string key;
        std::uint64_t val = 0;
        if (!(iss >> key >> val)) {
            continue;
        }
        if (key == "MemTotal:") memTotalKb = val;
        else if (key == "MemAvailable:") { memAvailableKb = val; hasMemAvailable = true; }
        else if (key == "MemFree:") memFreeKb = val;
        else if (key == "Buffers:") buffersKb = val;
        else if (key == "Cached:") cachedKb = val;
        else if (key == "SwapTotal:") swapTotalKb = val;
        else if (key == "SwapFree:") swapFreeKb = val;
    }

    if (!hasMemAvailable) {
        memAvailableKb = memFreeKb + buffersKb + cachedKb;
    }

    std::uint64_t kb = 0;
    switch (memType) {
    case 1: kb = memAvailableKb; break;
    case 2: kb = memTotalKb + swapTotalKb; break;
    case 3: kb = memAvailableKb + swapFreeKb; break;
    case 4: kb = swapTotalKb; break;
    case 5: kb = swapFreeKb; break;
    case 0:
    default:
        kb = memTotalKb;
        break;
    }
    return clamp_mb(kb / 1024ULL);

#else
    (void)memType;
    return 0;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 19, eapi_fnGetMemoryInfo, fnGetMemoryInfo,
    (edk::command_desc{"取内存容量信息", "GetMemoryInfo",
        "取内存容量信息，单位为M（兆）。", 1, edk::cmd_state_cross()}),
    edk::arg("内存类型", "要取得的内存类型，可以为以下常量值之一：0、#接口常量.总物理内存；1、#接口常量.可用物理内存；2、#接口常量.总虚拟内存；3、#接口常量.可用虚拟内存；4、#接口常量.总页面文件；5、#接口常量.可用页面文件。"))
