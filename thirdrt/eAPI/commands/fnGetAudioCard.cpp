#include "../library.hpp"

#include <string>

#if defined(_WIN32)
#include <mmsystem.h>
#elif defined(__linux__)
#include <fstream>
#include <string_view>
#endif

// 命令 20「取声卡名称」

namespace {

#if defined(__linux__)
[[nodiscard]] std::string trim_line(std::string_view sv) {
    const auto first = sv.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = sv.find_last_not_of(" \t\r\n");
    return std::string(sv.substr(first, last - first + 1));
}
#endif

std::string fnGetAudioCard() {
#if defined(_WIN32)
    if (::waveOutGetNumDevs() == 0) {
        return {};
    }
    WAVEOUTCAPSW caps{};
    if (::waveOutGetDevCapsW(0, &caps, sizeof(caps)) != MMSYSERR_NOERROR) {
        return {};
    }
    return edk::os::from_wide(caps.szPname);

#elif defined(__linux__)
    {
        std::ifstream ifs("/proc/asound/cards");
        std::string line;
        while (std::getline(ifs, line)) {
            if (line.find("no soundcards") != std::string::npos) {
                return {};
            }
            const auto pos = line.find("]:");
            if (pos != std::string::npos) {
                std::string name = trim_line(std::string_view(line).substr(pos + 2));
                if (!name.empty()) {
                    return name;
                }
            }
        }
    }
    {
        std::ifstream ifs("/sys/class/sound/card0/id");
        std::string line;
        if (ifs && std::getline(ifs, line)) {
            return trim_line(line);
        }
    }
    return {};

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 20, eapi_fnGetAudioCard, fnGetAudioCard,
    (edk::command_desc{"取声卡名称", "GetAudioCard",
        "取系统声卡名称，失败返回空。", 1, edk::cmd_state_cross()}))
