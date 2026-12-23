#pragma once

#include <edk.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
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
#include <cerrno>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace edk_lib::console {

namespace abi = edk::abi;

// x86 沿用 sdt_int 兼容旧版 ABI，x64 扩展为 sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

// ConsoleColor (1..16) -> Win32 4-bit console color attribute (default: 7 银白)
// Matches original `console.fne` / `console_static.lib` `GetWinConsoleFontColor`.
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

// ============================================================================
// 2. Console Object State
// ============================================================================

struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct Console {
#ifdef _WIN32
    HANDLE input  = INVALID_HANDLE_VALUE;
    HANDLE output = INVALID_HANDLE_VALUE;

    Console() noexcept
        : input(::GetStdHandle(STD_INPUT_HANDLE)),
          output(::GetStdHandle(STD_OUTPUT_HANDLE)) {}
#else
    int          in_fd          = STDIN_FILENO;
    int          out_fd         = STDOUT_FILENO;
    std::int32_t cursor_x       = 0;
    std::int32_t cursor_y       = 0;
    bool         cursor_visible = true;

    Console() noexcept = default;
#endif
};

// ============================================================================
// 3. ABI Parameter, Result & Object-Box Helpers
// ============================================================================

inline void set_bool_result(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

inline void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

inline void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text(sv);
    }
}

[[nodiscard]] inline std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val = 0) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_int;
}

[[nodiscard]] inline bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_bool != 0;
}

