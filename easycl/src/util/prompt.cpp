#include "easyc/util/prompt.hpp"

#include <iostream>

#if defined(_WIN32)
#include <conio.h>
#include <io.h>
#include <cstdio>

#include "easyc/util/text.hpp"
#endif

namespace easyc::util {

#if defined(_WIN32)

std::string PromptPassword(std::string_view prompt) {
    // 非交互环境直接返回空，避免卡死等待输入。
    if (!::_isatty(::_fileno(stdin)))
        return {};
    std::cerr << prompt;
    std::cerr.flush();

    std::wstring input;
    for (;;) {
        const wchar_t ch = static_cast<wchar_t>(::_getwch());
        if (ch == L'\r') {
            std::cerr << '\n';
            break;
        }
        if (ch == 0x08) {  // 退格
            if (!input.empty()) {
                input.pop_back();
                std::cerr << "\b \b";
            }
            continue;
        }
        if (ch == 0x03) {  // Ctrl+C：放弃输入
            input.clear();
            std::cerr << '\n';
            break;
        }
        if (ch == 0 || ch == 0xE0) {  // 功能键前缀，吞掉后续字节
            ::_getwch();
            continue;
        }
        if (ch < 0x20)
            continue;
        input.push_back(ch);
        std::cerr << '*';  // 只回显掩码
    }
    return text::WideToUtf8(input);
}

#else

#include <unistd.h>

std::string PromptPassword(std::string_view prompt) {
    if (!::isatty(::fileno(stdin)))
        return {};
    std::cerr << prompt;
    std::cerr.flush();
    std::string line;
    if (!std::getline(std::cin, line))
        return {};
    return line;
}

#endif

}  // namespace easyc::util
