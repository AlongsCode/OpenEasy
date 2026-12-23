#include "../library.hpp"

#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <winspool.h>
#elif defined(__linux__)
#include <cctype>
#include <cstdio>
#include <fstream>
#include <string_view>
#include <unordered_set>
#endif

// 命令 85「取打印机列表」

namespace {

#if defined(__linux__)
std::string_view trimView(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}
#endif

std::vector<std::string> fnGetPrinterList() {
    std::vector<std::string> result;

#if defined(_WIN32)
    DWORD needed = 0;
    DWORD returned = 0;
    const DWORD flags = PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS;
    if (::EnumPrintersW(flags, nullptr, 1, nullptr, 0, &needed, &returned)) {
        return result;
    }
    if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed == 0) {
        return result;
    }

    std::vector<std::uint8_t> buffer(needed);
    if (!::EnumPrintersW(flags, nullptr, 1, buffer.data(), needed, &needed, &returned)) {
        return result;
    }

    const auto* infoList = reinterpret_cast<const PRINTER_INFO_1W*>(buffer.data());
    result.reserve(returned);
    for (DWORD i = 0; i < returned; ++i) {
        if (infoList[i].pName && infoList[i].pName[0] != L'\0') {
            result.push_back(edk::os::from_wide(infoList[i].pName));
        }
    }

#elif defined(__linux__)
    std::unordered_set<std::string> seen;

    if (FILE* fp = ::popen("LC_ALL=C lpstat -a 2>/dev/null", "r")) {
        auto processLine = [&](std::string_view sv) {
            const std::string_view trimmed = trimView(sv);
            if (trimmed.empty()) {
                return;
            }
            std::size_t end = 0;
            while (end < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[end]))) {
                ++end;
            }
            std::string name(trimmed.substr(0, end));
            if (!name.empty() && seen.insert(name).second) {
                result.push_back(std::move(name));
            }
        };

        char buf[512];
        std::string line;
        while (std::fgets(buf, sizeof(buf), fp)) {
            line.append(buf);
            if (!line.empty() && line.back() != '\n') {
                continue;
            }
            processLine(line);
            line.clear();
        }
        if (!line.empty()) {
            processLine(line);
        }
        ::pclose(fp);
    }

    if (result.empty()) {
        std::ifstream ifs("/etc/cups/printers.conf");
        std::string line;
        while (std::getline(ifs, line)) {
            std::string_view sv = trimView(line);
            constexpr std::string_view kPrinter = "<Printer ";
            constexpr std::string_view kDefaultPrinter = "<DefaultPrinter ";
            std::string_view nameView;
            if (sv.size() > kPrinter.size() && sv.substr(0, kPrinter.size()) == kPrinter) {
                nameView = sv.substr(kPrinter.size());
            } else if (sv.size() > kDefaultPrinter.size() &&
                       sv.substr(0, kDefaultPrinter.size()) == kDefaultPrinter) {
                nameView = sv.substr(kDefaultPrinter.size());
            } else {
                continue;
            }
            if (!nameView.empty() && nameView.back() == '>') {
                nameView.remove_suffix(1);
            }
            nameView = trimView(nameView);
            if (!nameView.empty()) {
                std::string name(nameView);
                if (seen.insert(name).second) {
                    result.push_back(std::move(name));
                }
            }
        }
    }
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 85, eapi_fnGetPrinterList, fnGetPrinterList,
    (edk::command_desc{"取打印机列表", "GetPrinterList",
        "枚举系统打印机列表。", 1,
        edk::cmd_state_cross(abi::CommandState::ReturnArray)}))
