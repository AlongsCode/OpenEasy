#include "console_core.hpp"

#ifndef _WIN32
#include <cerrno>
#include <poll.h>
#include <sys/ioctl.h>
#endif

#include <algorithm>
#include <cstdio>
#include <exception>
#include <limits>
#include <string>

namespace edk_lib::console {

#ifdef _WIN32
Console::Console() noexcept
    : input(::GetStdHandle(STD_INPUT_HANDLE)),
      output(::GetStdHandle(STD_OUTPUT_HANDLE)) {}
#else
Console::Console() noexcept = default;
#endif

void set_bool_result(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text(sv);
    }
}

std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_int;
}

bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_bool != 0;
}

std::optional<Point> get_opt_point(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t x_idx, std::int32_t y_idx) noexcept {
    if (!args || x_idx < 0 || y_idx < 0 || x_idx >= argc || y_idx >= argc) {
        return std::nullopt;
    }
    if (args[x_idx].m_dtDataType == abi::sdt_null || args[y_idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return Point{args[x_idx].m_int, args[y_idx].m_int};
}

bool write_out_int(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pInt) {
        return false;
    }
    *args[idx].m_pInt = value;
    return true;
}

namespace detail {

edk::object_box<Console>* get_console_box(abi::mdata_inf* args, std::int32_t argc) noexcept {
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

Console* get_console(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = get_console_box(args, argc);
    return box ? box->ptr : nullptr;
}

#ifdef _WIN32

bool is_valid_handle(HANDLE h) noexcept {
    return h != nullptr && h != INVALID_HANDLE_VALUE;
}

bool is_console_handle(HANDLE h) noexcept {
    if (!is_valid_handle(h)) {
        return false;
    }
    DWORD mode = 0;
    return ::GetConsoleMode(h, &mode) != FALSE;
}

bool to_coord(Point p, COORD& out) noexcept {
    if (p.x < 0 || p.y < 0 ||
        p.x > (std::numeric_limits<SHORT>::max)() ||
        p.y > (std::numeric_limits<SHORT>::max)()) {
        return false;
    }
    out.X = static_cast<SHORT>(p.x);
    out.Y = static_cast<SHORT>(p.y);
    return true;
}

bool write_file_all(HANDLE h, std::string_view bytes) noexcept {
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

bool write_console_wide_all(HANDLE h, std::wstring_view wide) noexcept {
    if (!is_valid_handle(h)) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < wide.size()) {
        // 单次控制在 16384 个 UTF-16 单元以内，兼容传统 ConHost 缓冲区上限。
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

bool write_output_text(HANDLE h, std::string_view text) {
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

ConsoleModeGuard::ConsoleModeGuard(HANDLE h, DWORD mode) noexcept
    : handle(h), old_mode(mode), active(true) {}

ConsoleModeGuard::~ConsoleModeGuard() noexcept {
    if (active && is_valid_handle(handle)) {
        ::SetConsoleMode(handle, old_mode);
    }
}

ConsoleStateGuard::ConsoleStateGuard(HANDLE h, WORD attr, COORD cursor, bool do_attr, bool do_cursor) noexcept
    : handle(h), old_attr(attr), old_cursor(cursor),
      restore_attr(do_attr), restore_cursor(do_cursor) {}

void ConsoleStateGuard::dismiss() noexcept {
    restore_attr   = false;
    restore_cursor = false;
}

ConsoleStateGuard::~ConsoleStateGuard() noexcept {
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

void consume_paired_lf_win(HANDLE h) noexcept {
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

std::size_t read_multibyte_tail_win(HANDLE h, char first, char out_seq[4]) noexcept {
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

bool write_fd_all(int fd, std::string_view data) noexcept {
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

bool write_ansi_cup(int fd, std::int32_t x, std::int32_t y) noexcept {
    char buf[48];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%d;%dH", y + 1, x + 1);
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

bool write_ansi_sgr_fg_bg(int fd, std::int32_t fg, std::int32_t bg) noexcept {
    char buf[32];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%d;%dm", ansi_fg_sgr(fg), ansi_bg_sgr(bg));
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

bool write_ansi_sgr_bg(int fd, std::int32_t bg) noexcept {
    char buf[24];
    const int len = std::snprintf(buf, sizeof(buf), "\x1b[%dm", ansi_bg_sgr(bg));
    if (len <= 0 || static_cast<std::size_t>(len) >= sizeof(buf)) {
        return false;
    }
    return write_fd_all(fd, std::string_view(buf, static_cast<std::size_t>(len)));
}

void advance_tracked_cursor(Console& c, std::string_view text) noexcept {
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

TermiosGuard::TermiosGuard(int f, const struct termios& t) noexcept
    : fd(f), old_t(t), active(true) {}

TermiosGuard::~TermiosGuard() noexcept {
    if (active && fd >= 0) {
        ::tcsetattr(fd, TCSANOW, &old_t);
    }
}

// 查询 ANSI DSR 光标位置 (\x1b[6n -> \x1b[row;colR)，从 1-based 转换为 0-based。
bool query_dsr_cursor(int in_fd, int out_fd, std::int32_t& out_x, std::int32_t& out_y) noexcept {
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

bool read_one_byte_posix(int fd, char& out_ch) noexcept {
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

// 命令 0「构造」
void cmd_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void cmd_free(abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void cmd_clear(abi::mdata_inf* args, std::int32_t argc) noexcept {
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

// 命令 5「置光标位置」
void cmd_set_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void cmd_get_cursor_position(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void cmd_get_screen_size(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
    // 与原版 console.fne 一致：返回屏幕缓冲区尺寸 csbi.dwSize.X/Y。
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
void cmd_set_cursor_visible(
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

} // namespace edk_lib::console
