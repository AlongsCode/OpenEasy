#include "ide_debug_session_internal.hpp"

#include "edk/abi.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

namespace {

// 1. 跨平台工具函数：OLE 日期 / 字符串 / 预览格式化

std::string format_ole_date(double serial) {
    if (!std::isfinite(serial)) return "[无效日期]";
    const double days_f = std::floor(serial);
    const int64_t days = static_cast<int64_t>(days_f);
    const int64_t z = (days - 25569) + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const uint64_t doe = static_cast<uint64_t>(z - era * 146097);
    const uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t y = static_cast<int64_t>(yoe) + era * 400;
    const uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const uint64_t mp = (5 * doy + 2) / 153;
    const uint64_t d = doy - (153 * mp + 2) / 5 + 1;
    const uint64_t m = mp < 10 ? mp + 3 : mp - 9;
    const int64_t year = y + (m <= 2 ? 1 : 0);
    const double frac = std::fabs(serial - days_f);
    const int total_sec = static_cast<int>(std::round(frac * 86400.0));
    char buf[64]{};
    if (total_sec > 0 && total_sec < 86400) {
        const int hh = total_sec / 3600;
        const int mm = (total_sec % 3600) / 60;
        const int ss = total_sec % 60;
        std::snprintf(buf, sizeof(buf), "[%lld年%u月%u日%d时%d分%d秒]",
                      static_cast<long long>(year), static_cast<unsigned>(m),
                      static_cast<unsigned>(d), hh, mm, ss);
    } else {
        std::snprintf(buf, sizeof(buf), "[%lld年%u月%u日]",
                      static_cast<long long>(year), static_cast<unsigned>(m),
                      static_cast<unsigned>(d));
    }
    return buf;
}

bool ascii_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca == cb) continue;
        if (ca < 0x80u && cb < 0x80u && std::tolower(ca) == std::tolower(cb)) continue;
        return false;
    }
    return true;
}

std::string format_double_compact(double v) {
    if (!std::isfinite(v)) return std::isnan(v) ? "NaN" : (v < 0 ? "-Inf" : "Inf");
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.12g", v);
    return buf;
}

// 2. 跨平台 UTF-8 调试表达式求值器（纯 C++20 实现）

struct ExprValue {
    enum class Kind : uint8_t { Int = 0, UInt = 1, Double = 2, Text = 3, Bool = 4 };
    Kind        kind = Kind::Int;
    int64_t     i = 0;
    uint64_t    u = 0;
    double      d = 0.0;
    bool        b = false;
    std::string text;
};

double expr_to_double(const ExprValue& v) {
    switch (v.kind) {
        case ExprValue::Kind::Double: return v.d;
        case ExprValue::Kind::UInt:   return static_cast<double>(v.u);
        case ExprValue::Kind::Bool:   return v.b ? 1.0 : 0.0;
        default:                      return static_cast<double>(v.i);
    }
}

bool expr_is_truthy(const ExprValue& v) {
    switch (v.kind) {
        case ExprValue::Kind::Bool:   return v.b;
        case ExprValue::Kind::UInt:   return v.u != 0u;
        case ExprValue::Kind::Double: return v.d != 0.0;
        case ExprValue::Kind::Text:   return !v.text.empty();
        default:                      return v.i != 0;
    }
}

std::string expr_type_name(const ExprValue& v) {
    switch (v.kind) {
        case ExprValue::Kind::Double: return "双精度小数型";
        case ExprValue::Kind::Text:   return "文本型";
        case ExprValue::Kind::Bool:   return "逻辑型";
        case ExprValue::Kind::UInt:   return v.u > 0xFFFFFFFFull ? "长正整数型" : "正整数型";
        default:                      return "整数型";
    }
}