[[nodiscard]] inline std::optional<Point> get_opt_point(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t x_idx, std::int32_t y_idx) noexcept {
    if (!args || x_idx < 0 || y_idx < 0 || x_idx >= argc || y_idx >= argc) {
        return std::nullopt;
    }
    if (args[x_idx].m_dtDataType == abi::sdt_null || args[y_idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return Point{args[x_idx].m_int, args[y_idx].m_int};
}

inline bool write_out_int(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pInt) {
        return false;
    }
    *args[idx].m_pInt = value;
    return true;
}

namespace detail {

[[nodiscard]] inline edk::object_box<Console>* get_console_box(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    auto& self_arg = args[0];
    if ((self_arg.m_dtDataType & abi::dt_is_var) != 0u) {
        return (self_arg.m_ppCompoundData && *self_arg.m_ppCompoundData)
            ? static_cast<edk::object_box<Console>*>(*self_arg.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<edk::object_box<Console>*>(self_arg.m_pCompoundData);
}

[[nodiscard]] inline Console* get_console(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = get_console_box(args, argc);
    return box ? box->ptr : nullptr;
}

#ifdef _WIN32

[[nodiscard]] inline bool is_valid_handle(HANDLE h) noexcept {
    return h != nullptr && h != INVALID_HANDLE_VALUE;
}

[[nodiscard]] inline bool is_console_handle(HANDLE h) noexcept {
    if (!is_valid_handle(h)) {
        return false;
    }
    DWORD mode = 0;
    return ::GetConsoleMode(h, &mode) != FALSE;
}

[[nodiscard]] inline bool to_coord(Point p, COORD& out) noexcept {
    if (p.x < 0 || p.y < 0 ||
        p.x > (std::numeric_limits<SHORT>::max)() ||
        p.y > (std::numeric_limits<SHORT>::max)()) {
        return false;
    }
    out.X = static_cast<SHORT>(p.x);
    out.Y = static_cast<SHORT>(p.y);
    return true;
}

inline bool write_file_all(HANDLE h, std::string_view bytes) noexcept {
    if (!is_valid_handle(h)) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining = bytes.size() - offset;
        const DWORD chunk = static_cast<DWORD>((std::min)(
            remaining, static_cast<std::size_t>(0x40000000u)));
        DWORD written = 0;
        if (!::WriteFile(h, bytes.data() + offset, chunk, &written, nullptr)) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

inline bool write_console_wide_all(HANDLE h, std::wstring_view wide) noexcept {
    if (!is_valid_handle(h)) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < wide.size()) {
        // Chunk to <= 16384 UTF-16 units to stay well under legacy ConHost buffer limits.
        const std::size_t remaining = wide.size() - offset;
        const DWORD chunk = static_cast<DWORD>((std::min)(remaining, std::size_t{16384u}));
        DWORD written = 0;
        if (!::WriteConsoleW(h, wide.data() + offset, chunk, &written, nullptr)) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

inline bool write_output_text(HANDLE h, std::string_view text) {
    if (!is_valid_handle(h)) {
        return false;
    }
    if (text.empty()) {
        return true;
    }
    if (is_console_handle(h)) {
        const std::wstring wide = edk::os::to_wide(text);
        if (!wide.empty()) {
            return write_console_wide_all(h, wide);
        }
        return true;
    }
    return write_file_all(h, text);
}

struct ConsoleModeGuard {
    HANDLE handle   = INVALID_HANDLE_VALUE;
    DWORD  old_mode = 0;
    bool   active   = false;

    ConsoleModeGuard(HANDLE h, DWORD mode) noexcept
        : handle(h), old_mode(mode), active(true) {}

    ConsoleModeGuard(const ConsoleModeGuard&)            = delete;
    ConsoleModeGuard& operator=(const ConsoleModeGuard&) = delete;

    ~ConsoleModeGuard() noexcept {
        if (active && is_valid_handle(handle)) {
            ::SetConsoleMode(handle, old_mode);
        }
    }
};

struct ConsoleStateGuard {
    HANDLE handle         = INVALID_HANDLE_VALUE;
    WORD   old_attr       = 0;
    COORD  old_cursor     = {0, 0};
    bool   restore_attr   = false;
    bool   restore_cursor = false;

    ConsoleStateGuard(HANDLE h, WORD attr, COORD cursor, bool do_attr, bool do_cursor) noexcept
        : handle(h), old_attr(attr), old_cursor(cursor),
          restore_attr(do_attr), restore_cursor(do_cursor) {}

    ConsoleStateGuard(const ConsoleStateGuard&)            = delete;
    ConsoleStateGuard& operator=(const ConsoleStateGuard&) = delete;

    void dismiss() noexcept {
        restore_attr   = false;
        restore_cursor = false;
    }

    ~ConsoleStateGuard() noexcept {
        if (!is_valid_handle(handle)) {
            return;
        }
        if (restore_cursor) {
            ::SetConsoleCursorPosition(handle, old_cursor);
        }
        if (restore_attr) {
            ::SetConsoleTextAttribute(handle, old_attr);
        }
    }
};

inline void consume_paired_lf_win(HANDLE h) noexcept {
    const DWORD ftype = ::GetFileType(h);
    if (ftype == FILE_TYPE_PIPE) {
        char next_ch = 0;
        DWORD peeked = 0;
        DWORD avail  = 0;
        if (::PeekNamedPipe(h, &next_ch, 1, &peeked, &avail, nullptr) &&
            peeked == 1 && next_ch == '\n') {
            DWORD consumed = 0;
            ::ReadFile(h, &next_ch, 1, &consumed, nullptr);
        }
    } else if (ftype == FILE_TYPE_DISK) {
        char next_ch = 0;
        DWORD nread = 0;
        if (::ReadFile(h, &next_ch, 1, &nread, nullptr) && nread == 1 && next_ch != '\n') {
            LARGE_INTEGER back{};
            back.QuadPart = -1;
            ::SetFilePointerEx(h, back, nullptr, FILE_CURRENT);
        }
    }
}

inline std::size_t read_multibyte_tail_win(HANDLE h, char first, char out_seq[4]) noexcept {
    out_seq[0] = first;
    std::size_t seq_len = 1;
    const UINT cp = edk::os::runtime_code_page();
    if (cp == CP_UTF8) {
        const std::size_t lead_w = edk::text::utf8_lead_width(static_cast<std::uint8_t>(first));
        if (lead_w >= 2 && lead_w <= 4) {
            for (std::size_t k = 1; k < lead_w; ++k) {
                char cont = 0;
                DWORD nread = 0;
                if (!::ReadFile(h, &cont, 1, &nread, nullptr) || nread == 0) {
                    break;
                }
                out_seq[seq_len++] = cont;
            }
        }
    } else if (::IsDBCSLeadByteEx(cp, static_cast<BYTE>(first)) != FALSE) {
        char trail = 0;
        DWORD nread = 0;
        if (::ReadFile(h, &trail, 1, &nread, nullptr) && nread == 1) {
            out_seq[seq_len++] = trail;
        }
    }
    return seq_len;
}

#else // !_WIN32

inline bool write_fd_all(int fd, std::string_view data) noexcept {
    if (fd < 0) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        offset += static_cast<std::size_t>(n);
    }
    return true;
}

inline bool write_ansi_cup(int fd, std::int32_t x, std::int32_t y) noexcept {
    char buf[48];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%d;%dH", y + 1, x + 1);
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

inline bool write_ansi_sgr_fg_bg(int fd, std::int32_t fg, std::int32_t bg) noexcept {
    char buf[32];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%d;%dm", ansi_fg_sgr(fg), ansi_bg_sgr(bg));
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

inline bool write_ansi_sgr_bg(int fd, std::int32_t bg) noexcept {
    char buf[24];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%dm", ansi_bg_sgr(bg));
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

inline void advance_tracked_cursor(Console& c, std::string_view text) noexcept {
    std::size_t pos = 0;
    while (pos < text.size()) {
        const unsigned char b = static_cast<unsigned char>(text[pos]);
        if (b == '\n') {
            c.cursor_x = 0;
            ++c.cursor_y;
            ++pos;
        } else if (b == '\r') {
            c.cursor_x = 0;
            ++pos;
        } else if (b == '\b') {
            if (c.cursor_x > 0) {
                --c.cursor_x;
            }
            ++pos;
        } else if (b == '\t') {
            c.cursor_x = (c.cursor_x + 8) & ~7;
            ++pos;
        } else {
            const std::size_t w = edk::text::utf8_char_bytes(text, pos);
            pos += (w > 0 ? w : 1);
            ++c.cursor_x;
        }
    }
}

struct TermiosGuard {
    int            fd     = -1;
    struct termios old_t  = {};
    bool           active = false;

    TermiosGuard() noexcept = default;
    TermiosGuard(int f, const struct termios& t) noexcept : fd(f), old_t(t), active(true) {}

    TermiosGuard(const TermiosGuard&)            = delete;
    TermiosGuard& operator=(const TermiosGuard&) = delete;

    ~TermiosGuard() noexcept {
        if (active && fd >= 0) {
            ::tcsetattr(fd, TCSANOW, &old_t);
        }
    }
};

// Query ANSI DSR cursor position (\x1b[6n -> \x1b[row;colR), converting 1-based to 0-based.
inline bool query_dsr_cursor(int in_fd, int out_fd, std::int32_t& out_x, std::int32_t& out_y) noexcept {
    if (in_fd < 0 || out_fd < 0 || !::isatty(in_fd) || !::isatty(out_fd)) {
        return false;
    }
    struct termios old_t{};
    if (::tcgetattr(in_fd, &old_t) != 0) {
        return false;
    }
    TermiosGuard guard(in_fd, old_t);
    struct termios raw = old_t;
    raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
    raw.c_cc[VMIN]  = 0;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(in_fd, TCSANOW, &raw) != 0) {
        return false;
    }
    if (!write_fd_all(out_fd, "\x1b[6n")) {
        return false;
    }

    char resp[64]{};
    std::size_t len = 0;
    std::size_t scanned = 0;
    constexpr std::size_t kMaxScan = 128;
    bool got_esc = false;
    while (len + 1 < sizeof(resp) && scanned < kMaxScan) {
        struct pollfd pfd{};
        pfd.fd     = in_fd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, 50);
        if (pr <= 0) {
            break;
        }
        char ch = 0;
        const ssize_t n = ::read(in_fd, &ch, 1);
        if (n <= 0) {
            break;
        }
        ++scanned;
        if (!got_esc) {
            if (ch == '\x1b') {
                got_esc = true;
                resp[len++] = ch;
            }
            continue;
        }
        resp[len++] = ch;
        if (ch == 'R') {
            break;
        }
    }
    resp[len] = '\0';

    int row = 0;
    int col = 0;
    if (len >= 6 && resp[0] == '\x1b' && resp[1] == '[' && resp[len - 1] == 'R') {
        std::size_t idx = 2;
        auto parse_pos_int = [&](int& out) noexcept -> bool {
            if (idx >= len || resp[idx] < '0' || resp[idx] > '9') {
                return false;
            }
            int v = 0;
            while (idx < len && resp[idx] >= '0' && resp[idx] <= '9') {
                const int d = resp[idx++] - '0';
                if (v > (std::numeric_limits<int>::max() - d) / 10) {
                    return false;
                }
                v = v * 10 + d;
            }
            out = v;
            return true;
        };
        if (parse_pos_int(row) && idx < len && resp[idx++] == ';' &&
            parse_pos_int(col) && idx == len - 1 && row >= 1 && col >= 1) {
            out_x = static_cast<std::int32_t>(col - 1);
            out_y = static_cast<std::int32_t>(row - 1);
            return true;
        }
    }
    return false;
}

inline bool read_one_byte_posix(int fd, char& out_ch) noexcept {
    for (;;) {
        const ssize_t n = ::read(fd, &out_ch, 1);
        if (n == 1) {
            return true;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
}

#endif // _WIN32

} // namespace detail

// ============================================================================
// 4. Command Implementations (0..11)
// ============================================================================

// 命令 0「构造」
inline void cmd_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = detail::get_console_box(args, argc);
    if (!box) {
        return;
    }
    box->ptr = nullptr;
    try {
        box->ptr = new Console();
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in console constructor");
    }
}

// 命令 1「析构」
inline void cmd_free(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = detail::get_console_box(args, argc);
    if (!box) {
        return;
    }
    if (box->ptr) {
        delete box->ptr;
        box->ptr = nullptr;
    }
}

// 命令 2「清屏」
inline void cmd_clear(abi::mdata_inf* args, std::int32_t argc) noexcept {
    Console* c = detail::get_console(args, argc);
#ifdef _WIN32
    HANDLE h = (c && detail::is_valid_handle(c->output))
        ? c->output
        : ::GetStdHandle(STD_OUTPUT_HANDLE);
    if (!detail::is_console_handle(h)) {
        return;
    }
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!::GetConsoleScreenBufferInfo(h, &csbi)) {
        return;
    }
    if (csbi.dwSize.X <= 0 || csbi.dwSize.Y <= 0) {
        return;
    }
    const DWORD cell_count =
        static_cast<DWORD>(csbi.dwSize.X) * static_cast<DWORD>(csbi.dwSize.Y);
    const COORD home{0, 0};
    DWORD written = 0;
    ::FillConsoleOutputCharacterW(h, L' ', cell_count, home, &written);
    ::FillConsoleOutputAttribute(h, csbi.wAttributes, cell_count, home, &written);
    ::SetConsoleCursorPosition(h, home);
#else
    const int fd = c ? c->out_fd : STDOUT_FILENO;
    if (fd >= 0 && ::isatty(fd)) {
        (void)detail::write_fd_all(fd, "\x1b[2J\x1b[H");
    }
    if (c) {
        c->cursor_x = 0;
        c->cursor_y = 0;
    }
#endif
}

// 命令 3「输入」
inline void cmd_input(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    try {
        Console* c = detail::get_console(args, argc);
        if (!c) {
            set_text_result(result, {});
            return;
        }

        const auto point        = get_opt_point(args, argc, 1, 2);
        const bool save_cursor  = get_bool_arg(args, argc, 3, false);
        const bool echo         = get_bool_arg(args, argc, 4, true);
        const bool has_mask     = echo && args && argc > 5 && args[5].m_dtDataType != abi::sdt_null;
        const std::string_view mask = (has_mask && args[5].m_pText)
            ? std::string_view(args[5].m_pText)
            : std::string_view{};
        const bool line_mode    = get_bool_arg(args, argc, 6, true);
        const std::int32_t max_len = get_int_arg(args, argc, 7, 1024);

        if (line_mode && max_len <= 0) {
            set_text_result(result, {});
            return;
        }

#ifdef _WIN32
        if (!detail::is_valid_handle(c->input)) {
            set_text_result(result, {});
            return;
        }

        const bool out_is_console = detail::is_console_handle(c->output);
        CONSOLE_SCREEN_BUFFER_INFO csbi{};
        bool has_csbi = false;
        if (out_is_console) {
            has_csbi = (::GetConsoleScreenBufferInfo(c->output, &csbi) != FALSE);
            if (point.has_value()) {
                COORD target{};
                if (!detail::to_coord(*point, target) ||
                    !::SetConsoleCursorPosition(c->output, target)) {
                    set_text_result(result, {});
                    return;
                }
            }
        }

        detail::ConsoleStateGuard cursor_guard(
            c->output, csbi.wAttributes, csbi.dwCursorPosition,
            false, save_cursor && has_csbi);

        std::string collected;
        if (line_mode) {
            collected.reserve(static_cast<std::size_t>((std::min)(max_len, 4096)));
        }

        const std::size_t max_bytes = line_mode ? static_cast<std::size_t>(max_len) : 0u;
        if (detail::is_console_handle(c->input)) {
            DWORD old_mode = 0;
            if (!::GetConsoleMode(c->input, &old_mode)) {
                set_text_result(result, {});
                return;
            }
            detail::ConsoleModeGuard mode_guard(c->input, old_mode);
            const DWORD raw_mode = old_mode & ~static_cast<DWORD>(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
            ::SetConsoleMode(c->input, raw_mode);

            for (;;) {
                wchar_t wbuf[2]{};
                DWORD nread = 0;
                if (!::ReadConsoleW(c->input, &wbuf[0], 1, &nread, nullptr) || nread == 0) {
                    break;
                }
                std::size_t wlen = 1;
                if (wbuf[0] == L'\x1a') { // Ctrl+Z EOF
                    break;
                }
                if (line_mode && (wbuf[0] == L'\r' || wbuf[0] == L'\n')) {
                    if (out_is_console) {
                        (void)detail::write_console_wide_all(c->output, L"\r\n");
                    } else if (detail::is_valid_handle(c->output)) {
                        (void)detail::write_file_all(c->output, "\n");
                    }
                    break;
                }
                if (wbuf[0] >= 0xD800u && wbuf[0] <= 0xDBFFu) {
                    wchar_t low = 0;
                    DWORD nread2 = 0;
                    if (::ReadConsoleW(c->input, &low, 1, &nread2, nullptr) && nread2 == 1) {
                        wbuf[1] = low;
                        wlen = 2;
                    }
                }

                const std::wstring_view wsv(wbuf, wlen);
                const std::string encoded = edk::os::from_wide(wsv);
                if (line_mode && !encoded.empty() && collected.size() + encoded.size() > max_bytes) {
                    if (collected.empty()) {
                        collected.append(encoded.data(), max_bytes);
                    }
                    break;
                }
                collected.append(encoded);

                if (echo) {
                    if (has_mask) {
                        (void)detail::write_output_text(c->output, mask);
                    } else if (out_is_console) {
                        (void)detail::write_console_wide_all(c->output, wsv);
                    } else if (detail::is_valid_handle(c->output)) {
                        (void)detail::write_file_all(c->output, encoded);
                    }
                }

                if (!line_mode || collected.size() >= max_bytes) {
                    break;
                }
            }
        } else {
            // Redirected pipe/disk-file input fallback (complete UTF-8/DBCS sequences + CRLF support).
            for (;;) {
                char ch = 0;
                DWORD nread = 0;
                if (!::ReadFile(c->input, &ch, 1, &nread, nullptr) || nread == 0) {
                    break;
                }
                if (line_mode && (ch == '\r' || ch == '\n')) {
                    if (ch == '\r') {
                        detail::consume_paired_lf_win(c->input);
                    }
                    if (echo) {
                        if (out_is_console) {
                            (void)detail::write_console_wide_all(c->output, L"\r\n");
                        } else if (detail::is_valid_handle(c->output)) {
                            (void)detail::write_file_all(c->output, "\n");
                        }
                    }
                    break;
                }

                char seq[4]{};
                const std::size_t seq_len = detail::read_multibyte_tail_win(c->input, ch, seq);
                const std::string_view chunk(seq, seq_len);

                if (line_mode && collected.size() + chunk.size() > max_bytes) {
                    if (collected.empty()) {
                        collected.append(chunk.data(), max_bytes);
                    }
                    break;
                }
                collected.append(chunk);

                if (echo) {
                    if (has_mask) {
                        (void)detail::write_output_text(c->output, mask);
                    } else if (out_is_console) {
                        (void)detail::write_output_text(c->output, chunk);
                    } else if (detail::is_valid_handle(c->output)) {
                        (void)detail::write_file_all(c->output, chunk);
                    }
                }
                if (!line_mode || collected.size() >= max_bytes) {
                    break;
                }
            }
        }

        cursor_guard.dismiss();
        if (save_cursor && has_csbi) {
            ::SetConsoleCursorPosition(c->output, csbi.dwCursorPosition);
        }
        set_text_result(result, collected);
#else
        if (c->in_fd < 0) {
            set_text_result(result, {});
            return;
        }

        const bool in_is_tty  = (::isatty(c->in_fd) != 0);
        const bool out_is_tty = (c->out_fd >= 0 && ::isatty(c->out_fd) != 0);
        std::int32_t saved_x = c->cursor_x;
        std::int32_t saved_y = c->cursor_y;
        if (save_cursor && out_is_tty) {
            (void)detail::query_dsr_cursor(c->in_fd, c->out_fd, saved_x, saved_y);
            c->cursor_x = saved_x;
            c->cursor_y = saved_y;
        }

        if (point.has_value()) {
            if (point->x < 0 || point->y < 0) {
                set_text_result(result, {});
                return;
            }
            if (out_is_tty) {
                if (!detail::write_ansi_cup(c->out_fd, point->x, point->y)) {
                    set_text_result(result, {});
                    return;
                }
                c->cursor_x = point->x;
                c->cursor_y = point->y;
            }
        }

        detail::TermiosGuard tio_guard;
        if (in_is_tty) {
            struct termios old_t{};
            if (::tcgetattr(c->in_fd, &old_t) == 0) {
                tio_guard.fd     = c->in_fd;
                tio_guard.old_t  = old_t;
                tio_guard.active = true;
                struct termios raw = old_t;
                raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
                raw.c_cc[VMIN]  = 1;
                raw.c_cc[VTIME] = 0;
                ::tcsetattr(c->in_fd, TCSANOW, &raw);
            }
        }

        std::string collected;
        const std::size_t max_bytes = line_mode ? static_cast<std::size_t>(max_len) : 0u;
        if (line_mode) {
            collected.reserve(static_cast<std::size_t>((std::min)(max_len, 4096)));
        }

        for (;;) {
            char ch = 0;
            if (!detail::read_one_byte_posix(c->in_fd, ch)) {
                break;
            }
            if (in_is_tty && ch == '\x04') { // Ctrl+D EOF
                break;
            }
            if (line_mode && (ch == '\n' || ch == '\r')) {
                if (echo && c->out_fd >= 0) {
                    (void)detail::write_fd_all(c->out_fd, "\n");
                    detail::advance_tracked_cursor(*c, "\n");
                }
                break;
            }

            char seq[4] = {ch, 0, 0, 0};
            std::size_t seq_len = 1;
            const std::size_t lead_w = edk::text::utf8_lead_width(static_cast<std::uint8_t>(ch));
            if (lead_w >= 2 && lead_w <= 4) {
                for (std::size_t k = 1; k < lead_w; ++k) {
                    char cont = 0;
                    if (!detail::read_one_byte_posix(c->in_fd, cont)) {
                        break;
                    }
                    seq[seq_len++] = cont;
                }
            }
            const std::string_view chunk(seq, seq_len);

            if (line_mode && collected.size() + chunk.size() > max_bytes) {
                if (collected.empty()) {
                    collected.append(chunk.data(), max_bytes);
                }
                break;
            }
            collected.append(chunk);

            if (echo && c->out_fd >= 0) {
                const std::string_view echo_sv = has_mask ? mask : chunk;
                (void)detail::write_fd_all(c->out_fd, echo_sv);
                detail::advance_tracked_cursor(*c, echo_sv);
            }

            if (!line_mode || collected.size() >= max_bytes) {
                break;
            }
        }

        if (save_cursor && out_is_tty) {
            (void)detail::write_ansi_cup(c->out_fd, saved_x, saved_y);
            c->cursor_x = saved_x;
            c->cursor_y = saved_y;
        }
        set_text_result(result, collected);
#endif
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        set_text_result(result, {});
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in console InPut");
        set_text_result(result, {});
    }
}

// 命令 4「输出」
inline void cmd_output(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    try {
        Console* c = detail::get_console(args, argc);
        if (!c) {
            set_bool_result(result, false);
            return;
        }

        const auto point       = get_opt_point(args, argc, 1, 2);
        const bool save_cursor = get_bool_arg(args, argc, 3, false);
        const std::int32_t fg  = get_int_arg(args, argc, 4, 8);
        const std::int32_t bg  = get_int_arg(args, argc, 5, 1);

        if (!args || argc <= 6 || args[6].m_dtDataType == abi::sdt_null || !args[6].m_pText) {
            // Matches original `OutPut`: null text returns TRUE without modifying console.
            set_bool_result(result, true);
            return;
        }
        const std::string_view text(args[6].m_pText);

#ifdef _WIN32
        if (!detail::is_valid_handle(c->output)) {
            set_bool_result(result, false);
            return;
        }

        if (detail::is_console_handle(c->output)) {
            CONSOLE_SCREEN_BUFFER_INFO csbi{};
            if (!::GetConsoleScreenBufferInfo(c->output, &csbi)) {
                set_bool_result(result, false);
                return;
            }
            if (point.has_value()) {
                COORD target{};
                if (!detail::to_coord(*point, target) ||
                    !::SetConsoleCursorPosition(c->output, target)) {
                    set_bool_result(result, false);
                    return;
                }
            }
            const WORD new_attr = win_color_attr(fg, bg);
            if (!::SetConsoleTextAttribute(c->output, new_attr)) {
                if (save_cursor) {
                    ::SetConsoleCursorPosition(c->output, csbi.dwCursorPosition);
                }
                set_bool_result(result, false);
                return;
            }
            detail::ConsoleStateGuard state_guard(
                c->output, csbi.wAttributes, csbi.dwCursorPosition, true, save_cursor);

            bool ok = detail::write_output_text(c->output, text);
            state_guard.dismiss();
            if (save_cursor) {
                if (!::SetConsoleCursorPosition(c->output, csbi.dwCursorPosition)) {
                    ok = false;
                }
            }
            if (!::SetConsoleTextAttribute(c->output, csbi.wAttributes)) {
                ok = false;
            }
            set_bool_result(result, ok);
            return;
        }

        // Redirected pipe/file fallback: write exact bytes cleanly.
        const bool ok = detail::write_file_all(c->output, text);
        set_bool_result(result, ok);
#else
        if (c->out_fd < 0) {
            set_bool_result(result, false);
            return;
        }

        if (::isatty(c->out_fd) != 0) {
            const std::int32_t saved_x = c->cursor_x;
            const std::int32_t saved_y = c->cursor_y;

            if (point.has_value() && (point->x < 0 || point->y < 0)) {
                set_bool_result(result, false);
                return;
            }

            bool ok = true;
            if (save_cursor) {
                ok = detail::write_fd_all(c->out_fd, "\x1b" "7");
            }
            if (ok && point.has_value()) {
                ok = detail::write_ansi_cup(c->out_fd, point->x, point->y);
                if (ok) {
                    c->cursor_x = point->x;
                    c->cursor_y = point->y;
                }
            }
            if (ok) {
                ok = detail::write_ansi_sgr_fg_bg(c->out_fd, fg, bg);
            }
            if (ok && !text.empty()) {
                ok = detail::write_fd_all(c->out_fd, text);
                if (ok) {
                    detail::advance_tracked_cursor(*c, text);
                }
            }
            if (!detail::write_fd_all(c->out_fd, "\x1b[0m")) {
                ok = false;
            }
            if (save_cursor) {
                if (!detail::write_fd_all(c->out_fd, "\x1b" "8")) {
                    ok = false;
                }
                c->cursor_x = saved_x;
                c->cursor_y = saved_y;
            }
            set_bool_result(result, ok);
            return;
        }

        const bool ok = detail::write_fd_all(c->out_fd, text);
        if (ok) {
            detail::advance_tracked_cursor(*c, text);
        }
        set_bool_result(result, ok);
#endif
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        set_bool_result(result, false);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in console OutPut");
        set_bool_result(result, false);
    }
}

// 命令 5「置光标位置」
inline void cmd_set_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    Console* c = detail::get_console(args, argc);
    if (!c || !args || argc < 3) {
        set_bool_result(result, false);
        return;
    }
    const Point p{args[1].m_int, args[2].m_int};

#ifdef _WIN32
    COORD coord{};
    if (!detail::is_console_handle(c->output) || !detail::to_coord(p, coord)) {
        set_bool_result(result, false);
        return;
    }
    set_bool_result(result, ::SetConsoleCursorPosition(c->output, coord) != FALSE);
#else
    if (c->out_fd < 0 || p.x < 0 || p.y < 0 || ::isatty(c->out_fd) == 0) {
        set_bool_result(result, false);
        return;
    }
    const bool ok = detail::write_ansi_cup(c->out_fd, p.x, p.y);
    if (ok) {
        c->cursor_x = p.x;
        c->cursor_y = p.y;
    }
    set_bool_result(result, ok);
#endif
}

// 命令 6「取光标位置」
inline void cmd_get_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    Console* c = detail::get_console(args, argc);
    if (!c || !args || argc < 3) {
        set_bool_result(result, false);
        return;
    }

#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!detail::is_console_handle(c->output) ||
        !::GetConsoleScreenBufferInfo(c->output, &csbi)) {
        set_bool_result(result, false);
        return;
    }
    write_out_int(args, argc, 1, static_cast<std::int32_t>(csbi.dwCursorPosition.X));
    write_out_int(args, argc, 2, static_cast<std::int32_t>(csbi.dwCursorPosition.Y));
    set_bool_result(result, true);
#else
    if (c->out_fd < 0 || ::isatty(c->out_fd) == 0) {
        set_bool_result(result, false);
        return;
    }
    std::int32_t x = c->cursor_x;
    std::int32_t y = c->cursor_y;
    if (detail::query_dsr_cursor(c->in_fd, c->out_fd, x, y)) {
        c->cursor_x = x;
        c->cursor_y = y;
    }
    write_out_int(args, argc, 1, x);
    write_out_int(args, argc, 2, y);
    set_bool_result(result, true);
#endif
}

// 命令 7「取显示区大小」
inline void cmd_get_screen_size(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    Console* c = detail::get_console(args, argc);
    if (!c || !args || argc < 3) {
        set_bool_result(result, false);
        return;
    }

#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    if (!detail::is_console_handle(c->output) ||
        !::GetConsoleScreenBufferInfo(c->output, &csbi)) {
        set_bool_result(result, false);
        return;
    }
    // Original `console.fne` returns screen buffer dimensions (`csbi.dwSize.X/Y`).
    write_out_int(args, argc, 1, static_cast<std::int32_t>(csbi.dwSize.X));
    write_out_int(args, argc, 2, static_cast<std::int32_t>(csbi.dwSize.Y));
    set_bool_result(result, true);
#else
    if (c->out_fd < 0) {
        set_bool_result(result, false);
        return;
    }
    struct winsize ws{};
    if (::ioctl(c->out_fd, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        write_out_int(args, argc, 1, static_cast<std::int32_t>(ws.ws_col));
        write_out_int(args, argc, 2, static_cast<std::int32_t>(ws.ws_row));
        set_bool_result(result, true);
        return;
    }
    if (::isatty(c->out_fd) != 0) {
        write_out_int(args, argc, 1, 80);
        write_out_int(args, argc, 2, 24);
        set_bool_result(result, true);
        return;
    }
    set_bool_result(result, false);
#endif
}

// 命令 8「显示光标」/ 命令 9「隐藏光标」
inline void cmd_set_cursor_visible(
    abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc, bool visible) noexcept {
    Console* c = detail::get_console(args, argc);
    if (!c) {
        set_bool_result(result, false);
        return;
    }

#ifdef _WIN32
    if (!detail::is_console_handle(c->output)) {
        set_bool_result(result, false);
        return;
    }
    CONSOLE_CURSOR_INFO cci{};
    if (!::GetConsoleCursorInfo(c->output, &cci)) {
        set_bool_result(result, false);
        return;
    }
    cci.bVisible = visible ? TRUE : FALSE;
    set_bool_result(result, ::SetConsoleCursorInfo(c->output, &cci) != FALSE);
#else
    if (c->out_fd < 0 || ::isatty(c->out_fd) == 0) {
        set_bool_result(result, false);
        return;
    }
    const bool ok = detail::write_fd_all(c->out_fd, visible ? "\x1b[?25h" : "\x1b[?25l");
    if (ok) {
        c->cursor_visible = visible;
    }
    set_bool_result(result, ok);
#endif
}

// 命令 10「填充背景颜色」
inline void cmd_fill_back_color(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    try {
        Console* c = detail::get_console(args, argc);
        if (!c || !args || argc < 5) {
            set_int_result(result, -1);
            return;
        }
        const Point        p{args[1].m_int, args[2].m_int};
        const std::int32_t color  = args[3].m_int;
        const std::int32_t length = args[4].m_int;
        if (length < 0) {
            set_int_result(result, -1);
            return;
        }

#ifdef _WIN32
        COORD coord{};
        if (!detail::is_console_handle(c->output) || !detail::to_coord(p, coord)) {
            set_int_result(result, -1);
            return;
        }
        DWORD written = 0;
        const BOOL ok = ::FillConsoleOutputAttribute(
            c->output, win_bg_color(color), static_cast<DWORD>(length), coord, &written);
        set_int_result(result, ok ? static_cast<std::int32_t>(written) : -1);
#else
        if (c->out_fd < 0 || p.x < 0 || p.y < 0 || ::isatty(c->out_fd) == 0) {
            set_int_result(result, -1);
            return;
        }
        bool ok = detail::write_fd_all(c->out_fd, "\x1b" "7")
               && detail::write_ansi_cup(c->out_fd, p.x, p.y)
               && detail::write_ansi_sgr_bg(c->out_fd, color);
        if (ok && length > 0) {
            char chunk[4096];
            std::memset(chunk, ' ', sizeof(chunk));
            std::size_t remaining = static_cast<std::size_t>(length);
            while (ok && remaining > 0) {
                const std::size_t n = (std::min)(remaining, sizeof(chunk));
                ok = detail::write_fd_all(c->out_fd, std::string_view(chunk, n));
                remaining -= n;
            }
        }
        if (!detail::write_fd_all(c->out_fd, "\x1b[0m\x1b" "8")) {
            ok = false;
        }
        set_int_result(result, ok ? length : -1);
#endif
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        set_int_result(result, -1);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in console FillBackColor");
        set_int_result(result, -1);
    }
}

// 命令 11「填充字符」
inline void cmd_fill_char(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    try {
        Console* c = detail::get_console(args, argc);
        if (!c || !args || argc < 5) {
            set_int_result(result, -1);
            return;
        }
        const Point            p{args[1].m_int, args[2].m_int};
        const std::string_view text = (args[3].m_dtDataType != abi::sdt_null && args[3].m_pText)
            ? std::string_view(args[3].m_pText)
            : std::string_view{};
        const std::int32_t     length = args[4].m_int;
        if (length < 0) {
            set_int_result(result, -1);
            return;
        }

#ifdef _WIN32
        COORD coord{};
        if (!detail::is_console_handle(c->output) || !detail::to_coord(p, coord)) {
            set_int_result(result, -1);
            return;
        }
        wchar_t fill_ch = L'\0';
        if (!text.empty()) {
            const std::wstring wide = edk::os::to_wide(text);
            fill_ch = wide.empty()
                ? static_cast<wchar_t>(static_cast<unsigned char>(text[0]))
                : wide[0];
        }
        DWORD written = 0;
        const BOOL ok = ::FillConsoleOutputCharacterW(
            c->output, fill_ch, static_cast<DWORD>(length), coord, &written);
        set_int_result(result, ok ? static_cast<std::int32_t>(written) : -1);
#else
        if (c->out_fd < 0 || p.x < 0 || p.y < 0 || ::isatty(c->out_fd) == 0) {
            set_int_result(result, -1);
            return;
        }
        std::string_view glyph = " ";
        if (!text.empty()) {
            const std::size_t w = edk::text::utf8_char_bytes(text, 0);
            glyph = text.substr(0, w > 0 ? w : 1);
        }
        bool ok = detail::write_fd_all(c->out_fd, "\x1b" "7")
               && detail::write_ansi_cup(c->out_fd, p.x, p.y);
        if (ok && length > 0) {
            char chunk[4096];
            const std::size_t gsize = glyph.size();
            const std::size_t per_chunk = (std::max)(std::size_t{1u}, sizeof(chunk) / gsize);
            const std::size_t total = static_cast<std::size_t>(length);
            const std::size_t init_copies = (std::min)(total, per_chunk);
            for (std::size_t i = 0; i < init_copies; ++i) {
                std::memcpy(chunk + i * gsize, glyph.data(), gsize);
            }
            std::size_t remaining = total;
            while (ok && remaining > 0) {
                const std::size_t count = (std::min)(remaining, init_copies);
                ok = detail::write_fd_all(c->out_fd, std::string_view(chunk, count * gsize));
                remaining -= count;
            }
        }
        if (!detail::write_fd_all(c->out_fd, "\x1b" "8")) {
            ok = false;
        }
        set_int_result(result, ok ? length : -1);
#endif
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        set_int_result(result, -1);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in console FillChar");
        set_int_result(result, -1);
    }
}

} // namespace edk_lib::console
