#include "console_core.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <string>

namespace edk_lib::console {

// 命令 3「输入」
void cmd_input(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
    try {
        Console* c = detail::get_console(args, argc);
        if (!c) {
            set_text_result(result, {});
            return;
        }

        const auto point           = get_opt_point(args, argc, 1, 2);
        const bool save_cursor     = get_bool_arg(args, argc, 3, false);
        const bool echo            = get_bool_arg(args, argc, 4, true);
        const bool has_mask        = echo && args && argc > 5 && args[5].m_dtDataType != abi::sdt_null;
        const std::string_view mask = (has_mask && args[5].m_pText)
            ? std::string_view(args[5].m_pText)
            : std::string_view{};
        const bool line_mode       = get_bool_arg(args, argc, 6, true);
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
            // 重定向管道或文件输入回退路径（支持完整 UTF-8 / DBCS 多字节序列与 CRLF）。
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
void cmd_output(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
            // 与原版 OutPut 一致：空文本直接返回真，不改动控制台状态。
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

        // 重定向管道或文件回退路径：直接按原字节写入。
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

// 命令 10「填充背景颜色」
void cmd_fill_back_color(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
void cmd_fill_char(abi::mdata_inf* result, abi::mdata_inf* args, std::int32_t argc) noexcept {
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