std::string expr_value_text(const ExprValue& v, bool quote_strings = true) {
    switch (v.kind) {
        case ExprValue::Kind::Double: return format_double_compact(v.d);
        case ExprValue::Kind::Text:   return quote_strings ? debug_detail::quote_text_preview(v.text) : v.text;
        case ExprValue::Kind::Bool:   return v.b ? "真" : "假";
        case ExprValue::Kind::UInt:   return std::to_string(v.u);
        default:                      return std::to_string(v.i);
    }
}

bool snapshot_to_expr_value(const DebugVariableSnapshot& var, ExprValue& out) {
    if (!var.readable || var.is_array) return false;
    const uint64_t bits = (static_cast<uint64_t>(var.raw_hi) << 32u) | var.raw_lo;
    switch (static_cast<edk::abi::SystemDataType>(var.type_id)) {
        case edk::abi::SystemDataType::Byte:
            out.kind = ExprValue::Kind::Int;
            out.i = static_cast<uint8_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::Short:
            out.kind = ExprValue::Kind::Int;
            out.i = static_cast<int16_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::Int:
            out.kind = ExprValue::Kind::Int;
            out.i = static_cast<int32_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::Int64:
            out.kind = ExprValue::Kind::Int;
            out.i = static_cast<int64_t>(bits);
            return true;
        case edk::abi::SystemDataType::UInt16:
            out.kind = ExprValue::Kind::UInt;
            out.u = static_cast<uint16_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::UInt32:
            out.kind = ExprValue::Kind::UInt;
            out.u = var.raw_lo;
            return true;
        case edk::abi::SystemDataType::UInt64:
            out.kind = ExprValue::Kind::UInt;
            out.u = bits;
            return true;
        case edk::abi::SystemDataType::PlatformInt:
            out.kind = ExprValue::Kind::Int;
            out.i = (var.width == 8u) ? static_cast<int64_t>(bits) : static_cast<int32_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::PlatformUInt:
            out.kind = ExprValue::Kind::UInt;
            out.u = (var.width == 8u) ? bits : static_cast<uint64_t>(var.raw_lo);
            return true;
        case edk::abi::SystemDataType::Bool:
            out.kind = ExprValue::Kind::Bool;
            out.b = (var.raw_lo != 0u);
            out.i = out.b ? 1 : 0;
            return true;
        case edk::abi::SystemDataType::Float: {
            float f = 0.0f;
            std::memcpy(&f, &var.raw_lo, sizeof(f));
            out.kind = ExprValue::Kind::Double;
            out.d = static_cast<double>(f);
            return true;
        }
        case edk::abi::SystemDataType::Double: {
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof(d));
            out.kind = ExprValue::Kind::Double;
            out.d = d;
            return true;
        }
        case edk::abi::SystemDataType::Text:
            out.kind = ExprValue::Kind::Text;
            out.text = var.text_value;
            return true;
        default:
            return false;
    }
}

struct ExprParser {
    std::string_view src;
    size_t pos = 0;
    const std::vector<DebugVariableSnapshot>& vars;
    uint32_t active_handler = 0;
    bool failed = false;
    std::string error;

    void fail(const std::string& msg) {
        if (!failed) {
            failed = true;
            error = msg;
        }
    }

    void skip_ws() {
        while (pos < src.size()) {
            const char c = src[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos;
            } else if (src.substr(pos).starts_with("\xE3\x80\x80")) { // 全角空格
                pos += 3;
            } else {
                break;
            }
        }
    }

    bool consume(std::string_view tok) {
        if (src.substr(pos).starts_with(tok)) {
            pos += tok.size();
            return true;
        }
        return false;
    }

