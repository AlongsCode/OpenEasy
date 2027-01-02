#pragma once

#include <edk.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace edk_lib::console {

namespace abi = edk::abi;

// x86 沿用 sdt_int 兼容旧版 ABI，x64 扩展为 sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// ConsoleColor (1..16) -> Win32 4-bit 控制台颜色属性（默认 7 银白），与原版 GetWinConsoleFontColor 一致。
inline constexpr std::array<std::uint8_t, 16> kWinColorTable = {
    0u,  // 1  黑色
    4u,  // 2  红褐
    2u,  // 3  墨绿
    6u,  // 4  褐绿
    1u,  // 5  藏青
    5u,  // 6  紫红
    3u,  // 7  深青
    7u,  // 8  银白
    8u,  // 9  灰色
    12u, // 10 红色
    10u, // 11 绿色
    14u, // 12 黄色
    9u,  // 13 蓝色
    13u, // 14 品红
    11u, // 15 艳青
    15u, // 16 白色
};

[[nodiscard]] constexpr std::uint16_t win_fg_color(std::int32_t color) noexcept {
    if (color >= 1 && color <= 16) {
        return static_cast<std::uint16_t>(kWinColorTable[static_cast<std::size_t>(color - 1)]);
    }
    return 7u;
}

[[nodiscard]] constexpr std::uint16_t win_bg_color(std::int32_t color) noexcept {
    return static_cast<std::uint16_t>(win_fg_color(color) << 4u);
}

[[nodiscard]] constexpr std::uint16_t win_color_attr(std::int32_t fg, std::int32_t bg) noexcept {
    return static_cast<std::uint16_t>(win_fg_color(fg) | win_bg_color(bg));
}

[[nodiscard]] constexpr int ansi_fg_sgr(std::int32_t color) noexcept {
    if (color >= 1 && color <= 8) {
        return 30 + (color - 1);
    }
    if (color >= 9 && color <= 16) {
        return 90 + (color - 9);
    }
    return 37;
}

[[nodiscard]] constexpr int ansi_bg_sgr(std::int32_t color) noexcept {
    if (color >= 1 && color <= 8) {
        return 40 + (color - 1);
    }
    if (color >= 9 && color <= 16) {
        return 100 + (color - 9);
    }
    return 47;
}

struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct Console {
#ifdef _WIN32
    HANDLE input  = INVALID_HANDLE_VALUE;
    HANDLE output = INVALID_HANDLE_VALUE;
#else
    int          in_fd          = STDIN_FILENO;
    int          out_fd         = STDOUT_FILENO;
    std::int32_t cursor_x       = 0;
    std::int32_t cursor_y       = 0;
    bool         cursor_visible = true;
#endif
    Console() noexcept;
};

// ABI 参数与结果辅助函数
void set_bool_result(abi::mdata_inf* result, bool value) noexcept;
void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept;
void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept;

[[nodiscard]] std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val = 0) noexcept;
[[nodiscard]] bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept;
[[nodiscard]] std::optional<Point> get_opt_point(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t x_idx, std::int32_t y_idx) noexcept;
bool write_out_int(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept;

namespace detail {

[[nodiscard]] edk::object_box<Console>* get_console_box(abi::mdata_inf* args, std::int32_t argc) noexcept;
[[nodiscard]] Console* get_console(abi::mdata_inf* args, std::int32_t argc) noexcept;

#ifdef _WIN32

[[nodiscard]] bool is_valid_handle(HANDLE h) noexcept;
[[nodiscard]] bool is_console_handle(HANDLE h) noexcept;
[[nodiscard]] bool to_coord(Point p, COORD& out) noexcept;
bool write_file_all(HANDLE h, std::string_view bytes) noexcept;
bool write_console_wide_all(HANDLE h, std::wstring_view wide) noexcept;
bool write_output_text(HANDLE h, std::string_view text);
void consume_paired_lf_win(HANDLE h) noexcept;
std::size_t read_multibyte_tail_win(HANDLE h, char first, char out_seq[4]) noexcept;

struct ConsoleModeGuard {
    HANDLE handle   = INVALID_HANDLE_VALUE;
    DWORD  old_mode = 0;
    bool   active   = false;

    ConsoleModeGuard(HANDLE h, DWORD mode) noexcept;
    ConsoleModeGuard(const ConsoleModeGuard&)            = delete;
    ConsoleModeGuard& operator=(const ConsoleModeGuard&) = delete;
    ~ConsoleModeGuard() noexcept;
};

struct ConsoleStateGuard {
    HANDLE handle         = INVALID_HANDLE_VALUE;
    WORD   old_attr       = 0;
    COORD  old_cursor     = {0, 0};
    bool   restore_attr   = false;
    bool   restore_cursor = false;

    ConsoleStateGuard(HANDLE h, WORD attr, COORD cursor, bool do_attr, bool do_cursor) noexcept;
    ConsoleStateGuard(const ConsoleStateGuard&)            = delete;
    ConsoleStateGuard& operator=(const ConsoleStateGuard&) = delete;
    void dismiss() noexcept;
    ~ConsoleStateGuard() noexcept;
};

#else // !_WIN32

bool write_fd_all(int fd, std::string_view data) noexcept;
bool write_ansi_cup(int fd, std::int32_t x, std::int32_t y) noexcept;
bool write_ansi_sgr_fg_bg(int fd, std::int32_t fg, std::int32_t bg) noexcept;
bool write_ansi_sgr_bg(int fd, std::int32_t bg) noexcept;
void advance_tracked_cursor(Console& c, std::string_view text) noexcept;
bool query_dsr_cursor(int in_fd, int out_fd, std::int32_t& out_x, std::int32_t& out_y) noexcept;
bool read_one_byte_posix(int fd, char& out_ch) noexcept;

struct TermiosGuard {
    int            fd     = -1;
    struct termios old_t  = {};
    bool           active = false;

    TermiosGuard() noexcept = default;
    TermiosGuard(int f, const struct termios& t) noexcept;
    TermiosGuard(const TermiosGuard&)            = delete;
    TermiosGuard& operator=(const TermiosGuard&) = delete;
    ~TermiosGuard() noexcept;
};

#endif // _WIN32

} // namespace detail

// 导出命令实现 (0..11)
void cmd_construct(abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_free(abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_clear(abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_input(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_output(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_set_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_get_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_get_screen_size(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_set_cursor_visible(
    abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc, bool visible) noexcept;
void cmd_fill_back_color(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;
void cmd_fill_char(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept;

} // namespace edk_lib::console
