#pragma once

// 终端交互：读取密码（不回显）。
//
// Windows 用 _getwch 逐字符读取（支持退格、忽略 Ctrl+C 之前的残留），返回 UTF-8。
// 其他平台退化为从 stdin 读一行（不回显需要 termios，先不引入，CLI 会提示）。

#include <string>
#include <string_view>

namespace easyc::util {

[[nodiscard]] std::string PromptPassword(std::string_view prompt);

}  // namespace easyc::util
