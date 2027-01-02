#pragma once

#include <string>

namespace easycore_ide {

/// 暗色主题设计变量（三级中性炭黑灰阶 + 紫色强调）
extern const char* const kEasyCoreDarkVars;

/// 亮色主题设计变量（中性浅灰白底 + 紫色强调）
extern const char* const kEasyCoreLightVars;

/// 面板与模态 JSON 对话框共享的样式规则集（由 :root 变量驱动，暗色与亮色共用）
extern const char* const kEasyCoreSharedRules;

/// 当前活跃主题模式（供全部面板与独立模态对话框同步）
bool& active_light_theme();

/// 拼装暗色或亮色完整 CSS 文本
const std::string& easycore_theme_css(bool light);

/// 返回当前活跃主题的完整 CSS C 字符串
const char* current_theme_css();

} // namespace easycore_ide
