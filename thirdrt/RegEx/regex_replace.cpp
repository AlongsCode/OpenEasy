#include "library.hpp"

#include <algorithm>

namespace edk_lib::regex_lib {

namespace {

enum class CaseMode : std::uint8_t {
    None,
    NextUpper,
    NextLower,
    AllUpper,
    AllLower,
};

[[nodiscard]] char ascii_to_upper(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - ('a' - 'A')) : c;
}

[[nodiscard]] char ascii_to_lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

[[nodiscard]] bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

[[nodiscard]] int hex_digit_value(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

void emit_char(std::string& out, char c, CaseMode& mode) {
    switch (mode) {
    case CaseMode::NextUpper:
        c = ascii_to_upper(c);
        mode = CaseMode::None;
        break;
    case CaseMode::NextLower:
        c = ascii_to_lower(c);
        mode = CaseMode::None;
        break;
    case CaseMode::AllUpper:
        c = ascii_to_upper(c);
        break;
    case CaseMode::AllLower:
        c = ascii_to_lower(c);
        break;
    case CaseMode::None:
        break;
    }
    out.push_back(c);
}

void emit_view(std::string& out, std::string_view sv, CaseMode& mode) {
    if (mode == CaseMode::None) {
        out.append(sv.data(), sv.size());
        return;
    }
    for (char c : sv) {
        emit_char(out, c, mode);
    }
}

void emit_group(
    std::string& out, std::string_view slice,
    const std::vector<MatchCapture>& caps, std::size_t idx, CaseMode& mode) {
    if (idx < caps.size() && caps[idx].matched) {
        const auto& cap = caps[idx];
        if (cap.offset <= slice.size()) {
            const std::size_t safe_len = (std::min)(cap.length, slice.size() - cap.offset);
            emit_view(out, slice.substr(cap.offset, safe_len), mode);
        }
    }
}

[[nodiscard]] bool parse_uint_digits(
    std::string_view fmt, std::size_t& pos, std::size_t& out_val) noexcept {
    if (pos >= fmt.size() || !is_ascii_digit(fmt[pos])) {
        return false;
    }
    std::size_t val = 0;
    while (pos < fmt.size() && is_ascii_digit(fmt[pos])) {
        const auto d = static_cast<std::size_t>(fmt[pos] - '0');
        if (val < 1'000'000u) {
            val = val * 10u + d;
        }
        ++pos;
    }
    out_val = val;
    return true;
}

[[nodiscard]] bool parse_braced_uint(
    std::string_view fmt, std::size_t& pos, std::size_t& out_val) noexcept {
    if (pos >= fmt.size() || fmt[pos] != '{') return false;
    std::size_t scan = pos + 1u;
    std::size_t val = 0;
    if (!parse_uint_digits(fmt, scan, val)) return false;
    if (scan >= fmt.size() || fmt[scan] != '}') return false;
    pos = scan + 1u;
    out_val = val;
    return true;
}

void format_all_scope(
    std::string_view fmt, std::size_t& pos,
    std::string_view slice, const std::vector<MatchCapture>& caps,
    std::string& out, CaseMode& mode,
    bool stop_on_colon, bool stop_on_rparen, bool emit) {
    while (pos < fmt.size()) {
        const char c = fmt[pos];
        if (stop_on_colon && c == ':') {
            return;
        }
        if (stop_on_rparen && c == ')') {
            return;
        }

        if (c == '(') {
            ++pos;
            format_all_scope(fmt, pos, slice, caps, out, mode, false, true, emit);
            if (pos < fmt.size() && fmt[pos] == ')') {
                ++pos;
            }
            continue;
        }

        if (c == '?') {
            const std::size_t saved = pos;
            ++pos;
            std::size_t grp = 0;
            bool has_grp = parse_braced_uint(fmt, pos, grp);
            if (!has_grp) {
                has_grp = parse_uint_digits(fmt, pos, grp);
            }
            if (has_grp) {
                const bool cond = (grp < caps.size() && caps[grp].matched);
                format_all_scope(fmt, pos, slice, caps, out, mode, true, stop_on_rparen, emit && cond);
                if (pos < fmt.size() && fmt[pos] == ':') {
                    ++pos;
                    format_all_scope(fmt, pos, slice, caps, out, mode, false, stop_on_rparen, emit && !cond);
                }
                continue;
            }
            pos = saved + 1u;
            if (emit) {
                emit_char(out, '?', mode);
            }
            continue;
        }

        if (c == '$') {
            ++pos;
            if (pos >= fmt.size()) {
                if (emit) emit_char(out, '$', mode);
                break;
            }
            const char n = fmt[pos];
            if (n == '$') {
                ++pos;
                if (emit) emit_char(out, '$', mode);
            } else if (n == '&') {
                ++pos;
                if (emit) emit_group(out, slice, caps, 0, mode);
            } else if (n == '`') {
                ++pos;
                if (emit && !caps.empty() && caps[0].offset <= slice.size()) {
                    emit_view(out, slice.substr(0, caps[0].offset), mode);
                }
            } else if (n == '\'') {
                ++pos;
                if (emit && !caps.empty()) {
                    const std::size_t m_end = (std::min)(caps[0].offset + caps[0].length, slice.size());
                    emit_view(out, slice.substr(m_end), mode);
                }
            } else if (n == '{') {
                std::size_t grp = 0;
                if (parse_braced_uint(fmt, pos, grp)) {
                    if (emit) emit_group(out, slice, caps, grp, mode);
                } else {
                    if (emit) emit_char(out, '$', mode);
                }
            } else if (is_ascii_digit(n)) {
                std::size_t grp = 0;
                (void)parse_uint_digits(fmt, pos, grp);
                if (emit) emit_group(out, slice, caps, grp, mode);
            } else {
                ++pos;
                if (emit) {
                    emit_char(out, '$', mode);
                    emit_char(out, n, mode);
                }
            }
            continue;
        }

        if (c == '\\') {
            ++pos;
            if (pos >= fmt.size()) {
                if (emit) emit_char(out, '\\', mode);
                break;
            }
            const char e = fmt[pos++];
            switch (e) {
            case 'a': if (emit) emit_char(out, '\a', mode); break;
            case 'e': if (emit) emit_char(out, '\x1B', mode); break;
            case 'f': if (emit) emit_char(out, '\f', mode); break;
            case 'n': if (emit) emit_char(out, '\n', mode); break;
            case 'r': if (emit) emit_char(out, '\r', mode); break;
            case 't': if (emit) emit_char(out, '\t', mode); break;
            case 'v': if (emit) emit_char(out, '\v', mode); break;
            case 'u': if (emit) mode = CaseMode::NextUpper; break;
            case 'l': if (emit) mode = CaseMode::NextLower; break;
            case 'U': if (emit) mode = CaseMode::AllUpper; break;
            case 'L': if (emit) mode = CaseMode::AllLower; break;
            case 'E': if (emit) mode = CaseMode::None; break;
            case '1': case '2': case '3': case '4': case '5':
            case '6': case '7': case '8': case '9':
                if (emit) emit_group(out, slice, caps, static_cast<std::size_t>(e - '0'), mode);
                break;
            case '0': {
                unsigned val = 0;
                for (int k = 0; k < 3 && pos < fmt.size(); ++k) {
                    if (fmt[pos] >= '0' && fmt[pos] <= '7') {
                        val = (val << 3) | static_cast<unsigned>(fmt[pos] - '0');
                        ++pos;
                    } else {
                        break;
                    }
                }
                if (emit) emit_char(out, static_cast<char>(val & 0xFFu), mode);
                break;
            }
            case 'x': {
                unsigned val = 0;
                if (pos < fmt.size() && fmt[pos] == '{') {
                    std::size_t scan = pos + 1u;
                    bool any = false;
                    while (scan < fmt.size() && fmt[scan] != '}') {
                        const int d = hex_digit_value(fmt[scan]);
                        if (d < 0) break;
                        val = (val << 4) | static_cast<unsigned>(d);
                        any = true;
                        ++scan;
                    }
                    if (any && scan < fmt.size() && fmt[scan] == '}') {
                        pos = scan + 1u;
                        if (emit) emit_char(out, static_cast<char>(val & 0xFFu), mode);
                    } else {
                        if (emit) emit_char(out, 'x', mode);
                    }
                } else {
                    int count = 0;
                    while (count < 2 && pos < fmt.size()) {
                        const int d = hex_digit_value(fmt[pos]);
                        if (d < 0) break;
                        val = (val << 4) | static_cast<unsigned>(d);
                        ++pos;
                        ++count;
                    }
                    if (emit) {
                        emit_char(out, count > 0 ? static_cast<char>(val & 0xFFu) : 'x', mode);
                    }
                }
                break;
            }
            case 'c': {
                if (pos < fmt.size()) {
                    const char ctrl = static_cast<char>(static_cast<unsigned char>(fmt[pos++]) % 32u);
                    if (emit) emit_char(out, ctrl, mode);
                } else if (emit) {
                    emit_char(out, 'c', mode);
                }
                break;
            }
            default:
                if (emit) emit_char(out, e, mode);
                break;
            }
            continue;
        }

        ++pos;
        if (emit) {
            emit_char(out, c, mode);
        }
    }
}

void format_boost_all(
    std::string_view fmt, std::string_view slice,
    const std::vector<MatchCapture>& caps, std::string& out) {
    std::size_t pos = 0;
    CaseMode mode = CaseMode::None;
    // 兼容 Boost 1.33 format_all：顶层未转义 ')' 同样终止当前作用域。
    format_all_scope(fmt, pos, slice, caps, out, mode, false, true, true);
}

} // namespace

std::string regex_replace_slice(
    const RegexBox& box, std::string_view full_text, std::string_view fmt,
    std::size_t start, std::size_t length,
    bool include_unmatched, bool replace_all) {
    if (!box.expr) {
        return {};
    }
    const std::string_view slice = full_text.substr(start, length);
    const auto resolved = box.expr->resolve_for_subject(box.multiline != 0, slice, false);
    if (!resolved.code) {
        return {};
    }

    edk_pcre2_match_data* mdata = tls_match_data(resolved.capture_count + 1u);
    edk_pcre2_match_context* mctx = tls_match_context();
    if (!mdata) {
        return {};
    }

    const std::uint32_t cap_count = resolved.capture_count;
    const std::uint32_t base_opts = resolved.utf8_mode ? EDK_PCRE2_NO_UTF_CHECK : 0u;
    const auto* subj_ptr = reinterpret_cast<const std::uint8_t*>(slice.data());
    const std::size_t subj_len = slice.size();

    std::string out;
    out.reserve(subj_len);

    std::vector<MatchCapture> caps;
    std::size_t pos = 0;
    std::size_t last_copied = 0;
    bool prev_was_empty = false;

    while (pos <= subj_len) {
        std::uint32_t opts = base_opts;
        if (prev_was_empty) {
            opts |= EDK_PCRE2_NOTEMPTY_ATSTART | EDK_PCRE2_ANCHORED;
        }

        const int rc = pcre2().match(
            resolved.code, subj_ptr, subj_len, pos, opts, mdata, mctx);
        if (rc < 0) {
            if (prev_was_empty) {
                prev_was_empty = false;
                if (pos >= subj_len) {
                    break;
                }
                const std::size_t next_pos = advance_one_unit(slice, pos, resolved.utf8_mode);
                if (include_unmatched) {
                    out.append(slice.data() + last_copied, next_pos - last_copied);
                }
                last_copied = next_pos;
                pos = next_pos;
                continue;
            }
            break;
        }

        extract_captures(mdata, cap_count, 0, caps);
        const std::size_t m_start = caps[0].offset;
        const std::size_t m_end   = m_start + caps[0].length;

        if (include_unmatched && m_start > last_copied) {
            out.append(slice.data() + last_copied, m_start - last_copied);
        }
        format_boost_all(fmt, slice, caps, out);
        last_copied = m_end;
        pos = m_end;

        if (!replace_all) {
            break;
        }
        if (m_end == m_start) {
            if (pos >= subj_len) {
                break;
            }
            prev_was_empty = true;
        } else {
            prev_was_empty = false;
        }
    }

    if (include_unmatched && last_copied < subj_len) {
        out.append(slice.data() + last_copied, subj_len - last_copied);
    }
    return out;
}

} // namespace edk_lib::regex_lib