    static bool is_ident_byte(std::string_view s, size_t at) {
        if (at >= s.size()) return false;
        const unsigned char b = static_cast<unsigned char>(s[at]);
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '_') {
            return true;
        }
        if (b < 0x80u) return false;
        // 排除常见中文全角运算符/标点（＋ － × ÷ ＝ ≠ ＜ ＞ ≤ ≥ “ ” （ ） ， 、 空格）
        const std::string_view rest = s.substr(at);
        static constexpr std::string_view kNonIdent[] = {
            "＋", "－", "×", "÷", "＝", "≠", "＜", "＞", "≤", "≥",
            "“", "”", "（", "）", "，", "、", "．", "［", "］", "\xE3\x80\x80"
        };
        for (std::string_view p : kNonIdent) {
            if (rest.starts_with(p)) return false;
        }
        return true;
    }

    bool consume_word_icase(std::string_view word) {
        if (pos + word.size() > src.size()) return false;
        if (!ascii_iequals(src.substr(pos, word.size()), word)) return false;
        if (pos + word.size() < src.size() && is_ident_byte(src, pos + word.size())) return false;
        pos += word.size();
        return true;
    }

    bool parse_number(ExprValue& out) {
        const size_t start = pos;
        while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        if (pos == start) return false;
        bool is_real = false;
        if (pos < src.size() && src[pos] == '.') {
            is_real = true;
            ++pos;
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        }
        const std::string tok(src.substr(start, pos - start));
        if (is_real) {
            out.kind = ExprValue::Kind::Double;
            out.d = std::strtod(tok.c_str(), nullptr);
        } else {
            errno = 0;
            char* endp = nullptr;
            const unsigned long long uv = std::strtoull(tok.c_str(), &endp, 10);
            if (errno == ERANGE) {
                fail("整数常量超出 64 位无符号范围");
                return false;
            }
            if (uv > static_cast<unsigned long long>(std::numeric_limits<int64_t>::max())) {
                out.kind = ExprValue::Kind::UInt;
                out.u = static_cast<uint64_t>(uv);
            } else {
                out.kind = ExprValue::Kind::Int;
                out.i = static_cast<int64_t>(uv);
            }
        }
        return true;
    }

    bool resolve_variable(std::string_view name, ExprValue& out) {
        const DebugVariableSnapshot* best = nullptr;
        for (const auto& v : vars) {
            if (active_handler != 0 && v.group < 3u && v.handler_id != active_handler) continue;
            if (!v.name.empty() && ascii_iequals(v.name, name)) {
                if (!best || v.group < best->group) best = &v;
            }
        }
        if (!best) return false;
        if (snapshot_to_expr_value(*best, out)) return true;
        if (best->readable) {
            out.kind = ExprValue::Kind::Text;
            out.text = best->value_text;
            return true;
        }
        return false;
    }

    bool parse_primary(ExprValue& out) {
        skip_ws();
        if (pos >= src.size()) {
            fail("表达式不完整");
            return false;
        }
        if (consume("(") || consume("（")) {
            if (!parse_or(out)) return false;
            skip_ws();
            if (!consume(")") && !consume("）")) {
                fail("缺少右括号");
                return false;
            }
            return true;
        }
        if (consume("\"") || consume("“")) {
            const bool cn_quote = (pos >= 3 && src.substr(pos - 3, 3) == "“");
            const size_t start = pos;
            while (pos < src.size()) {
                if (!cn_quote && src[pos] == '"') {
                    out.kind = ExprValue::Kind::Text;
                    out.text.assign(src.substr(start, pos - start));
                    ++pos;
                    return true;
                }
                if (cn_quote && src.substr(pos).starts_with("”")) {
                    out.kind = ExprValue::Kind::Text;
                    out.text.assign(src.substr(start, pos - start));
                    pos += 3;
                    return true;
                }
                ++pos;
            }
            fail("文本缺少结束引号");
            return false;
        }
        if (src[pos] >= '0' && src[pos] <= '9') {
            return parse_number(out);
        }
        const size_t start = pos;
        while (pos < src.size() && is_ident_byte(src, pos)) {
            const unsigned char b = static_cast<unsigned char>(src[pos]);
            if (b < 0x80u) ++pos;
            else if ((b & 0xE0u) == 0xC0u) pos += std::min<size_t>(2, src.size() - pos);
            else if ((b & 0xF0u) == 0xE0u) pos += std::min<size_t>(3, src.size() - pos);
            else if ((b & 0xF8u) == 0xF0u) pos += std::min<size_t>(4, src.size() - pos);
            else ++pos;
        }
        if (pos == start) {
            fail("无法识别的表达式字符");
            return false;
        }
        const std::string_view name = src.substr(start, pos - start);
        if (name == "真" || ascii_iequals(name, "true")) {
            out.kind = ExprValue::Kind::Bool;
            out.b = true;
            out.i = 1;
            return true;
        }
        if (name == "假" || ascii_iequals(name, "false")) {
            out.kind = ExprValue::Kind::Bool;
            out.b = false;
            out.i = 0;
            return true;
        }
        std::string path(name);
        for (;;) {
            const auto mark = pos;
            skip_ws();
            if (consume(".") || consume("．")) {
                skip_ws();
                const auto member = pos;
                while (is_ident_byte(src, pos)) ++pos;
                if (member == pos) { fail("缺少成员名称"); return false; }
                path += ".";
                path += src.substr(member, pos - member);
            } else if (consume("[") || consume("［")) {
                skip_ws();
                const auto index = pos;
                while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
                if (pos == index) { fail("数组下标应为正整数"); return false; }
                path += "[";
                path += src.substr(index, pos - index);
                path += "]";
                skip_ws();
                if (!consume("]") && !consume("］")) { fail("缺少右方括号"); return false; }
            } else {
                pos = mark;
                break;
            }
        }
        if (!resolve_variable(path, out)) {
            fail("无法读取变量「" + path + "」");
            return false;
        }
        return true;
    }

    bool parse_unary(ExprValue& out) {
        skip_ws();
        if (consume("+") || consume("＋")) {
            return parse_unary(out);
        }
        if (consume("-") || consume("－")) {
            ExprValue inner;
            if (!parse_unary(inner)) return false;
            out = inner;
            if (inner.kind == ExprValue::Kind::Double) {
                out.d = -inner.d;
            } else if (inner.kind == ExprValue::Kind::UInt) {
                out.kind = ExprValue::Kind::Int;
                out.i = static_cast<int64_t>(0ull - inner.u);
            } else if (inner.kind == ExprValue::Kind::Text) {
                fail("文本不能取负");
                return false;
            } else {
                out.kind = ExprValue::Kind::Int;
                out.i = static_cast<int64_t>(0ull - static_cast<uint64_t>(inner.i));
            }
            return true;
        }
        if (consume_word_icase("Not") || consume_word_icase("取反") || consume("!")) {
            ExprValue inner;
            if (!parse_unary(inner)) return false;
            out.kind = ExprValue::Kind::Bool;
            out.b = !expr_is_truthy(inner);
            out.i = out.b ? 1 : 0;
            return true;
        }
        return parse_primary(out);
    }

    bool parse_mul(ExprValue& out) {
        if (!parse_unary(out)) return false;
        for (;;) {
            skip_ws();
            char op = 0;
            if (consume("\\")) op = '\\';
            else if (consume("*") || consume("×")) op = '*';
            else if (consume("/") || consume("÷")) op = '/';
            else if (consume("%") || consume_word_icase("Mod")) op = '%';
            else return true;

            ExprValue rhs;
            if (!parse_unary(rhs)) return false;
            if (out.kind == ExprValue::Kind::Text || rhs.kind == ExprValue::Kind::Text) {
                fail("文本不能参加算术运算");
                return false;
            }
            if (out.kind == ExprValue::Kind::Double || rhs.kind == ExprValue::Kind::Double) {
                const double a = expr_to_double(out);
                const double b = expr_to_double(rhs);
                if (op != '*' && b == 0.0) { fail("除数为零"); return false; }
                out.kind = ExprValue::Kind::Double;
                if (op == '*') out.d = a * b;
                else if (op == '%') out.d = std::fmod(a, b);
                else if (op == '\\') out.d = std::trunc(a / b);
                else out.d = a / b;
            } else if (out.kind == ExprValue::Kind::UInt || rhs.kind == ExprValue::Kind::UInt) {
                const uint64_t a = out.kind == ExprValue::Kind::UInt ? out.u : static_cast<uint64_t>(out.i);
                const uint64_t b = rhs.kind == ExprValue::Kind::UInt ? rhs.u : static_cast<uint64_t>(rhs.i);
                if (op != '*' && b == 0u) { fail("除数为零"); return false; }
                out.kind = ExprValue::Kind::UInt;
                if (op == '*') out.u = a * b;
                else if (op == '%') out.u = a % b;
                else out.u = a / b;
            } else {
                if (op != '*' && rhs.i == 0) { fail("除数为零"); return false; }
                out.kind = ExprValue::Kind::Int;
                if (op == '*') {
                    out.i = static_cast<int64_t>(static_cast<uint64_t>(out.i) * static_cast<uint64_t>(rhs.i));
                } else if (out.i == std::numeric_limits<int64_t>::min() && rhs.i == -1) {
                    fail("整数溢出");
                    return false;
                } else if (op == '%') {
                    out.i %= rhs.i;
                } else {
                    out.i /= rhs.i;
                }
            }
        }
    }

    bool parse_add(ExprValue& out) {
        if (!parse_mul(out)) return false;
        for (;;) {
            skip_ws();
            char op = 0;
            if (consume("+") || consume("＋")) op = '+';
            else if (consume("-") || consume("－")) op = '-';
            else if (consume("&")) op = '&';
            else return true;

            ExprValue rhs;
            if (!parse_mul(rhs)) return false;
            if (op == '&' || (op == '+' && (out.kind == ExprValue::Kind::Text || rhs.kind == ExprValue::Kind::Text))) {
                out.text = expr_value_text(out, false) + expr_value_text(rhs, false);
                out.kind = ExprValue::Kind::Text;
                continue;
            }
            if (out.kind == ExprValue::Kind::Text || rhs.kind == ExprValue::Kind::Text) {
                fail("文本不能参加减法运算");
                return false;
            }
            if (out.kind == ExprValue::Kind::Double || rhs.kind == ExprValue::Kind::Double) {
                const double a = expr_to_double(out);
                const double b = expr_to_double(rhs);
                out.kind = ExprValue::Kind::Double;
                out.d = (op == '+') ? (a + b) : (a - b);
            } else if (out.kind == ExprValue::Kind::UInt || rhs.kind == ExprValue::Kind::UInt) {
                const uint64_t a = out.kind == ExprValue::Kind::UInt ? out.u : static_cast<uint64_t>(out.i);
                const uint64_t b = rhs.kind == ExprValue::Kind::UInt ? rhs.u : static_cast<uint64_t>(rhs.i);
                out.kind = ExprValue::Kind::UInt;
                out.u = (op == '+') ? (a + b) : (a - b);
            } else {
                out.kind = ExprValue::Kind::Int;
                const uint64_t a = static_cast<uint64_t>(out.i);
                const uint64_t b = static_cast<uint64_t>(rhs.i);
                out.i = static_cast<int64_t>((op == '+') ? (a + b) : (a - b));
            }
        }
    }

    static int compare_values(const ExprValue& a, const ExprValue& b) {
        if (a.kind == ExprValue::Kind::Text || b.kind == ExprValue::Kind::Text) {
            const std::string sa = expr_value_text(a, false);
            const std::string sb = expr_value_text(b, false);
            return sa < sb ? -1 : (sa > sb ? 1 : 0);
        }
        if (a.kind == ExprValue::Kind::Double || b.kind == ExprValue::Kind::Double) {
            const double x = expr_to_double(a);
            const double y = expr_to_double(b);
            return x < y ? -1 : (x > y ? 1 : 0);
        }
        if (a.kind == ExprValue::Kind::UInt && b.kind == ExprValue::Kind::UInt) {
            return a.u < b.u ? -1 : (a.u > b.u ? 1 : 0);
        }
        if (a.kind == ExprValue::Kind::UInt) {
            const int64_t y = b.kind == ExprValue::Kind::Bool ? (b.b ? 1 : 0) : b.i;
            if (y < 0) return 1;
            const uint64_t yu = static_cast<uint64_t>(y);
            return a.u < yu ? -1 : (a.u > yu ? 1 : 0);
        }
        if (b.kind == ExprValue::Kind::UInt) {
            const int64_t x = a.kind == ExprValue::Kind::Bool ? (a.b ? 1 : 0) : a.i;
            if (x < 0) return -1;
            const uint64_t xu = static_cast<uint64_t>(x);
            return xu < b.u ? -1 : (xu > b.u ? 1 : 0);
        }
        const int64_t x = a.kind == ExprValue::Kind::Bool ? (a.b ? 1 : 0) : a.i;
        const int64_t y = b.kind == ExprValue::Kind::Bool ? (b.b ? 1 : 0) : b.i;
        return x < y ? -1 : (x > y ? 1 : 0);
    }

    bool parse_rel(ExprValue& out) {
        if (!parse_add(out)) return false;
        for (;;) {
            skip_ws();
            int op = 0; // 1:=, 2:<>, 3:<, 4:>, 5:<=, 6:>=
            if (consume("<>") || consume("!=") || consume("≠")) op = 2;
            else if (consume("<=") || consume("≤")) op = 5;
            else if (consume(">=") || consume("≥")) op = 6;
            else if (consume("==") || consume("=") || consume("＝")) op = 1;
            else if (consume("<") || consume("＜")) op = 3;
            else if (consume(">") || consume("＞")) op = 4;
            else return true;

            ExprValue rhs;
            if (!parse_add(rhs)) return false;
            const int cmp = compare_values(out, rhs);
            bool res = false;
            switch (op) {
                case 1: res = (cmp == 0); break;
                case 2: res = (cmp != 0); break;
                case 3: res = (cmp < 0);  break;
                case 4: res = (cmp > 0);  break;
                case 5: res = (cmp <= 0); break;
                case 6: res = (cmp >= 0); break;
                default: break;
            }
            out.kind = ExprValue::Kind::Bool;
            out.b = res;
            out.i = res ? 1 : 0;
        }
    }

    bool parse_and(ExprValue& out) {
        if (!parse_rel(out)) return false;
        for (;;) {
            skip_ws();
            if (!consume_word_icase("And") && !consume("&&") && !consume("且")) return true;
            ExprValue rhs;
            if (!parse_rel(rhs)) return false;
            const bool r = expr_is_truthy(out) && expr_is_truthy(rhs);
            out.kind = ExprValue::Kind::Bool;
            out.b = r;
            out.i = r ? 1 : 0;
        }
    }

    bool parse_or(ExprValue& out) {
        if (!parse_and(out)) return false;
        for (;;) {
            skip_ws();
            if (!consume_word_icase("Or") && !consume("||") && !consume("或")) return true;
            ExprValue rhs;
            if (!parse_and(rhs)) return false;
            const bool r = expr_is_truthy(out) || expr_is_truthy(rhs);
            out.kind = ExprValue::Kind::Bool;
            out.b = r;
            out.i = r ? 1 : 0;
        }
    }
};

} // namespace

