#pragma once

#include "library.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace edk_lib::spec {

namespace text_detail {

[[nodiscard]] std::string localized_literal(
    std::wstring_view wide_win,
    std::string_view utf8_posix);

[[nodiscard]] std::size_t next_char_step(std::string_view s, std::size_t pos) noexcept;

[[nodiscard]] std::string format_params_text(
    const edk::abi::mdata_inf* args, std::int32_t argc, bool quote_text);

[[nodiscard]] bool get_indexed_param_text(
    const edk::abi::mdata_inf* args,
    std::int32_t argc,
    std::size_t one_based_index,
    std::string& out);

} // namespace text_detail

// 取文本替换标记快照
struct get_text_settings {
    std::string double_quote;
    std::string cn_left_quote;
    std::string cn_right_quote;
    std::string text_prefix;
};

[[nodiscard]] get_text_settings get_text_settings_snapshot();

// 命令 13：取文本_属性设置
[[nodiscard]] bool set_text_settings(
    std::optional<std::string_view> double_quote,
    std::optional<std::string_view> cn_left_quote,
    std::optional<std::string_view> cn_right_quote,
    std::optional<std::string_view> text_prefix);

// 命令 4：调试输出
void trace_params(const edk::abi::mdata_inf* args, std::int32_t argc);

// 命令 5：验证（含零值判定）
[[nodiscard]] bool is_verify_zero_value(const edk::abi::mdata_inf& arg) noexcept;
void verify_params(const edk::abi::mdata_inf* args, std::int32_t argc);

// 命令 12：取文本
[[nodiscard]] std::string format_get_text(
    const edk::abi::mdata_inf* args, std::int32_t argc);

} // namespace edk_lib::spec
