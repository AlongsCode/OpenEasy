#include "../library.hpp"

#include <string>

#if defined(_WIN32)
#include <cwchar>
#include <winspool.h>
#elif defined(__linux__)
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>
#endif

// 命令 86「取默认打印机」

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

std::string fnGetPrinterName() {
#if defined(_WIN32)
    DWORD needed = 0;
    ::GetDefaultPrinterW(nullptr, &needed);
    if (needed == 0) {
        return {};
    }
    std::wstring buf(needed, L'\0');
    if (!::GetDefaultPrinterW(buf.data(), &needed)) {
        return {};
    }
    const std::size_t len = std::wcslen(buf.c_str());
    return edk::os::from_wide(std::wstring_view(buf.data(), len));

#elif defined(__linux__)
    if (FILE* fp = ::popen("LC_ALL=C lpstat -d 2>/dev/null", "r")) {
        std::string found;
        auto processLine = [&](std::string_view sv) {
            if (!found.empty()) {
                return;
            }
            const std::size_t colon = sv.find(':');
            if (colon != std::string_view::npos) {
                const std::string_view name = trimView(sv.substr(colon + 1));
                if (!name.empty()) {
                    found.assign(name);
                }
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
        if (!found.empty()) {
            return found;
        }
    }

    if (const char* lpdest = std::getenv("LPDEST"); lpdest && lpdest[0] != '\0') {
        return std::string(lpdest);
    }
    if (const char* printer = std::getenv("PRINTER"); printer && printer[0] != '\0') {
        return std::string(printer);
    }

    std::ifstream ifs("/etc/cups/printers.conf");
    std::string line;
    while (std::getline(ifs, line)) {
        std::string_view sv = trimView(line);
        constexpr std::string_view kDefaultPrinter = "<DefaultPrinter ";
        if (sv.size() > kDefaultPrinter.size() &&
            sv.substr(0, kDefaultPrinter.size()) == kDefaultPrinter) {
            std::string_view name = sv.substr(kDefaultPrinter.size());
            if (!name.empty() && name.back() == '>') {
                name.remove_suffix(1);
            }
            name = trimView(name);
            if (!name.empty()) {
                return std::string(name);
            }
        }
    }
    return {};

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 86, eapi_fnGetPrinterName, fnGetPrinterName,
    (edk::command_desc{"取默认打印机", "GetDefaultPrinter",
        "取系统默认打印机。成功返回默认打印机名称，失败返回空。", 1,
        edk::cmd_state_cross()}))