namespace debug_detail {

std::string quote_text_preview(std::string_view text) {
    size_t limit = std::min<size_t>(text.size(), 200u);
    // 避免在 UTF-8 字符中间截断，监视表达式仍使用完整文本。
    if (limit < text.size()) {
        while (limit && (static_cast<unsigned char>(text[limit]) & 0xC0u) == 0x80u) --limit;
    }
    std::string out;
    out.reserve(limit + 5);
    out.push_back('"');
    for (size_t i = 0; i < limit; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\r') out += "\\r";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else out.push_back(static_cast<char>(c));
    }
    if (limit < text.size()) out += "...";
    out.push_back('"');
    return out;
}

void format_scalar(DebugVariableSnapshot& snap) {
    const uint64_t bits = static_cast<uint64_t>(snap.raw_hi) << 32u | snap.raw_lo;
    ExprValue value;
    if (snap.type_id == edk::abi::Raw(edk::abi::SystemDataType::DateTime)) {
        double serial = 0.0;
        std::memcpy(&serial, &bits, sizeof(serial));
        snap.value_text = format_ole_date(serial);
    } else if (snapshot_to_expr_value(snap, value)) {
        snap.value_text = expr_value_text(value);
    } else {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), snap.width == 8u ? "0x%016llX" : "0x%08llX",
                      static_cast<unsigned long long>(bits));
        snap.value_text = buf;
    }
}


} // namespace debug_detail

