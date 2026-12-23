#include "../library.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <thread>

#if defined(__linux__)
#include <fstream>
#include <sstream>
#include <string>
#endif

// 命令 18「取CPU占用率」

namespace {

struct CpuSample {
    std::uint64_t idle = 0;
    std::uint64_t total = 0;
};

#if defined(_WIN32)

[[nodiscard]] std::uint64_t filetime_to_u64(const FILETIME& ft) noexcept {
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return static_cast<std::uint64_t>(uli.QuadPart);
}

bool read_cpu_sample(CpuSample& out) noexcept {
    FILETIME ftIdle{}, ftKernel{}, ftUser{};
    if (!::GetSystemTimes(&ftIdle, &ftKernel, &ftUser)) {
        return false;
    }
    const std::uint64_t idle = filetime_to_u64(ftIdle);
    const std::uint64_t kernel = filetime_to_u64(ftKernel); // includes idle time
    const std::uint64_t user = filetime_to_u64(ftUser);
    out.idle = idle;
    out.total = kernel + user;
    return true;
}

#elif defined(__linux__)

bool read_cpu_sample(CpuSample& out) {
    std::ifstream ifs("/proc/stat");
    if (!ifs) {
        return false;
    }
    std::string line;
    if (!std::getline(ifs, line) || !line.starts_with("cpu ")) {
        return false;
    }
    std::istringstream iss(line);
    std::string tag;
    iss >> tag;

    std::uint64_t vals[8]{};
    int count = 0;
    while (count < 8 && (iss >> vals[count])) {
        ++count;
    }
    if (count < 4) {
        return false;
    }

    // user, nice, system, idle, iowait, irq, softirq, steal
    const std::uint64_t idle = vals[3] + vals[4];
    std::uint64_t total = 0;
    for (int i = 0; i < count; ++i) {
        total += vals[i];
    }
    out.idle = idle;
    out.total = total;
    return true;
}

#else

bool read_cpu_sample(CpuSample&) noexcept {
    return false;
}

#endif

[[nodiscard]] std::int32_t compute_usage_percent(
    const CpuSample& prev, const CpuSample& curr) noexcept {
    if (curr.total <= prev.total) {
        return -1;
    }
    const std::uint64_t deltaTotal = curr.total - prev.total;
    const std::uint64_t deltaIdle = (curr.idle >= prev.idle) ? (curr.idle - prev.idle) : 0ULL;
    const std::uint64_t busy = (deltaTotal > deltaIdle) ? (deltaTotal - deltaIdle) : 0ULL;
    const double pct = 100.0 * static_cast<double>(busy) / static_cast<double>(deltaTotal);
    const auto rounded = static_cast<std::int32_t>(std::llround(pct));
    return std::clamp<std::int32_t>(rounded, 0, 100);
}

std::int32_t fnGetCpuUsges() {
    static std::mutex s_mtx;
    static bool s_hasPrev = false;
    static CpuSample s_prev{};

    CpuSample first{};
    if (!read_cpu_sample(first)) {
        return -1;
    }

    {
        std::lock_guard<std::mutex> lock(s_mtx);
        if (s_hasPrev && first.total > s_prev.total) {
            const CpuSample base = s_prev;
            s_prev = first;
            return compute_usage_percent(base, first);
        }
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CpuSample second{};
    if (!read_cpu_sample(second)) {
        return -1;
    }
    {
        std::lock_guard<std::mutex> lock(s_mtx);
        s_prev = second;
        s_hasPrev = true;
    }
    return compute_usage_percent(first, second);
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 18, eapi_fnGetCpuUsges, fnGetCpuUsges,
    (edk::command_desc{"取CPU占用率", "GetCpuUsges",
        "取当前CPU占用率。成功返回CPU占用率；失败返回-1。Win98系统下使用本方法取得的数值可能会有误。", 1,
        edk::cmd_state_cross()}))