std::string format_debug_type_name(uint32_t type_id) {
    if (type_id == edk::abi::kJsonDataType) return "JSON";
    if (type_id == edk::abi::kTimerDataType) return "定时器";
    switch (static_cast<edk::abi::SystemDataType>(type_id)) {
        case edk::abi::SystemDataType::Byte:         return "字节型";
        case edk::abi::SystemDataType::Short:        return "短整数型";
        case edk::abi::SystemDataType::Int:          return "整数型";
        case edk::abi::SystemDataType::Int64:        return "长整数型";
        case edk::abi::SystemDataType::UInt16:       return "短正整数型";
        case edk::abi::SystemDataType::UInt32:       return "正整数型";
        case edk::abi::SystemDataType::UInt64:       return "长正整数型";
        case edk::abi::SystemDataType::PlatformInt:  return "平台整数型";
        case edk::abi::SystemDataType::PlatformUInt: return "平台正整数型";
        case edk::abi::SystemDataType::Float:        return "小数型";
        case edk::abi::SystemDataType::Double:       return "双精度小数型";
        case edk::abi::SystemDataType::Bool:         return "逻辑型";
        case edk::abi::SystemDataType::DateTime:     return "日期时间型";
        case edk::abi::SystemDataType::Text:         return "文本型";
        case edk::abi::SystemDataType::Bin:          return "字节集";
        case edk::abi::SystemDataType::SubPtr:       return "子程序指针";
        case edk::abi::SystemDataType::All:          return "通用型";
        default: {
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "类型_0x%08X", static_cast<unsigned>(type_id));
            return buf;
        }
    }
}

DebugExprResult evaluate_debug_expression(
    std::string_view expr_utf8,
    const std::vector<DebugVariableSnapshot>& variables,
    uint32_t active_handler_id) {
    DebugExprResult out;
    if (expr_utf8.size() > 512u) {
        out.error = "表达式过长";
        return out;
    }
    ExprParser parser{expr_utf8, 0u, variables, active_handler_id, false, {}};
    parser.skip_ws();
    if (parser.pos >= expr_utf8.size()) {
        out.error = "表达式为空";
        return out;
    }
    ExprValue val;
    if (!parser.parse_or(val)) {
        out.error = parser.error.empty() ? "表达式语法错误" : parser.error;
        return out;
    }
    parser.skip_ws();
    if (parser.pos < expr_utf8.size()) {
        out.error = "表达式尾部存在多余内容";
        return out;
    }
    out.ok = true;
    out.is_truthy = expr_is_truthy(val);
    out.type_name = expr_type_name(val);
    out.value_text = expr_value_text(val, true);
    return out;
}

} // namespace easycore_ide::core
