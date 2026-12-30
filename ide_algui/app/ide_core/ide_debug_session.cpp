#include "ide_debug_session.hpp"
#include "ide_debug_link.hpp"
#include "edk/source_debug.hpp"

#include "ide_project_store.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/handler_blocks.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <span>
#include <thread>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

#include "ide_debug_values.hpp"

namespace easycore_ide::core {

namespace {

namespace protocol = easyc::source_debug;
namespace wire = protocol::wire;
namespace values = protocol::values;
static_assert(static_cast<uint32_t>(DebugStepMode::Into) == wire::Into &&
              static_cast<uint32_t>(DebugStepMode::Over) == wire::Over &&
              static_cast<uint32_t>(DebugStepMode::Out) == wire::Out);

#ifdef _WIN32
constexpr DWORD kStatusWx86SingleStep = 0x4000001Eu;
constexpr DWORD kStatusWx86Breakpoint = 0x4000001Fu;
#endif

// 1. 跨平台工具函数：类型名 / OLE 日期 / 字符串 / 语句行提取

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

// 2. 跨平台 UTF-8 调试表达式求值器（参考 ide/src/ide/debug_expression.inl，纯 C++20）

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
        case ExprValue::Kind::Text:   return quote_strings ? quote_text_preview(v.text) : v.text;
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

// 3. 跨平台纯 C++20 语句步进规划器（零 Win32 / 零 ecode_token.h）

struct StepSource {
    uint32_t             id = 0;
    bool                 enter = true;
    std::vector<uint8_t> code;
    std::vector<uint8_t> regions;
    std::vector<uint32_t> mapped;
};

struct StepFrame {
    uint32_t handler = 0;
    uint32_t source = 0xFFFFFFFFu;
    uint64_t frame = 0;
};

struct StepTarget {
    uint32_t handler = 0;
    uint32_t source = 0;
};

struct TokenScanner {
    static constexpr uint32_t kMaxDepth = 64u;
    static constexpr uint32_t kMaxSpan  = 0x40000u;

    static uint32_t read_u32(std::span<const uint8_t> s, size_t at) {
        uint32_t v = 0;
        std::memcpy(&v, s.data() + at, 4);
        return v;
    }

    static uint16_t read_u16(std::span<const uint8_t> s, size_t at) {
        uint16_t v = 0;
        std::memcpy(&v, s.data() + at, 2);
        return v;
    }

    static uint32_t index_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (at >= s.size() || depth > kMaxDepth) return 0u;
        switch (static_cast<Token>(s[at])) {
            case Token::IntegerArrayIndex: return at + 5u <= s.size() ? 5u : 0u;
            case Token::ReferenceBegin:    return chain_len(s, at, depth + 1u);
            case Token::CallExpression:
            case Token::CallExpressionVariant:
                return token_len(s, at, depth + 1u);
            default:
                return 0u;
        }
    }

    static uint32_t chain_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (depth > kMaxDepth || at + 5u > s.size() || s[at] != TokenByte(Token::ReferenceBegin))
            return 0u;
        size_t pos = at + 5u;
        uint32_t guard = 0u;
        while (pos < s.size() && guard++ < kMaxSpan) {
            switch (static_cast<Token>(s[pos])) {
                case Token::ReferenceEnd:
                    return static_cast<uint32_t>(pos - at) + 1u;
                case Token::MemberAccess:
                    pos += 9u;
                    break;
                case Token::IntegerArrayIndex:
                    pos += 5u;
                    break;
                case Token::ArrayIndexBegin: {
                    const uint32_t n = index_len(s, pos + 1u, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += 1u + n;
                    break;
                }
                case Token::ReferenceBegin: {
                    const uint32_t n = chain_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                    break;
                }
                case Token::CallExpression:
                case Token::CallExpressionVariant: {
                    const uint32_t n = token_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                    break;
                }
                default:
                    return 0u;
            }
            if (pos > s.size()) return 0u;
        }
        return 0u;
    }

    static uint32_t args_len(std::span<const uint8_t> s, size_t at) {
        using namespace eobjparse::program;
        size_t pos = at;
        while (pos < s.size() && pos - at < kMaxSpan) {
            if (s[pos] == TokenByte(Token::ArgumentsEnd))
                return static_cast<uint32_t>(pos - at) + 1u;
            const uint32_t n = token_len(s, pos, 0u);
            if (n == 0u) return 0u;
            pos += n;
        }
        return 0u;
    }

    static bool call_layout(std::span<const uint8_t> s, size_t at,
                            uint32_t& head, uint32_t& target, uint32_t& args) {
        using namespace eobjparse::program;
        if (at > s.size() || s.size() - at < kCallPrefixTargetBase) return false;
        const uint32_t first_len = read_u32(s, at + kCallPrefixTextLenOffset);
        if (first_len > s.size() - at - kCallPrefixSecondLenBase) return false;
        const size_t second_at = at + kCallPrefixSecondLenBase + first_len;
        if (s.size() - second_at < 4u) return false;
        const uint32_t second_len = read_u32(s, second_at);
        if (second_len > s.size() - second_at - 4u) return false;
        head = first_len + second_len + static_cast<uint32_t>(kCallPrefixTargetBase);
        if (head >= s.size() - at) return false;
        target = (s[at + head] == TokenByte(Token::NoCallTarget))
                     ? 1u
                     : chain_len(s, at + head, 1u);
        if (target == 0u) return false;
        args = args_len(s, at + head + target);
        return args != 0u;
    }

    static uint32_t format_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        if (depth > kMaxDepth) return 0u;
        uint32_t h = 0, t = 0, a = 0;
        if (!call_layout(s, at, h, t, a)) return 0u;
        return h + t + a;
    }

    static uint32_t token_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (depth > kMaxDepth || at >= s.size()) return 0u;
        switch (static_cast<Token>(s[at])) {
            case Token::ArgumentsEnd:
                return 1u;
            case Token::NumberLiteral:
            case Token::UInt64Literal:
            case Token::DateTimeLiteral:
            case Token::SdkTypeElement:
                return s.size() - at >= 9u ? 9u : 0u;
            case Token::BooleanLiteral:
                return s.size() - at >= 3u ? 3u : 0u;
            case Token::TextLiteral: {
                if (s.size() - at < 5u) return 0u;
                const uint32_t len = read_u32(s, at + 1u);
                return len <= s.size() - at - 5u ? len + 5u : 0u;
            }
            case Token::ProjectConstant:
            case Token::LibraryConstant:
            case Token::SubprogramAddress:
                return s.size() - at >= 5u ? 5u : 0u;
            case Token::VariableReference: {
                const uint32_t n = chain_len(s, at + 1u, depth + 1u);
                return n == 0u ? 0u : n + 1u;
            }
            case Token::ArrayLiteralBegin: {
                size_t pos = at + 1u;
                uint32_t guard = 0u;
                while (pos < s.size() && s[pos] != TokenByte(Token::ArrayLiteralEnd) && guard++ < kMaxSpan) {
                    const uint32_t n = token_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                }
                return pos < s.size() ? static_cast<uint32_t>(pos - at) + 1u : 0u;
            }
            case Token::CallExpression:
            case Token::CallExpressionVariant: {
                const uint32_t n = format_len(s, at + 1u, depth + 1u);
                return n == 0u ? 0u : n + 1u;
            }
            default:
                return 1u;
        }
    }
};

struct StepPlanner {
    std::vector<StepSource> sources;
    std::vector<StepFrame>  frames;
    std::vector<StepTarget> targets;
    std::vector<StepTarget> blocked;
    bool                    valid = true;

    const StepSource* find(uint32_t id) const {
        for (const auto& s : sources) {
            if (s.id == id) return &s;
        }
        return nullptr;
    }

    uint32_t call_len(const StepSource& h, uint32_t at) {
        const uint32_t n = TokenScanner::format_len(h.code, at, 0u);
        if (n == 0u || n > h.code.size() - at) {
            valid = false;
            return 0u;
        }
        return n;
    }

    uint32_t operand_len(const StepSource& h, uint32_t at) {
        const uint32_t n = TokenScanner::token_len(h.code, at, 0u);
        if (n == 0u || n > h.code.size() - at) {
            valid = false;
            return 0u;
        }
        return n;
    }

    int region_len(const StepSource& h, uint32_t at) {
        using namespace eobjparse::program;
        uint32_t p = at;
        int nesting = 0;
        while (p < h.code.size()) {
            const uint8_t tag = h.code[p];
            if (tag == TokenByte(Token::IfStatement))
                nesting += 2;
            else if (tag == TokenByte(Token::IfTrueStatement) ||
                     tag == TokenByte(Token::CaseStatement) ||
                     tag == TokenByte(Token::DefaultSeparator) ||
                     tag == TokenByte(Token::LoopBegin))
                ++nesting;
            else if (ClassOfToken(tag) == TokenClass::Separator) {
                if (nesting == 0) return static_cast<int>(p - at + 1u);
                --nesting;
            }
            const uint32_t n = IsStatementTag(tag) ? (1u + call_len(h, p + 1u)) : 1u;
            if (!valid) return -1;
            p += n;
        }
        valid = false;
        return -1;
    }

    bool add_target(uint32_t handler, uint32_t source) {
        const StepSource* h = find(handler);
        if (!h) return false;
        if (std::find(h->mapped.begin(), h->mapped.end(), source) == h->mapped.end())
            return false;
        for (const auto& b : blocked) {
            if (b.handler == handler && b.source == source) return false;
        }
        for (const auto& t : targets) {
            if (t.handler == handler && t.source == source) return false;
        }
        targets.push_back({handler, source});
        return true;
    }

    bool reserved_key(const StepSource& h, uint32_t prefix, uint16_t& key) {
        using namespace eobjparse::program;
        if (prefix > h.code.size() || h.code.size() - prefix < kCallPrefixFlagsOffset) {
            valid = false;
            return false;
        }
        const uint16_t lib = TokenScanner::read_u16(h.code, prefix + kCallPrefixLibraryOffset);
        const uint32_t cmd = TokenScanner::read_u32(h.code, prefix);
        if (lib == 0u) {
            // krnln 控制流命令映射：11=到循环尾(12), 12=跳出循环(13), 13=返回(14), 14=结束(15)
            if (cmd == 11u) { key = 12u; return true; }
            if (cmd == 12u) { key = 13u; return true; }
            if (cmd == 13u) { key = 14u; return true; }
            if (cmd == 14u) { key = 15u; return true; }
        }
        return false;
    }

    bool target_calls(const StepSource& h, uint32_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (depth > 64u || at + 5u > h.code.size()) {
            valid = false;
            return false;
        }
        uint32_t p = at + 5u;
        while (p < h.code.size() && valid) {
            switch (static_cast<Token>(h.code[p])) {
                case Token::CallExpression:
                case Token::CallExpressionVariant:
                    if (enter_call(h, p + 1u, depth + 1u)) return true;
                    p += 1u + call_len(h, p + 1u);
                    break;
                case Token::ReferenceEnd:
                    return false;
                case Token::ReferenceBegin: {
                    if (target_calls(h, p, depth + 1u)) return true;
                    const uint32_t cl = TokenScanner::chain_len(h.code, p, 0u);
                    if (cl == 0u) { valid = false; return false; }
                    p += cl;
                    break;
                }
                case Token::MemberAccess:
                    p += 9u;
                    break;
                case Token::ArrayIndexBegin:
                    ++p;
                    break;
                case Token::IntegerArrayIndex:
                    p += 5u;
                    break;
                default:
                    valid = false;
                    return false;
            }
        }
        if (p >= h.code.size()) valid = false;
        return false;
    }

    bool enter_call(const StepSource& h, uint32_t prefix, uint32_t depth = 0u) {
        using namespace eobjparse::program;
        if (depth > 64u) {
            valid = false;
            return false;
        }
        uint32_t head = 0, target = 0, args = 0;
        if (!TokenScanner::call_layout(h.code, prefix, head, target, args)) {
            valid = false;
            return false;
        }
        if (TokenScanner::read_u16(h.code, prefix + kCallPrefixLibraryOffset) == CallLibrary::kUserSubprogram) {
            const StepSource* callee = find(TokenScanner::read_u32(h.code, prefix));
            if (callee && callee->enter && !callee->mapped.empty() &&
                add_target(callee->id, callee->mapped[0])) {
                return true;
            }
        }
        uint32_t p = prefix + head + target;
        const uint32_t end_pos = prefix + head + target + args;
        while (p < h.code.size() && p < end_pos && h.code[p] != TokenByte(Token::ArgumentsEnd) && valid) {
            const auto tag = static_cast<Token>(h.code[p]);
            if (tag == Token::VariableReference && target_calls(h, p + 1u, depth + 1u)) return true;
            if ((tag == Token::CallExpression || tag == Token::CallExpressionVariant) &&
                enter_call(h, p + 1u, depth + 1u)) {
                return true;
            }
            p += operand_len(h, p);
        }
        if (p >= end_pos) valid = false;
        return false;
    }

    bool scan(uint32_t handler, uint32_t frame_idx, uint32_t offset) {
        using namespace eobjparse::program;
        const StepSource* h = find(handler);
        if (!h) return false;
        uint32_t p = offset;
        while (p < h->code.size() && valid) {
            const uint8_t raw = h->code[p++];
            const auto tag = static_cast<Token>(raw);
            if (tag == Token::ElseSeparator) {
                const int n = region_len(*h, p);
                if (n < 0) return false;
                p += static_cast<uint32_t>(n);
            } else if (tag == Token::CaseBranchEnd) {
                if (p >= h->code.size()) { valid = false; return false; }
                uint8_t end = h->code[p++];
                while (end != TokenByte(Token::DefaultSeparator) && valid) {
                    p += call_len(*h, p);
                    const int n = region_len(*h, p);
                    if (n < 0) return false;
                    p += static_cast<uint32_t>(n);
                    if (p >= h->code.size()) { valid = false; return false; }
                    end = h->code[p++];
                }
                const int n = region_len(*h, p);
                if (n < 0) return false;
                p += static_cast<uint32_t>(n);
            } else if (IsStatementTag(raw)) {
                if (add_target(handler, p - 1u)) return true;
                p += call_len(*h, p);
            } else if ((raw >= TokenByte(Token::EmptyArgument) && raw <= TokenByte(Token::LibraryConstant)) ||
                       tag == Token::SubprogramAddress || tag == Token::ArrayLiteralBegin ||
                       tag == Token::SdkTypeElement || tag == Token::UInt64Literal) {
                --p;
                p += operand_len(*h, p);
            } else if (tag == Token::ReferenceBegin || tag == Token::IntegerArrayIndex) {
                p += 4u;
            } else if (tag == Token::MemberAccess) {
                p += 8u;
            }
        }
        if (!valid) return false;
        if (frame_idx + 1u < frames.size()) {
            const StepFrame& next = frames[frame_idx + 1u];
            const StepSource* caller = find(next.handler);
            if (caller && next.source != 0xFFFFFFFFu) {
                uint32_t after = next.source + 1u;
                after += call_len(*caller, after);
                if (valid) return scan(next.handler, frame_idx + 1u, after);
            }
        }
        return false;
    }

    bool plan(uint32_t mode) {
        using namespace eobjparse::program;
        targets.clear();
        valid = true;
        if (frames.empty()) return true;
        if (mode == 1u) {
            const StepSource* h = find(frames[0].handler);
            if (h && frames[0].source != 0xFFFFFFFFu && enter_call(*h, frames[0].source + 1u))
                return valid;
        }
        uint32_t frame_idx = (mode == 3u && frames.size() > 1u) ? 1u : 0u;
        bool normalize = false;
        for (; frame_idx < frames.size() && valid; ++frame_idx) {
            const StepFrame& f = frames[frame_idx];
            const StepSource* h = find(f.handler);
            if (!h || f.source == 0xFFFFFFFFu) return valid;
            uint32_t source = f.source;
            if (normalize) {
                normalize = false;
                uint32_t last = 0u, p = 0u;
                while (p < h->code.size() && p <= source && valid) {
                    if (IsStatementTag(h->code[p])) {
                        last = p;
                        p += 1u + call_len(*h, p + 1u);
                    } else {
                        ++p;
                    }
                }
                source = last;
            }
            if (source >= h->code.size()) {
                valid = false;
                break;
            }
            const auto tag = static_cast<Token>(h->code[source]);
            uint32_t after = source + 1u;
            after += call_len(*h, after);
            if (!valid) break;
            uint16_t key = 0u;
            const bool info = reserved_key(*h, source + 1u, key);
            if (!valid) break;
            if (info && key == 14u) { // 返回
                normalize = true;
                continue;
            }
            if (info && key == 15u) return valid; // 结束
            if (info && (key == 12u || key == 13u)) { // 到循环尾 / 跳出循环
                if (key == 12u) {
                    std::vector<uint32_t> loops;
                    uint32_t p = 0u;
                    while (p < h->code.size() && valid) {
                        const uint8_t t = h->code[p++];
                        if (t == TokenByte(Token::LoopBegin)) {
                            loops.push_back(p - 1u);
                        } else if (t == TokenByte(Token::LoopTail) && !loops.empty()) {
                            const uint32_t start = loops.back();
                            if (start >= after || p < after) loops.pop_back();
                            else { scan(h->id, frame_idx, start); break; }
                        }
                        if (IsStatementTag(t)) p += call_len(*h, p);
                    }
                }
                uint32_t depth = 0u, p = after;
                while (p < h->code.size() && valid) {
                    const uint8_t t = h->code[p++];
                    if (t == TokenByte(Token::LoopBegin)) {
                        ++depth;
                    } else if (t == TokenByte(Token::LoopTail)) {
                        if (depth == 0u) {
                            if (key == 13u) p += call_len(*h, p);
                            else --p;
                            scan(h->id, frame_idx, p);
                            break;
                        }
                        --depth;
                    }
                    if (IsStatementTag(t)) p += call_len(*h, p);
                }
                return valid;
            }
            scan(h->id, frame_idx, after);
            if (!valid) break;
            if (tag == Token::IfStatement || tag == Token::IfTrueStatement || tag == Token::CaseStatement) {
                const int n = region_len(*h, after);
                if (n >= 0) scan(h->id, frame_idx, after + static_cast<uint32_t>(n));
            } else if (tag == Token::LoopBegin) {
                const int n = region_len(*h, after);
                if (n >= 0) {
                    uint32_t p = after + static_cast<uint32_t>(n) + 1u;
                    p += call_len(*h, p);
                    if (valid) scan(h->id, frame_idx, p);
                }
            } else if (tag == Token::LoopTail) {
                for (size_t r = 0; r + kBlockPairRecordBytes <= h->regions.size(); r += kBlockPairRecordBytes) {
                    if (h->regions[r] == 3u && TokenScanner::read_u32(h->regions, r + kBlockPairEndOffset) == source) {
                        uint32_t p = TokenScanner::read_u32(h->regions, r + kBlockPairStartOffset) + 1u;
                        p += call_len(*h, p);
                        if (valid) scan(h->id, frame_idx, p);
                        break;
                    }
                }
            }
            return valid;
        }
        return valid;
    }
};

// 4. .debug.bin 载荷数据结构（跨平台解析）

struct RawDebugPoint {
    uint32_t handler = 0;
    uint32_t source = 0;
    uint32_t code = 0;
    uint32_t marked = 0;
};

struct RawDebugHandler {
    uint32_t handler = 0;
    uint32_t start = 0;
    uint32_t size = 0;
};

struct RawDebugVariable {
    uint32_t handler = 0;
    uint32_t id = 0;
    uint32_t offset = 0;
    uint32_t width = 0;
    uint32_t group = 0; // 1=参数(x86栈), 2=局部(bp-off), 3=全局/程序集(varBase+off), 4=局部(bp+off), 5=间接参数(bp-off), 6=间接参数(bp+off)
};

struct ParsedDebugPayload {
    bool                          llvm_debug_map = false;
    bool                          runtime_reports_image = false;
    std::vector<RawDebugHandler>  handlers;
    std::vector<RawDebugPoint>    points;
    std::vector<RawDebugVariable> variables;
    std::vector<wire::DebugField> fields;
    std::vector<uint8_t>          legacy_bytes;

    bool load_file(const std::string& path_utf8, std::string& out_error) {
        handlers.clear();
        points.clear();
        variables.clear();
        fields.clear();
        legacy_bytes.clear();
        llvm_debug_map = false;
        runtime_reports_image = false;

        if (path_utf8.empty()) {
            out_error = "调试映射文件 (.debug.bin) 路径为空";
            return false;
        }
        std::ifstream ifs(utf8_to_fs_path(path_utf8), std::ios::binary);
        if (!ifs) {
            out_error = "无法打开调试映射文件：" + path_utf8;
            return false;
        }
        uint32_t hdr[4]{};
        if (!ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr))) {
            out_error = "调试映射文件头不完整";
            return false;
        }
        const bool is_llvm = (hdr[0] == protocol::LlvmMapSignature);
        const bool sig_ok = is_llvm || hdr[0] == protocol::MapSignature || hdr[0] == protocol::LegacyMapSignature;
        const bool bytes_ok = is_llvm ? (hdr[1] == 0u) : (hdr[1] >= 88u && hdr[1] <= 128u * 1024u * 1024u);
        if (!sig_ok || !bytes_ok || hdr[2] > 1000000u || hdr[3] > 100000u) {
            out_error = "调试映射文件签名或长度非法";
            return false;
        }
        llvm_debug_map = is_llvm;
        runtime_reports_image = is_llvm || (hdr[0] == protocol::MapSignature);

        handlers.resize(hdr[3]);
        points.resize(hdr[2]);
        legacy_bytes.resize(hdr[1]);
        if (hdr[3] > 0u && !ifs.read(reinterpret_cast<char*>(handlers.data()),
                                     static_cast<std::streamsize>(hdr[3] * sizeof(RawDebugHandler)))) {
            out_error = "调试映射 handler 表截断";
            return false;
        }
        if (hdr[2] > 0u && !ifs.read(reinterpret_cast<char*>(points.data()),
                                     static_cast<std::streamsize>(hdr[2] * sizeof(RawDebugPoint)))) {
            out_error = "调试映射源码点表截断";
            return false;
        }
        uint32_t var_count = 0u;
        if (!ifs.read(reinterpret_cast<char*>(&var_count), sizeof(var_count)) || var_count > 100000u) {
            out_error = "调试映射变量表计数非法";
            return false;
        }
        variables.resize(var_count);
        if (var_count > 0u && !ifs.read(reinterpret_cast<char*>(variables.data()),
                                        static_cast<std::streamsize>(var_count * sizeof(RawDebugVariable)))) {
            out_error = "调试映射变量表截断";
            return false;
        }
        if (hdr[1] > 0u && !ifs.read(reinterpret_cast<char*>(legacy_bytes.data()),
                                     static_cast<std::streamsize>(hdr[1]))) {
            out_error = "调试映射容器字节截断";
            return false;
        }
        if (is_llvm && ifs.peek() != std::char_traits<char>::eof()) {
            uint32_t count = 0;
            if (!ifs.read(reinterpret_cast<char*>(&count), sizeof(count)) || count > 100000) {
                out_error = "调试映射成员计数非法";
                return false;
            }
            fields.resize(count);
            if (!ifs.read(reinterpret_cast<char*>(fields.data()), count * sizeof(wire::DebugField))) {
                out_error = "调试映射成员表截断";
                return false;
            }
        }
        if (ifs.peek() != std::char_traits<char>::eof()) {
            out_error = "调试映射文件尾部存在多余字节";
            return false;
        }
        for (const auto& pt : points) {
            bool found = false;
            for (const auto& h : handlers) {
                if (pt.handler == h.handler && pt.code >= h.start && (pt.code - h.start) < h.size) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                out_error = "调试映射源码点超出子程序范围";
                return false;
            }
        }
        return true;
    }
};

struct VarDeclInfo {
    std::string name;
    uint32_t    type_id = 0;
    uint32_t    flags = 0;
    uint32_t    owner_id = 0;
    uint32_t    group = 0; // 1=参数, 2=局部, 3=程序集, 4=全局
    bool        is_array = false;
};

// 工程符号只来自这次编译的源码快照，调试后端只提供语句与变量 ID。
struct SourceIndex {
    eobjparse::text::Charset target_charset = eobjparse::text::Charset::Gbk;
    std::unordered_map<uint32_t, VarDeclInfo> declarations;
    std::unordered_map<uint32_t, std::string> type_names;
    std::unordered_map<uint32_t, std::string> member_names;
    std::unordered_map<uint32_t, uint32_t>    asm_by_handler;
    std::unordered_map<uint32_t, std::string> handler_names;
    std::unordered_map<uint32_t, std::string> asm_names;
    std::unordered_map<uint32_t, std::vector<HandlerStatementRow>> stmt_rows_by_handler;

    void load(const eobjparse::Project& proj) {
        target_charset = proj.Charset();

        for (const auto& dt : proj.program.dataTypes) {
            type_names.emplace(dt.id, dt.name);
            for (const auto& m : dt.memberList) member_names.emplace(m.id, m.name);
        }
        for (const auto& g : proj.program.globals) {
            declarations.emplace(g.id, VarDeclInfo{g.name, g.type, g.flags, 0u, 4u, g.dimensions != 0u});
        }
        for (const auto& a : proj.program.assemblies) {
            asm_names.emplace(a.id, a.name);
            if (edk::ids::AssemblyKindOf(a.id) == edk::ids::AssemblyKind::Class) {
                type_names.emplace(a.id, a.name);
                declarations.emplace(a.id, VarDeclInfo{"_自身", a.id, 0, a.id, 3, false});
                for (const auto& m : a.variableList) member_names.emplace(m.id, m.name);
            }
            for (const auto& v : a.variableList) {
                declarations.emplace(v.id, VarDeclInfo{v.name, v.type, v.flags, a.id, 3u, v.dimensions != 0u});
            }
        }
        for (const auto& h : proj.program.handlers) {
            asm_by_handler.emplace(h.id, h.assembly);
            handler_names.emplace(h.id, h.name);
            stmt_rows_by_handler.emplace(h.id, collect_handler_statement_rows(h, target_charset));
            for (const auto& p : h.argumentVariables) {
                declarations.emplace(p.id, VarDeclInfo{p.name, p.type, p.flags, h.id, 1u,
                                                       p.dimensions != 0u || (p.flags & 0x08u) != 0u});
            }
            for (const auto& l : h.localVariables) {
                const VarDeclInfo info{l.name, l.type, l.flags, h.id, 2u, l.dimensions != 0u};
                declarations.emplace(l.id, info);
                // PrepareStaticLocals 会把静态局部迁入全局段并清掉高 4 位作用域（id &= 0x0FFFFFFF），
                // 调试符号表（.edbg / easy_debug_scope_0）里记录的都是迁移后的 ID。
                if ((l.flags & 0x01u) != 0u) {
                    declarations.emplace(l.id & 0x0FFFFFFFu, info);
                }
            }
        }
    }

    std::vector<DebugThread> build_ui_threads(std::span<const wire::Thread> threads) const {
        std::vector<DebugThread> result;
        result.reserve(threads.size());
        for (const auto& t : threads) {
            const auto name = handler_names.find(t.handler);
            if (name == handler_names.end()) result.push_back({t.tid, 0, {}});
            else result.push_back({t.tid, t.frames, name->second});
        }
        return result;
    }

    std::vector<DebugStackFrame> build_ui_frames(std::span<const StepFrame> stack) const {
        std::vector<DebugStackFrame> frames;
        frames.reserve(stack.size());
        for (const auto& sf : stack) {
            DebugStackFrame df;
            df.handler_id = sf.handler;
            df.stmt_offset = sf.source;
            df.frame_ebp = sf.frame;
            if (auto it = handler_names.find(sf.handler); it != handler_names.end())
                df.handler_name = it->second;
            if (auto ait = asm_by_handler.find(sf.handler); ait != asm_by_handler.end()) {
                if (auto nit = asm_names.find(ait->second); nit != asm_names.end())
                    df.assembly_name = nit->second;
            }
            if (auto rit = stmt_rows_by_handler.find(sf.handler); rit != stmt_rows_by_handler.end()) {
                for (size_t i = 0; i < rit->second.size(); ++i) {
                    if (rit->second[i].offset == sf.source) {
                        df.stmt_index = static_cast<int32_t>(i);
                        break;
                    }
                    if (rit->second[i].offset <= sf.source) {
                        df.stmt_index = static_cast<int32_t>(i);
                    }
                }
            }
            frames.push_back(std::move(df));
        }
        return frames;
    }
};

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

// Target pointers never reach this layer. Resolve both adapters' preorder rows
// against the project snapshot, then format and sort whole subtrees by scope.
std::vector<DebugVariableSnapshot> describe_rows(const SourceIndex& index, uint32_t handler,
                                                  const std::vector<values::Row>& rows,
                                                  uint32_t pointer_width) {
    std::vector<DebugVariableSnapshot> vars;
    vars.reserve(rows.size());
    std::vector<size_t> parents(rows.size(), rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& [var, text] = rows[i];
        DebugVariableSnapshot snap;
        snap.node = static_cast<uint32_t>(i + 1);
        snap.handler_id = handler;
        snap.var_id = var.id;
        snap.group = var.group;
        snap.type_id = var.type ? var.type : edk::abi::sdt_int;
        snap.is_array = (var.flags & wire::Array) != 0;
        if (!var.parent) {
            auto it = index.declarations.find(var.id);
            if (it == index.declarations.end()) continue;
            const auto& decl = it->second;
            const bool is_static_local = decl.group == 2u && (decl.flags & 0x01u) != 0u;
            const bool group_ok = decl.group == var.group || (is_static_local && var.group == 4u);
            if (!group_ok || (decl.group < 3 && decl.owner_id != handler)) continue;
            if (decl.group == 3) {
                auto owner = index.asm_by_handler.find(handler);
                if (owner == index.asm_by_handler.end() || owner->second != decl.owner_id) continue;
            }
            snap.group = decl.group;
            snap.is_static = is_static_local;
            snap.name = snap.display_name = decl.name;
        } else {
            if (var.parent > i || parents[var.parent - 1] >= vars.size()) continue;
            const auto& parent = vars[parents[var.parent - 1]];
            const bool child_group_ok = parent.group == var.group || (parent.group == 2u && parent.is_static && var.group == 4u);
            if (parent.depth >= values::MaxDepth || !parent.expanded || !child_group_ok) continue;
            snap.group = parent.group;
            snap.is_static = parent.is_static;
            snap.depth = parent.depth + 1;
            if (var.flags & wire::Range) {
                snap.display_name = "[" + std::to_string(var.lo) + " … " + std::to_string(var.hi) + "]";
                snap.name = parent.name;
            } else if (var.flags & wire::Element) {
                snap.display_name = "[" + std::to_string(var.id) + "]";
                snap.name = parent.name + snap.display_name;
            } else {
                auto m = index.member_names.find(var.id);
                if (m == index.member_names.end()) continue;
                snap.display_name = m->second;
                snap.name = parent.name + "." + snap.display_name;
            }
        }
        if (auto it = index.type_names.find(snap.type_id); it != index.type_names.end())
            snap.type_name = it->second;
        else snap.type_name = format_debug_type_name(snap.type_id);
        snap.width = var.width;
        snap.raw_lo = var.lo;
        snap.raw_hi = var.hi;
        snap.readable = (var.flags & wire::Readable) != 0;
        snap.expandable = (var.flags & wire::Expandable) != 0;
        snap.expanded = (var.flags & wire::Expanded) != 0;
        if (!snap.readable) {
            snap.value_text = "<不可读>";
        } else if (snap.is_array) {
            snap.readable = false;
            snap.type_name += "[]";
            if (!(var.flags & wire::Range))
                snap.value_text = (var.hi > 1 ? std::to_string(var.hi) + " 维，" : "") +
                                  std::to_string(var.lo) + " 项";
        } else if (var.flags & wire::Complex) {
            snap.readable = false;
            snap.value_text = snap.expandable ? std::to_string(var.lo) + " 个成员" :
                (var.hi || !index.type_names.contains(var.type) ? "<" + snap.type_name + ">" : "未初始化");
        } else if (var.flags & wire::Binary) {
            snap.value_text = "字节集 (" + std::to_string(var.lo) + " 字节)";
            for (unsigned char byte : text) {
                char hex[4]{};
                std::snprintf(hex, sizeof(hex), " %02X", static_cast<unsigned>(byte));
                snap.value_text += hex;
            }
            if (var.lo > text.size()) snap.value_text += " …";
        } else if (var.flags & wire::Truncated) {
            snap.readable = false;
            snap.value_text = quote_text_preview(text) + " (已截断)";
        } else {
            if (var.flags & wire::Text) snap.text_value = text;
            format_scalar(snap);
            snap.editable = !(var.flags & wire::ReadOnly) && var.width &&
                snap.type_id != edk::abi::Raw(detail::Scalar::DateTime) &&
                detail::scalar_width(snap.type_id, pointer_width) == var.width;
        }
        parents[i] = vars.size();
        vars.push_back(std::move(snap));
    }
    std::stable_sort(vars.begin(), vars.end(), [](const auto& a, const auto& b) { return a.group < b.group; });
    return vars;
}

struct BreakpointCondKey {
    uint32_t handler_id = 0;
    uint32_t stmt_offset = 0;
    bool operator==(const BreakpointCondKey& o) const noexcept {
        return handler_id == o.handler_id && stmt_offset == o.stmt_offset;
    }
};

struct BreakpointCondKeyHash {
    size_t operator()(const BreakpointCondKey& k) const noexcept {
        return std::hash<uint64_t>{}((static_cast<uint64_t>(k.handler_id) << 32u) | k.stmt_offset);
    }
};

struct BreakpointConditionState {
    std::string expr_utf8;
    int32_t     skip_count = 0;
    int32_t     hit_count = 0;
};

#ifdef _WIN32

struct TargetCtx {
    uint64_t ip = 0;
    uint64_t sp = 0;
    uint64_t bp = 0;
    uint64_t ax = 0;
    uint32_t flags = 0;
};

bool read_target_ctx(HANDLE thread, bool target_is_64, bool full, TargetCtx& out) {
#if defined(_WIN64)
    if (!target_is_64) {
        WOW64_CONTEXT wc{};
        wc.ContextFlags = full ? WOW64_CONTEXT_FULL : WOW64_CONTEXT_CONTROL;
        if (!::Wow64GetThreadContext(thread, &wc)) return false;
        out.ip = wc.Eip;
        out.sp = wc.Esp;
        out.bp = wc.Ebp;
        out.ax = wc.Eax;
        out.flags = wc.EFlags;
        return true;
    }
    CONTEXT c{};
    // Win64 中 Rbp 位于 CONTEXT_INTEGER，必须连同 CONTEXT_CONTROL 一并读取。
    c.ContextFlags = full ? CONTEXT_FULL : (CONTEXT_CONTROL | CONTEXT_INTEGER);
    if (!::GetThreadContext(thread, &c)) return false;
    out.ip = c.Rip;
    out.sp = c.Rsp;
    out.bp = c.Rbp;
    out.ax = c.Rax;
    out.flags = c.EFlags;
    return true;
#else
    if (target_is_64) return false;
    CONTEXT c{};
    c.ContextFlags = full ? CONTEXT_FULL : CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    out.ip = c.Eip;
    out.sp = c.Esp;
    out.bp = c.Ebp;
    out.ax = c.Eax;
    out.flags = c.EFlags;
    return true;
#endif
}

bool write_target_control(HANDLE thread, bool target_is_64, uint64_t new_ip, uint32_t new_flags) {
#if defined(_WIN64)
    if (!target_is_64) {
        WOW64_CONTEXT wc{};
        wc.ContextFlags = WOW64_CONTEXT_CONTROL;
        if (!::Wow64GetThreadContext(thread, &wc)) return false;
        wc.Eip = static_cast<DWORD>(new_ip);
        wc.EFlags = new_flags;
        return ::Wow64SetThreadContext(thread, &wc) != FALSE;
    }
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    c.Rip = new_ip;
    c.EFlags = new_flags;
    return ::SetThreadContext(thread, &c) != FALSE;
#else
    if (target_is_64) return false;
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    c.Eip = static_cast<DWORD>(new_ip);
    c.EFlags = new_flags;
    return ::SetThreadContext(thread, &c) != FALSE;
#endif
}

BOOL continue_debug_event_safe(DWORD pid, DWORD tid, DWORD status) {
    BOOL ok = FALSE;
    __try {
        ok = ::ContinueDebugEvent(pid, tid, status);
    } __except (GetExceptionCode() == EXCEPTION_INVALID_HANDLE ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
        ok = TRUE;
    }
    return ok;
}

void close_handle_safe(HANDLE& h) {
    if (!h || h == INVALID_HANDLE_VALUE) {
        h = nullptr;
        return;
    }
    DWORD flags = 0;
    if (::GetHandleInformation(h, &flags)) {
        ::CloseHandle(h);
    }
    h = nullptr;
}

const char* win32_exception_name(DWORD code) {
    switch (code) {
        case EXCEPTION_BREAKPOINT:          return "INT3 断点";
        case EXCEPTION_SINGLE_STEP:         return "单步";
        case EXCEPTION_ACCESS_VIOLATION:    return "访问冲突";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "数组越界";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "数据未对齐";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:  return "浮点除零";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:  return "整数除零";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "非法指令";
        case EXCEPTION_PRIV_INSTRUCTION:    return "特权指令";
        case EXCEPTION_IN_PAGE_ERROR:       return "分页错误";
        case EXCEPTION_STACK_OVERFLOW:      return "栈溢出";
        case EXCEPTION_GUARD_PAGE:          return "守护页";
        default:                            return "运行时异常";
    }
}

std::wstring utf8_to_wide_win(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// 只构造调试子进程的环境，不改 IDE 自身的环境或用户的命令行。
bool make_debug_environment(const std::string& source_utf8, std::wstring& block) {
    constexpr std::wstring_view key = L"EASY_IDE_DEBUG_SOURCE";
    std::wstring source;
    if (!source_utf8.empty()) {
        std::error_code ec;
        const auto path = std::filesystem::absolute(utf8_to_fs_path(source_utf8), ec);
        if (!ec) source = path.lexically_normal().native();
    }

    std::unique_ptr<wchar_t, decltype(&::FreeEnvironmentStringsW)> env(
        ::GetEnvironmentStringsW(), ::FreeEnvironmentStringsW);
    if (!env) return false;

    // 保留原有的 Unicode 变量和 =C: 等驱动器项，替换继承来的同名变量。
    auto append_source = [&] {
        if (source.empty()) return;
        block.append(key).append(L"=").append(source).push_back(L'\0');
        source.clear();
    };
    for (const wchar_t* p = env.get(); *p;) {
        const std::wstring_view entry(p);
        const auto name = entry.substr(0, entry.find(L'=', 1));
        const int cmp = ::CompareStringOrdinal(name.data(), static_cast<int>(name.size()),
                                                key.data(), static_cast<int>(key.size()), TRUE);
        if (cmp == CSTR_GREATER_THAN) append_source();
        if (cmp != CSTR_EQUAL) block.append(entry).push_back(L'\0');
        p += entry.size() + 1;
    }
    append_source();
    // wstring 自带末尾的第二个 NUL，包括空环境的情形。
    if (block.empty()) block.push_back(L'\0');
    return true;
}

// 在 Windows Unicode 环境块（以 NUL 分隔、双 NUL 结尾，不区分大小写有序）中设置或移除单个环境变量。
void set_env_block_var(std::wstring& block, std::wstring_view key, std::wstring_view value) {
    if (key.empty()) return;
    std::wstring rebuilt;
    rebuilt.reserve(block.size() + key.size() + value.size() + 4u);
    bool inserted = value.empty();
    auto append_kv = [&] {
        if (inserted) return;
        rebuilt.append(key).append(L"=").append(value).push_back(L'\0');
        inserted = true;
    };
    const wchar_t* p = block.c_str();
    const wchar_t* const end = block.c_str() + block.size();
    while (p < end && *p != L'\0') {
        const std::wstring_view entry(p);
        const auto name = entry.substr(0, entry.find(L'=', 1));
        const int cmp = ::CompareStringOrdinal(name.data(), static_cast<int>(name.size()),
                                               key.data(), static_cast<int>(key.size()), TRUE);
        if (cmp == CSTR_GREATER_THAN) append_kv();
        if (cmp != CSTR_EQUAL) rebuilt.append(entry).push_back(L'\0');
        p += entry.size() + 1;
    }
    append_kv();
    if (rebuilt.empty()) rebuilt.push_back(L'\0');
    block = std::move(rebuilt);
}

std::string wide_to_utf8_win(std::wstring_view ws) {
    if (ws.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string decode_target_bytes(std::string_view raw, eobjparse::text::Charset cs) {
    if (raw.empty()) return {};
    if (cs == eobjparse::text::Charset::Utf8) {
        const int wlen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                                               static_cast<int>(raw.size()), nullptr, 0);
        if (wlen > 0) return std::string(raw);
    }
    return eobjparse::text::GbkToUtf8(raw);
}

struct LiveBreakpoint {
    uint64_t at = 0;
    uint8_t  original = 0;
    bool     armed = false;
    bool     persistent = false;
    bool     temporary = false;
};

struct LiveDebugEngine {
    ParsedDebugPayload          payload;
    StepPlanner                 planner;
    std::vector<LiveBreakpoint> breaks;
    struct HeldThread {
        DWORD tid;
        HANDLE handle;
        std::vector<StepFrame> frames;
    };
    std::vector<HeldThread> held_threads;
    bool                        target_is_wow64 = false;
    bool                        target_is_64 = false;
    uint64_t                    entry = 0;
    uint32_t                    stage = 0;
    uint64_t                    code_base = 0;
    uint64_t                    text_pool = 0;
    uint64_t                    thread_table = 0;
    uint64_t                    variable_base = 0;
    uint64_t                    pending = 0;
    DWORD                       pending_thread = 0;
    uint32_t                    step_mode = 0;
    uint64_t                    step_frame = 0;
    DWORD                       step_thread = 0;

    uint32_t ptr_size() const noexcept { return target_is_64 ? 8u : 4u; }

    ~LiveDebugEngine() { release_threads(); }

    void release_threads() {
        for (const auto& t : held_threads) {
            ::ResumeThread(t.handle);
            ::CloseHandle(t.handle);
        }
        held_threads.clear();
    }

    bool hold_other_threads(DWORD pid, DWORD active_tid) {
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE) return false;
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        bool ok = true;
        if (::Thread32First(snap, &te)) {
            do {
                if (te.th32OwnerProcessID == pid && te.th32ThreadID != active_tid) {
                    HANDLE h = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
                    if (!h) h = ::OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
                    if (!h) { ok = false; break; }
                    if (::SuspendThread(h) == static_cast<DWORD>(-1)) {
                        ::CloseHandle(h);
                        ok = false;
                        break;
                    }
                    held_threads.push_back({te.th32ThreadID, h, {}});
                }
            } while (::Thread32Next(snap, &te));
        }
        ::CloseHandle(snap);
        if (!ok) release_threads();
        return ok;
    }

    static bool write_mem(HANDLE process, uint64_t at, const void* data, size_t size) {
        SIZE_T written = 0;
        void* ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(at));
        return ::WriteProcessMemory(process, ptr, data, size, &written) != FALSE &&
               written == size && ::FlushInstructionCache(process, ptr, size) != FALSE;
    }

    static bool read_mem(HANDLE process, uint64_t at, void* out, size_t size) {
        SIZE_T got = 0;
        const void* ptr = reinterpret_cast<const void*>(static_cast<uintptr_t>(at));
        return ::ReadProcessMemory(process, ptr, out, size, &got) != FALSE && got == size;
    }

    int find_point(uint32_t handler, uint32_t source) const {
        for (size_t i = 0; i < payload.points.size(); ++i) {
            if (payload.points[i].handler == handler && payload.points[i].source == source)
                return static_cast<int>(i);
        }
        return -1;
    }

    bool bind(HANDLE process, uint32_t handler, uint32_t source, bool enabled) {
        const int idx = find_point(handler, source);
        if (stage != 4u || idx < 0) return false;
        const uint64_t at = code_base + payload.points[static_cast<size_t>(idx)].code;
        payload.points[static_cast<size_t>(idx)].marked = enabled ? 4u : 0u;

        bool any_marked = false;
        for (const auto& pt : payload.points) {
            if (code_base + pt.code == at && pt.marked != 0u) {
                any_marked = true;
                break;
            }
        }
        for (auto& b : breaks) {
            if (b.at == at) {
                if (any_marked == b.persistent) return true;
                b.persistent = any_marked;
                const uint8_t val = (any_marked || b.temporary) ? 0xCCu : b.original;
                if (at == pending) return true;
                if (!write_mem(process, at, &val, 1)) return false;
                b.armed = any_marked || b.temporary;
                return true;
            }
        }
        if (!any_marked) return true;
        LiveBreakpoint b{};
        b.at = at;
        b.persistent = true;
        if (!read_mem(process, at, &b.original, 1) || b.original == 0xCCu) return false;
        const uint8_t cc = 0xCCu;
        if (!write_mem(process, at, &cc, 1)) return false;
        b.armed = true;
        breaks.push_back(b);
        return true;
    }

    // 断点和其他挂起线程使用同一套源码映射。优先通过运行期登记的 EasyDebugFrame
    // 链还原调用者（兼容 Win64 大栈帧与无帧指针外部回调），无登记表时回退 BP 链。
    std::vector<StepFrame> walk_stack(HANDLE process, DWORD tid, const TargetCtx& ctx, uint64_t ip) const {
        std::vector<StepFrame> frames;
        const auto append = [&](uint64_t pc, uint64_t bp) {
            if (pc < code_base || (pc - code_base) > UINT32_MAX || !bp) return;
            const uint32_t off = static_cast<uint32_t>(pc - code_base);
            const auto h = std::ranges::find_if(payload.handlers, [off](const auto& handler) {
                return off >= handler.start && off - handler.start < handler.size;
            });
            if (h == payload.handlers.end()) return;
            const RawDebugPoint* best = nullptr;
            for (const auto& pt : payload.points) {
                if (pt.handler == h->handler && pt.code <= off && (!best || pt.code > best->code))
                    best = &pt;
            }
            // 其他线程可能还在子程序序言中，此时 BP 尚未建立。
            if (best) frames.push_back({best->handler, best->source, bp});
        };
        // 显式断点直接用语句表，兼容缺少完整函数范围的旧映射。
        const auto point = (ip >= code_base && (ip - code_base) <= UINT32_MAX)
            ? std::ranges::find(payload.points, static_cast<uint32_t>(ip - code_base), &RawDebugPoint::code)
            : payload.points.end();
        if (point != payload.points.end()) frames.push_back({point->handler, point->source, ctx.bp});
        else append(ip, ctx.bp);

        if (thread_table && tid) {
            EasyDebugThread table[EASY_DEBUG_THREAD_SLOTS]{};
            if (read_mem(process, thread_table, table, sizeof(table))) {
                const auto slot = std::ranges::find(table, static_cast<uint32_t>(tid), &EasyDebugThread::tid);
                if (slot != std::end(table)) {
                    const uint64_t slot_addr = thread_table + static_cast<uint64_t>(slot - table) * sizeof(*slot);
                    const auto reg_frames = source_stack(process, slot->top, slot_addr);
                    for (const auto& rf : reg_frames) {
                        if (frames.size() >= wire::MaxFrames) break;
                        if (!frames.empty() && rf.frame <= frames.back().frame) continue;
                        frames.push_back(rf);
                    }
                    return frames;
                }
            }
        }

        uint64_t frame = ctx.bp;
        for (unsigned depth = 1; depth < wire::MaxFrames && frame; ++depth) {
            uint64_t next_frame = 0, ret_addr = 0;
            if (target_is_64) {
                uint64_t parent[2]{};
                if (!read_mem(process, frame, parent, sizeof(parent))) break;
                next_frame = parent[0];
                ret_addr = parent[1];
            } else {
                uint32_t parent[2]{};
                if (!read_mem(process, frame, parent, sizeof(parent))) break;
                next_frame = parent[0];
                ret_addr = parent[1];
            }
            if (next_frame <= frame || (next_frame - frame) > 16u * 1024u * 1024u) break;
            if (ret_addr) append(ret_addr - 1u, next_frame);
            frame = next_frame;
        }
        return frames;
    }

    // 外部调用可能省略帧指针，Win64 大栈帧也会把 RBP 设在 RSP+128；按程序登记链还原。
    std::vector<StepFrame> source_stack(HANDLE process, uint64_t head, uint64_t slot) const {
        std::vector<StepFrame> frames;
        for (uint32_t i = 0; head && i < wire::MaxFrames; ++i) {
            EasyDebugFrame f{};
            if (!read_mem(process, head, &f, sizeof(f)) || f.slot != slot || !f.bp ||
                (!frames.empty() && f.bp <= frames.back().frame)) break;
            if (f.pc >= code_base && (f.pc - code_base) <= UINT32_MAX) {
                const auto p = std::ranges::find(payload.points, static_cast<uint32_t>(f.pc - code_base), &RawDebugPoint::code);
                if (p == payload.points.end()) break;
                frames.push_back({p->handler, p->source, f.bp});
            }
            head = f.previous;
        }
        return frames;
    }

    std::vector<wire::Thread> inspect_threads(HANDLE process) {
        std::vector<wire::Thread> result;
        const auto add = [&](DWORD tid, const auto& frames) {
            if (frames.empty()) return; // 跳过没有易语言栈的系统线程
            const auto& top = frames.front();
            result.push_back({tid, top.handler, top.source, static_cast<uint32_t>(frames.size())});
        };
        add(pending_thread, planner.frames);
        static_assert(EASY_DEBUG_THREAD_SLOTS == wire::MaxThreads);
        EasyDebugThread table[EASY_DEBUG_THREAD_SLOTS];
        const bool registered = thread_table && read_mem(process, thread_table, table, sizeof(table));
        for (auto& t : held_threads) {
            if (result.size() >= wire::MaxThreads) break;
            if (registered) {
                const auto slot = std::ranges::find(table, t.tid, &EasyDebugThread::tid);
                if (slot == std::end(table)) continue;
                const uint64_t address = thread_table + static_cast<uint64_t>(slot - table) * sizeof(*slot);
                t.frames = source_stack(process, slot->top, address);
            } else {
                TargetCtx ctx{};
                if (!read_target_ctx(t.handle, target_is_64, false, ctx)) continue;
                t.frames = walk_stack(process, t.tid, ctx, ctx.ip);
            }
            add(t.tid, t.frames);
        }
        return result;
    }

    std::span<const StepFrame> thread_stack(uint32_t tid) const {
        if (tid == pending_thread) return planner.frames;
        for (const auto& t : held_threads) if (t.tid == tid) return t.frames;
        return {};
    }

    bool clear_temporary(HANDLE process) {
        step_mode = 0u;
        for (auto& b : breaks) {
            b.temporary = false;
            if (b.armed && !b.persistent) {
                if (!write_mem(process, b.at, &b.original, 1)) return false;
                b.armed = false;
            }
        }
        return true;
    }

    bool plan_step(HANDLE process, DWORD tid, uint32_t mode) {
        if (stage != 4u || pending == 0u || tid != pending_thread || mode < 1u || mode > 3u)
            return false;
        if (planner.frames.empty() || planner.frames[0].handler == 0u) return false;
        step_mode = mode;
        step_frame = planner.frames.front().frame;
        step_thread = tid;

        planner.blocked.clear();
        for (const auto& bp : breaks) {
            if (bp.armed || bp.persistent) {
                for (const auto& pt : payload.points) {
                    if (code_base + pt.code == bp.at) {
                        planner.blocked.push_back({pt.handler, pt.source});
                    }
                }
            }
        }
        if (!planner.plan(mode)) return false;
        for (const auto& tgt : planner.targets) {
            const int pidx = find_point(tgt.handler, tgt.source);
            if (pidx < 0) return false;
            const uint64_t at = code_base + payload.points[static_cast<size_t>(pidx)].code;
            size_t bi = 0;
            for (; bi < breaks.size(); ++bi) {
                if (breaks[bi].at == at) break;
            }
            if (bi == breaks.size()) {
                LiveBreakpoint b{};
                b.at = at;
                b.temporary = true;
                if (!read_mem(process, at, &b.original, 1) || b.original == 0xCCu) return false;
                breaks.push_back(b);
            } else {
                breaks[bi].temporary = true;
            }
            if (at != pending && !breaks[bi].armed) {
                const uint8_t cc = 0xCCu;
                if (!write_mem(process, at, &cc, 1)) return false;
                breaks[bi].armed = true;
            }
        }
        return true;
    }

    // 返回值：0=非源码断点, 1=已完成重装/继续, 2=命中源码断点暂停, -1=致命错误
    int handle_hit(HANDLE process, HANDLE thread, DWORD pid, DWORD tid, uint64_t address,
                   DWORD norm_code, RawDebugPoint& out_point, bool& out_is_temp_only) {
        out_is_temp_only = false;
        if (norm_code == EXCEPTION_SINGLE_STEP && pending != 0u && pending_thread == tid) {
            for (auto& b : breaks) {
                if (b.at == pending && (b.persistent || b.temporary)) {
                    const uint8_t cc = 0xCCu;
                    if (!write_mem(process, pending, &cc, 1)) return -1;
                    b.armed = true;
                }
            }
            TargetCtx ctx{};
            if (!read_target_ctx(thread, target_is_64, false, ctx)) return -1;
            if (!write_target_control(thread, target_is_64, ctx.ip, ctx.flags & ~0x100u))
                return -1;
            pending = 0u;
            release_threads();
            return 1;
        }
        if (norm_code != EXCEPTION_BREAKPOINT) return 0;

        for (auto& b : breaks) {
            if (b.at == address && b.armed) {
                TargetCtx ctx{};
                if (!read_target_ctx(thread, target_is_64, false, ctx) ||
                    !write_mem(process, address, &b.original, 1)) {
                    return -1;
                }
                const bool is_caller_frame = planner.frames.size() > 1 &&
                    std::find_if(planner.frames.begin() + 1, planner.frames.end(),
                        [&](const auto& f) { return f.frame == ctx.bp; }) != planner.frames.end();
                const bool stop_here =
                    b.persistent ||
                    (b.temporary && tid == step_thread &&
                     (step_mode == 1u || (step_mode == 2u && ctx.bp == step_frame) || is_caller_frame));
                out_is_temp_only = (!b.persistent && b.temporary);

                if (!hold_other_threads(pid, tid)) return -1;
                if (!write_target_control(thread, target_is_64, address, ctx.flags | 0x100u))
                    return -1;
                b.armed = false;
                pending = address;
                pending_thread = tid;

                if (!stop_here) return 1;
                if (!clear_temporary(process)) return -1;
                for (const auto& pt : payload.points) {
                    if (code_base + pt.code == address) {
                        out_point = pt;
                        return 2;
                    }
                }
                return -1;
            }
        }
        return 0;
    }
};

#endif // _WIN32

} // namespace

// 5. 公共跨平台辅助函数实现

std::vector<HandlerStatementRow> collect_handler_statement_rows(
    const eobjparse::sections::Handler& h,
    eobjparse::text::Charset charset) {
    std::vector<HandlerStatementRow> rows;
    auto display = eobjparse::program::DecodeHandlerCode(h.code, charset);
    std::vector<eobjparse::program::Statement> statements;
    const bool has_folded = std::any_of(display.statements.begin(), display.statements.end(),
                                        [](const eobjparse::program::Statement& row) {
                                            return row.hasCall && (row.flags & 8u) != 0u;
                                        });
    if (has_folded) {
        const std::span<const uint8_t> stream(h.code.statements.data(), h.code.statements.size());
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(stream, charset)) {
            statements = std::move(*expanded);
        } else {
            statements = std::move(display.statements);
        }
    } else {
        statements = std::move(display.statements);
    }
    rows.reserve(statements.size());
    for (const auto& st : statements) {
        const uint8_t tag = st.tag;
        if ((tag >= 0x51u && tag <= 0x55u) || tag == 0x75u ||
            tag == 0x50u || tag == 0x72u || tag == 0x73u ||
            tag == 0x6Du || tag == 0x6Fu || tag == 0x74u) {
            continue;
        }
        if (!st.hasCall) continue;
        // 跳过纯空行语句（与 ALGUI_CLASS_CODE_EDITOR 非空语句体行 1:1 对齐）
        if (st.library == 0xFFFFu && st.firstText.empty() && st.secondText.empty()) {
            continue;
        }
        // 保存为文本的语句会在编译时重新解析，此时尚无支持库槽号。
        const bool pending = (st.flags & 0x60u) == 0x40u && !st.firstText.empty();
        const bool is_exec = pending || (st.library != 0xFFFFu && (st.flags & 0x20u) == 0u);
        rows.push_back({st.offset, tag, is_exec});
    }
    return rows;
}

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

// 6. IdeDebugSession::Impl

struct IdeDebugSession::Impl {
    struct BindCmd {
        uint32_t handler = 0;
        uint32_t source = 0;
        bool     enabled = false;
    };

    mutable std::mutex       mu;
    std::condition_variable  cv;
    std::deque<DebugEvent>   events;
    std::vector<BindCmd>     pending_binds;
    uint64_t revision = 0;
    uint32_t selected = 0; // 仅用于变量检查，单步和条件断点始终使用真实栈顶。
    bool can_replace_text = false;
    values::Request pending_edit;
    bool editing = false;
    std::unordered_map<BreakpointCondKey, BreakpointConditionState, BreakpointCondKeyHash> conditions;

    std::vector<RawDebugPoint>         points_snapshot;
    DebugEvent latest_stack; // 同一暂停点的线程列表固定，调用栈随查看线程改变。
    std::vector<DebugVariableSnapshot> latest_variables;
    std::string                        stage_dir_to_cleanup;

    std::atomic<bool>     active{false};
    std::atomic<bool>     paused{false};
    std::atomic<bool>     can_step{false};
    std::atomic<uint32_t> pid{0};
    std::atomic<uint32_t> exit_code{0};
    std::atomic<uint32_t> cur_handler{0};
    std::atomic<uint32_t> cur_source{0};
    std::atomic<uint32_t> pending_step_mode{0};
    std::atomic<uint64_t> pause_seq{0};
    std::atomic<uint64_t> resume_after_seq{0};
    std::atomic<bool>     stopping_link{false};
    std::atomic<bool>     stop_requested{false};
    std::atomic<bool>     target_exited{false};
    size_t                pending_program_outputs = 0;
    std::thread           link_thread;

#ifdef _WIN32
    HANDLE thread_handle = nullptr;
    HANDLE stop_event    = nullptr;
    HANDLE ready_event   = nullptr;
    HANDLE resume_event  = nullptr;
    DWORD  start_error   = 0;
#endif

    void push_event(DebugEvent ev) {
        {
            std::lock_guard<std::mutex> lk(mu);
            if (ev.kind == DebugEvent::Kind::ProgramOutput) ++pending_program_outputs;
            events.push_back(std::move(ev));
        }
        cv.notify_all();
    }

    void post_output(const std::string& text, bool is_err = false, bool rt_err = false) {
        DebugEvent ev;
        ev.kind = DebugEvent::Kind::Output;
        ev.text = text;
        ev.is_error = is_err;
        ev.runtime_error = rt_err;
        push_event(std::move(ev));
    }

    void post_program_output(const std::string& text) {
        DebugEvent ev;
        ev.kind = DebugEvent::Kind::ProgramOutput;
        ev.text = text;
        push_event(std::move(ev));
    }

    // stderr 管道读取线程专用：待 UI 消费的程序输出积压过多时暂停读管道，
    // 利用 OS 管道缓冲自然形成背压，避免死循环刷屏拖死 IDE 界面。
    void post_program_output_backpressured(std::string text) {
        constexpr size_t kMaxPendingProgramOutputs = 2048u;
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] {
                return pending_program_outputs < kMaxPendingProgramOutputs ||
                       stop_requested.load() || target_exited.load() || !active.load();
            });
            if (stop_requested.load()) return;
            DebugEvent ev;
            ev.kind = DebugEvent::Kind::ProgramOutput;
            ev.text = std::move(text);
            events.push_back(std::move(ev));
            ++pending_program_outputs;
        }
        cv.notify_all();
    }

    DebugEvent state_event(bool finished = false) const {
        DebugEvent ev;
        ev.kind = DebugEvent::Kind::State;
        ev.active = active.load();
        ev.paused = paused.load();
        ev.can_step = can_step.load();
        ev.finished = finished;
        ev.exit_code = exit_code.load();
        return ev;
    }

    void post_state(bool finished = false) { push_event(state_event(finished)); }

    DebugEvent location_event(uint32_t handler, uint32_t source) {
        cur_handler.store(handler);
        cur_source.store(source);
        DebugEvent ev;
        ev.kind = DebugEvent::Kind::Locate;
        ev.handler_id = handler;
        ev.stmt_offset = source;
        return ev;
    }

    void post_locate(uint32_t handler, uint32_t source) {
        push_event(location_event(handler, source));
    }

    void cleanup_stage_dir() {
        std::string dir;
        {
            std::lock_guard<std::mutex> lk(mu);
            dir.swap(stage_dir_to_cleanup);
        }
        if (dir.empty()) return;
        std::error_code ec;
        std::filesystem::remove_all(utf8_to_fs_path(dir), ec);
    }

    uint32_t resolve_point(uint32_t handler_id, uint32_t stmt_offset) const {
        uint32_t best = 0xFFFFFFFFu;
        for (const auto& pt : points_snapshot) {
            if (pt.handler == handler_id && pt.source >= stmt_offset &&
                (best == 0xFFFFFFFFu || pt.source < best)) {
                best = pt.source;
            }
        }
        return best;
    }

    void prepare(const DebugStartOptions& opts, std::vector<RawDebugPoint> points, bool local) {
        std::lock_guard<std::mutex> lk(mu);
        events.clear();
        pending_program_outputs = 0;
        selected = 0;
        editing = false;
        pending_edit = {};
        can_replace_text = !local; // 协作调试由目标线程分配，Win32 需等载体报告缓冲区。
        pending_binds.clear();
        conditions.clear();
        latest_stack = {};
        latest_variables.clear();
        points_snapshot = std::move(points);
        if (local) stage_dir_to_cleanup = opts.stage_dir_to_cleanup;

        for (const auto& bp : opts.initial_breakpoints) {
            const uint32_t mapped = resolve_point(bp.handler_id, bp.stmt_offset);
            if (mapped == 0xFFFFFFFFu) continue;
            pending_binds.push_back({bp.handler_id, mapped, true});
            if (!bp.condition_utf8.empty() || bp.skip_count > 0) {
                conditions[{bp.handler_id, mapped}] = {bp.condition_utf8, bp.skip_count, 0};
            }
        }
        if (local && opts.break_at_entry && !points_snapshot.empty()) {
            pending_binds.push_back({points_snapshot[0].handler,
                                     points_snapshot[0].source, true});
        }
    }

    void activate() {
        pid.store(0u);
        exit_code.store(0u);
        paused.store(false);
        can_step.store(false);
        cur_handler.store(0u);
        cur_source.store(0u);
        pending_step_mode.store(0u);
        pause_seq.store(0u);
        resume_after_seq.store(0u);
        stop_requested.store(false);
        target_exited.store(false);
        active.store(true);
    }

    // 一次提交定位、栈和变量，避免 UI 在两次定时轮询间读到不一致的暂停帧。
    void publish_pause(bool source_hit, uint32_t handler, uint32_t source,
                       uint32_t tid, std::vector<DebugThread> threads,
                       std::vector<DebugStackFrame> frames, std::vector<DebugVariableSnapshot> vars) {
        {
            std::lock_guard lk(mu);
            latest_stack.kind = DebugEvent::Kind::Stack;
            latest_stack.stopped_tid = latest_stack.selected_tid = tid;
            latest_stack.threads = std::move(threads);
            latest_stack.frames = std::move(frames);
            selected = 0;
            ++revision;
            for (auto& v : vars) v.revision = revision;
            latest_variables = vars;
            pending_step_mode.store(0u);
            can_step.store(source_hit);
            paused.store(true);
            events.push_back(state_event());
            events.push_back(latest_stack);
            if (source_hit) {
                DebugEvent values;
                values.kind = DebugEvent::Kind::Variables;
                values.variables = std::move(vars);
                events.push_back(std::move(values));
                events.push_back(location_event(handler, source));
            }
            ++pause_seq;
        }
        cv.notify_all();
    }

    void finish() {
        {
            std::lock_guard lk(mu);
            selected = 0;
            latest_stack = {};
            latest_variables.clear();
            paused.store(false);
            can_step.store(false);
            active.store(false);
            events.push_back(location_event(0u, 0u));
            events.push_back(state_event(true));
        }
        cv.notify_all();
    }

    bool should_auto_continue_condition(uint32_t handler, uint32_t source,
                                        const std::vector<DebugVariableSnapshot>& vars) {
        std::string expr;
        int32_t skip = 0;
        int32_t hits = 0;
        {
            std::lock_guard<std::mutex> lk(mu);
            auto it = conditions.find({handler, source});
            if (it == conditions.end()) return false;
            it->second.hit_count += 1;
            hits = it->second.hit_count;
            skip = it->second.skip_count;
            expr = it->second.expr_utf8;
        }
        if (skip > 0 && hits <= skip) return true;
        if (!expr.empty()) {
            const DebugExprResult r = evaluate_debug_expression(expr, vars, handler);
            if (r.ok && !r.is_truthy) return true;
        }
        return false;
    }

    bool can_inspect(std::string& error) const {
        if (!active || !paused || !can_step || pause_seq == resume_after_seq) {
            error = "当前未暂停在源码位置。";
            return false;
        }
        if (editing) {
            error = "变量正在刷新。";
            return false;
        }
        return true;
    }

    bool request_edit(const DebugVariableSnapshot& target, uint32_t op,
                      std::string_view input, std::string& error) {
        std::lock_guard lock(mu);
        if (!can_inspect(error)) return false;
        if (target.revision != revision || !target.node) {
            error = "暂停位置、线程或调用层已改变，请重新选择变量。";
            return false;
        }
        auto it = std::find_if(latest_variables.begin(), latest_variables.end(),
            [&](const auto& item) { return item.node == target.node; });
        if (it == latest_variables.end() || (op == wire::Assign ? !it->editable : !it->expandable)) {
            error = "当前变量不支持此操作。";
            return false;
        }
        values::Request req{op, it->node, {}};
        if (op == wire::Assign && !detail::parse_edit(*it, input, req.bytes)) {
            error = it->type_id == edk::abi::sdt_text ? "文本最多 16 KiB，不能包含空字符。" :
                "输入格式不正确或超出" + it->type_name + "的范围。";
            return false;
        }
        if (op == wire::Assign && it->type_id == edk::abi::sdt_text &&
            !can_replace_text && input.size() > it->text_value.size()) {
            error = "此程序使用旧调试载体，无法加长文本。请使用当前工具链重新编译。";
            return false;
        }
        pending_edit = std::move(req);
        editing = true;
        return true;
    }

    values::Request take_edit() {
        std::lock_guard lock(mu);
        return std::exchange(pending_edit, {});
    }

    void publish_variables(uint32_t frame, std::vector<DebugVariableSnapshot> vars,
                           bool success, const char* error = nullptr,
                           uint32_t tid = 0, std::vector<DebugStackFrame> frames = {}) {
        {
            std::lock_guard lock(mu);
            if (tid) {
                latest_stack.selected_tid = tid;
                latest_stack.frames = std::move(frames);
                events.push_back(latest_stack);
            }
            selected = frame;
            ++revision;
            for (auto& v : vars) {
                v.revision = revision;
                // 旧载体只能原地覆盖，不能改变调用者表达式已借用的文本，包括展开的成员。
                if (latest_stack.selected_tid != latest_stack.stopped_tid ||
                    (frame && !can_replace_text && v.type_id == edk::abi::sdt_text)) v.editable = false;
            }
            latest_variables = vars;
            editing = false;
            DebugEvent event;
            event.kind = DebugEvent::Kind::Variables;
            event.frame_index = frame;
            event.variables = std::move(vars);
            if (!success) {
                event.is_error = true;
                event.text = error ? error : "变量操作失败，请检查展开数量、变量可写性和文本长度。";
            }
            events.push_back(std::move(event));
        }
        cv.notify_all();
    }

    bool queue_resume(uint32_t mode) {
        std::lock_guard lock(mu);
        if (!active || !paused || editing || (mode && !can_step) || pause_seq.load() == resume_after_seq.load())
            return false;
        pending_step_mode.store(mode);
        resume_after_seq.store(pause_seq.load());
        return true;
    }

    void remote_worker(detail::DebugLink& link, const SourceIndex& index, bool break_at_entry, bool linux_target) {
        uint32_t device_pid = 0;
        if (!link.authenticate(device_pid)) {
            if (!stopping_link) post_output(linux_target
                ? "无法连接 Linux 调试进程，请检查目标运行环境。Windows 需要 WSL 及 localhost 转发。"
                : "设备源码调试握手失败。", true);
            return;
        }
        // 设备 PID 不能交给本机进程采样器。
        post_output(std::string(linux_target ? "已连接 Linux 源码调试器，进程 " : "已连接设备源码调试器，进程 ") + std::to_string(device_pid));
        std::vector<wire::Command> commands;
        detail::RemoteStop stop;
        uint32_t next = break_at_entry ? wire::Into : wire::Resume;
        bool run = true, awaiting_edit = false;
        // 生成的入口适配函数在设备栈中有位置，但在源码调用栈中不可见。
        std::vector<uint32_t> visible;
        std::vector<wire::Frame> paused_stack;
        std::vector<wire::Thread> paused_threads;
        uint32_t stopped_tid = 0, selected_tid = 0, requested_tid = 0;
        uint32_t frame_index = 0, requested = 0;
        auto read_stack = [&]() {
            visible.clear();
            frame_index = 0;
            paused_stack = std::move(stop.frames);
            std::vector<StepFrame> stack;
            for (uint32_t i = 0; i < paused_stack.size(); ++i) {
                const auto& frame = paused_stack[i];
                if (!index.handler_names.contains(frame.handler)) continue;
                visible.push_back(i);
                stack.push_back({frame.handler, frame.offset, 0u});
            }
            return index.build_ui_frames(stack);
        };
        while (!stopping_link) {
            commands.clear();
            {
                std::lock_guard lock(mu);
                for (const auto& bind : pending_binds)
                    commands.push_back({bind.enabled ? wire::Bind : wire::Unbind, bind.handler, bind.source});
                pending_binds.clear();
                if (paused && pause_seq.load() == resume_after_seq.load()) {
                    next = pending_step_mode.exchange(0u);
                    run = true;
                }
            }
            // 首次启动、单步、继续均须在绑定变更之后发出，避免漏过第一条语句。
            if (run) commands.push_back({next, 0u, 0u});
            if (!commands.empty() && !link.send(commands)) break;
            if (run && paused.exchange(false)) {
                can_step.store(false);
                post_locate(0u, 0u);
                post_state();
            }
            run = false;
            if (paused && !awaiting_edit) {
                auto edit = take_edit();
                if (edit.op) {
                    requested = frame_index;
                    requested_tid = edit.op == wire::SelectThread ? edit.node : 0;
                    if (edit.op == wire::SelectFrame) {
                        requested = edit.node;
                        if (requested >= visible.size()) break;
                        edit.node = visible[requested];
                    }
                    if (!link.inspect(edit)) break;
                    awaiting_edit = true;
                }
            }
            const auto result = link.receive(stop);
            if (result == detail::DebugLink::Result::Idle) continue;
            if (result == detail::DebugLink::Result::Closed) break;
            const bool update = stop.header.reason == wire::Refresh || stop.header.reason == wire::Rejected;
            if (result == detail::DebugLink::Result::Malformed || update != awaiting_edit || update != paused) {
                if (!stopping_link) post_output("设备源码调试快照无效，已断开连接。", true);
                return;
            }
            const auto hit = stop.frames.front();
            if (update) {
                const bool ok = stop.header.reason == wire::Refresh;
                const uint32_t change = ok ? requested_tid : 0;
                // 一次暂停只允许显式切换查看线程。变量刷新不得悄悄切换执行点或栈。
                if (stop.header.stopped_tid != stopped_tid ||
                    stop.header.selected_tid != (change ? change : selected_tid) ||
                    !std::ranges::equal(paused_threads, stop.threads, [](const auto& a, const auto& b) {
                        return a.tid == b.tid && a.handler == b.handler && a.offset == b.offset && a.frames == b.frames;
                    }) || (change ? !index.handler_names.contains(hit.handler)
                                  : !std::ranges::equal(paused_stack, stop.frames, [](const auto& a, const auto& b) {
                                        return a.handler == b.handler && a.offset == b.offset;
                                    }))) {
                    post_output("调试刷新期间线程或调用栈已改变，已断开连接。", true);
                    return;
                }
                std::vector<DebugStackFrame> frames;
                if (change) {
                    selected_tid = change;
                    frames = read_stack();
                } else if (ok) frame_index = requested;
                const auto handler = paused_stack[visible[frame_index]].handler;
                publish_variables(frame_index, describe_rows(index, handler, stop.variables, 8), ok,
                                  requested_tid ? "无法查看该线程。" : frame_index != requested ? "无法查看该调用层。" : nullptr,
                                  change, std::move(frames));
                awaiting_edit = false;
                continue;
            }
            if (!index.handler_names.contains(hit.handler)) {
                // 编译器生成的入口适配函数没有源码页。
                run = true;
                next = wire::Into;
                continue;
            }
            auto vars = describe_rows(index, hit.handler, stop.variables, 8);
            if (stop.header.reason == wire::Breakpoint &&
                should_auto_continue_condition(hit.handler, hit.offset, vars)) {
                run = true;
                next = wire::Resume;
                continue;
            }
            stopped_tid = selected_tid = stop.header.stopped_tid;
            paused_threads = std::move(stop.threads);
            publish_pause(true, hit.handler, hit.offset, stopped_tid,
                          index.build_ui_threads(paused_threads), read_stack(), std::move(vars));
        }
        if (!stopping_link) post_output("设备源码调试连接已断开。");
    }

#ifdef _WIN32
    struct WorkerRequest : SourceIndex {
        Impl*                    self = nullptr;
        std::wstring             executable;
        std::wstring             working_dir;
        std::wstring             environment;
        std::vector<std::wstring> args;
        bool                     new_console = false;
        LiveDebugEngine          engine;
        values::Tree             tree;
        std::vector<values::Slot> slots;
    };

    void apply_pending_binds(WorkerRequest& r, HANDLE process) {
        std::vector<BindCmd> cmds;
        {
            std::lock_guard<std::mutex> lk(mu);
            cmds.swap(pending_binds);
        }
        for (const auto& c : cmds) {
            if (!r.engine.bind(process, c.handler, c.source, c.enabled) && c.enabled) {
                post_output("源码断点没有对应的可执行机器码映射，已跳过。", false);
            }
        }
    }

    std::vector<DebugVariableSnapshot> read_live_variables(HANDLE process, WorkerRequest& r,
                                                           std::span<const StepFrame> frames, uint32_t frame = 0) const {
        r.slots.clear();
        if (frame >= frames.size()) return {};
        const auto& activation = frames[frame];
        const uint32_t handler = activation.handler;
        const uint64_t bp = activation.frame;
        const uint32_t ptr_size = r.engine.ptr_size();
        // LLVM x86 只有在栈重对齐时才以对齐后的 ESP 为基准。建立 EBP 后、
        // 对齐前可能已保存 EBX/ESI/EDI，必须先扣掉这些槽，不能扫描任意指令字节。
        uint64_t local_frame_base = bp;
        if (r.engine.payload.llvm_debug_map && !r.engine.target_is_64 && bp) {
            for (const auto& h : r.engine.payload.handlers) {
                if (h.handler != handler) continue;
                uint8_t pro[16]{};
                if (!LiveDebugEngine::read_mem(process, r.engine.code_base + h.start, pro, sizeof(pro))) break;
                if (pro[0] != 0x55 || !((pro[1] == 0x89 && pro[2] == 0xe5) ||
                                       (pro[1] == 0x8b && pro[2] == 0xec))) break;
                size_t i = 3;
                while (i < 6 && (pro[i] == 0x53 || pro[i] == 0x56 || pro[i] == 0x57)) ++i;
                if (pro[i] == 0x83 && pro[i + 1] == 0xe4) {
                    const auto alignment = 256u - pro[i + 2];
                    if (alignment && (alignment & (alignment - 1)) == 0)
                        local_frame_base = (bp - 4u * static_cast<uint64_t>(i - 3)) & ~static_cast<uint64_t>(alignment - 1);
                }
                break;
            }
        }
        const auto asm_it = r.asm_by_handler.find(handler);

        for (const auto& row : r.engine.payload.variables) {
            if (row.handler != handler && row.group != 3u) continue;
            uint64_t address = 0;
            switch (row.group) {
                case 1u: address = bp + row.offset; break;
                case 2u: address = local_frame_base - row.offset; break;
                case 3u: address = r.engine.variable_base + row.offset; break;
                case 4u: address = bp + row.offset; break;
                case 5u: address = bp - row.offset; break;
                case 6u: address = bp + row.offset; break;
                default: continue;
            }

            const auto dit = r.declarations.find(row.id);
            if (dit == r.declarations.end()) continue;
            const VarDeclInfo& decl = dit->second;
            if (decl.group < 3u && decl.owner_id != handler) continue;
            if (decl.group == 3u &&
                (asm_it == r.asm_by_handler.end() || decl.owner_id != asm_it->second)) continue;
            const auto type = decl.type_id ? decl.type_id : edk::abi::sdt_int;
            const bool by_ref = edk::abi::HasFlag(decl.flags, edk::abi::EventArgState::ByRef);
            const bool record = r.type_names.contains(type);
            const bool owned = type == edk::abi::sdt_text || type == edk::abi::sdt_bin;
            const bool explicit_indirect = (row.group == 5u || row.group == 6u);
            const bool legacy_indirect = (row.group == 1u && (by_ref || decl.is_array ||
                (r.engine.payload.llvm_debug_map && (owned || type == edk::abi::kJsonDataType || record))));
            if (explicit_indirect || legacy_indirect) {
                uint64_t ptr = 0;
                address = LiveDebugEngine::read_mem(process, address, &ptr, ptr_size) ? ptr : 0;
            }
            uint32_t flags = decl.is_array ? wire::Array : 0u;
            uint32_t width = detail::scalar_width(type, ptr_size);
            if (type == edk::abi::sdt_text) {
                flags |= wire::Text;
                if (decl.group == 1 && by_ref) flags |= wire::ReadOnly;
            } else if (type == edk::abi::sdt_bin) flags |= wire::Binary;
            else if (record) flags |= wire::Complex;
            else if (!width) flags |= wire::Complex | wire::ReadOnly;
            if (!r.engine.payload.llvm_debug_map) flags |= wire::ReadOnly;
            r.slots.push_back({address, row.id, type, decl.group, width ? width : ptr_size, flags});
        }
        if (r.engine.target_is_64) {
            detail::WindowsMemory<8> memory{process, r.target_charset};
            r.tree.capture(memory, r.slots);
        } else {
            detail::WindowsMemory<4> memory{process, r.target_charset};
            r.tree.capture(memory, r.slots);
        }
        return describe_rows(r, handler, r.tree.rows, ptr_size);
    }

    static DWORD WINAPI worker_proc(void* param) {
        std::unique_ptr<WorkerRequest> r(static_cast<WorkerRequest*>(param));
        Impl* self = r->self;
        // The archive encoding was used to decode the source index. LLVM
        // programs run with UTF-8 strings even when the .e file uses GBK.
        if (r->engine.payload.llvm_debug_map) r->target_charset = eobjparse::text::Charset::Utf8;
        r->tree.layout(r->engine.payload.fields.data(), r->engine.payload.fields.size());

        ::DebugSetProcessKillOnExit(TRUE);

        STARTUPINFOW si{};
        PROCESS_INFORMATION pi{};
        si.cb = sizeof(si);
        // 仅对非控制台（GUI）程序捕获 stderr：运行时通过 EASYLENS_DEBUG_STDERR_PIPE=1 显式协商，
        // 走管道传输完整调试输出并跳过重复的 OutputDebugStringW；控制台程序不重定向标准句柄以免破坏控制台 IO。
        HANDLE err_r = nullptr;
        HANDLE err_w = nullptr;
        const bool err_pipe = !r->new_console && ::CreatePipe(&err_r, &err_w, nullptr, 0) != FALSE;
        set_env_block_var(r->environment, L"EASYLENS_DEBUG_STDERR_PIPE", err_pipe ? L"1" : L"");
        if (err_pipe) {
            ::SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
            ::SetHandleInformation(err_w, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdInput = nullptr;
            si.hStdOutput = nullptr;
            si.hStdError = err_w;
        }
        auto append_quoted_arg = [](std::wstring& out, const std::wstring& arg) {
            const bool need_quotes = arg.empty() ||
                                     arg.find_first_of(L" \t\n\v\"") != std::wstring::npos;
            if (!need_quotes) {
                out += arg;
                return;
            }
            out.push_back(L'"');
            size_t backslashes = 0;
            for (wchar_t ch : arg) {
                if (ch == L'\\') {
                    ++backslashes;
                } else if (ch == L'"') {
                    out.append(backslashes * 2 + 1, L'\\');
                    out.push_back(L'"');
                    backslashes = 0;
                } else {
                    if (backslashes > 0) {
                        out.append(backslashes, L'\\');
                        backslashes = 0;
                    }
                    out.push_back(ch);
                }
            }
            if (backslashes > 0) out.append(backslashes * 2, L'\\');
            out.push_back(L'"');
        };
        std::wstring cmd = L"\"";
        cmd += r->executable;
        cmd += L"\"";
        for (const auto& arg : r->args) {
            cmd.push_back(L' ');
            append_quoted_arg(cmd, arg);
        }

        const DWORD create_flags = DEBUG_ONLY_THIS_PROCESS | (r->new_console ? CREATE_NEW_CONSOLE : 0u);
        if (!::CreateProcessW(r->executable.c_str(), cmd.data(), nullptr, nullptr,
                              err_pipe ? TRUE : FALSE,
                              create_flags | CREATE_UNICODE_ENVIRONMENT, r->environment.data(),
                              r->working_dir.empty() ? nullptr : r->working_dir.c_str(),
                              &si, &pi)) {
            self->start_error = ::GetLastError();
            if (err_pipe) {
                close_handle_safe(err_r);
                close_handle_safe(err_w);
            }
            ::SetEvent(self->ready_event);
            self->active.store(false);
            self->post_state(true);
            return 0;
        }

        close_handle_safe(pi.hThread);
        std::thread err_thread;
        if (err_pipe) {
            close_handle_safe(err_w);
            err_thread = std::thread([self, err_r]() {
                // 控制单行切片不超过控制台控件 kConsoleTextCap (32KB)，避免超长行后半段被静默截断。
                constexpr size_t kMaxSingleLineBytes = 16384u;
                std::string line;
                char buf[8192];
                DWORD got = 0;
                for (;;) {
                    if (self->stop_requested.load()) break;
                    if (!::ReadFile(err_r, buf, sizeof(buf), &got, nullptr) || got == 0) break;
                    for (DWORD i = 0; i < got; ++i) {
                        const char c = buf[i];
                        if (c == '\n') {
                            if (!line.empty() && line.back() == '\r') line.pop_back();
                            if (!line.empty()) self->post_program_output_backpressured(std::move(line));
                            line.clear();
                        } else {
                            line.push_back(c);
                            if (line.size() >= kMaxSingleLineBytes) {
                                self->post_program_output_backpressured(std::move(line));
                                line.clear();
                            }
                        }
                    }
                }
                if (!line.empty() && !self->stop_requested.load()) {
                    if (line.back() == '\r') line.pop_back();
                    if (!line.empty()) self->post_program_output_backpressured(std::move(line));
                }
                ::CloseHandle(err_r);
            });
        }

        HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
                !::AssignProcessToJobObject(job, pi.hProcess)) {
                close_handle_safe(job);
            }
        }

#if defined(_WIN64)
        BOOL is_wow64 = FALSE;
        ::IsWow64Process(pi.hProcess, &is_wow64);
        r->engine.target_is_wow64 = (is_wow64 != FALSE);
        r->engine.target_is_64 = !r->engine.target_is_wow64;
#else
        r->engine.target_is_wow64 = false;
        r->engine.target_is_64 = false;
#endif

        self->pid.store(pi.dwProcessId);
        ::SetEvent(self->ready_event);

#if defined(_WIN64)
        bool initial_bp_64 = true;
#endif
        bool initial_bp_32 = true;
        bool stopping = false;

        // Windows 10+ 必须调用 WaitForDebugEventEx 才能原样接收 OutputDebugStringW 的 UTF-16LE（fUnicode=1）；
        // 旧版 WaitForDebugEvent 会由系统内核强行按 CP_ACP（中文系统即 GBK）降级转换，导致韩文/日文/Emoji 变成 "??"。
        using WaitForDebugEventExFn = BOOL (WINAPI*)(LPDEBUG_EVENT, DWORD);
        static const WaitForDebugEventExFn kWaitForDebugEventEx = []() -> WaitForDebugEventExFn {
            HMODULE k32 = ::GetModuleHandleW(L"kernel32.dll");
            return k32 ? reinterpret_cast<WaitForDebugEventExFn>(::GetProcAddress(k32, "WaitForDebugEventEx"))
                       : nullptr;
        }();
        auto wait_debug_event = [&](DEBUG_EVENT* out_ev, DWORD timeout_ms) -> BOOL {
            return kWaitForDebugEventEx ? kWaitForDebugEventEx(out_ev, timeout_ms)
                                        : ::WaitForDebugEvent(out_ev, timeout_ms);
        };

        for (;;) {
            if (r->engine.stage == 4u) {
                self->apply_pending_binds(*r, pi.hProcess);
            }
            if (!stopping && ::WaitForSingleObject(self->stop_event, 0) == WAIT_OBJECT_0) {
                stopping = true;
                ::TerminateProcess(pi.hProcess, 0);
            }

            DEBUG_EVENT ev{};
            if (!wait_debug_event(&ev, 80)) {
                if (stopping && ::WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
                    break;
                }
                continue;
            }
            if (ev.dwProcessId != pi.dwProcessId) {
                continue;
            }

            DWORD continuation = DBG_CONTINUE;
            bool exit_loop = false;
            bool already_continued = false;

            switch (ev.dwDebugEventCode) {
                case CREATE_PROCESS_DEBUG_EVENT:
                    if (ev.u.CreateProcessInfo.hFile) {
                        HANDLE hf = ev.u.CreateProcessInfo.hFile;
                        close_handle_safe(hf);
                    }
                    break;
                case LOAD_DLL_DEBUG_EVENT:
                    if (ev.u.LoadDll.hFile) {
                        HANDLE hf = ev.u.LoadDll.hFile;
                        close_handle_safe(hf);
                    }
                    break;
                case OUTPUT_DEBUG_STRING_EVENT: {
                    DWORD chars = ev.u.DebugString.nDebugStringLength;
                    if (chars > 65535u) chars = 65535u;
                    SIZE_T got = 0;
                    std::string utf8_text;
                    if (ev.u.DebugString.fUnicode) {
                        std::vector<wchar_t> wbuf(static_cast<size_t>(chars) + 1u, L'\0');
                        if (::ReadProcessMemory(pi.hProcess, ev.u.DebugString.lpDebugStringData,
                                                wbuf.data(), static_cast<size_t>(chars) * sizeof(wchar_t), &got)) {
                            size_t cnt = static_cast<size_t>(got / sizeof(wchar_t));
                            while (cnt > 0u && wbuf[cnt - 1u] == L'\0') --cnt;
                            utf8_text = wide_to_utf8_win(std::wstring_view(wbuf.data(), cnt));
                        }
                    } else {
                        std::vector<char> abuf(static_cast<size_t>(chars) + 1u, '\0');
                        if (::ReadProcessMemory(pi.hProcess, ev.u.DebugString.lpDebugStringData,
                                                abuf.data(), static_cast<size_t>(chars), &got)) {
                            size_t cnt = static_cast<size_t>(got);
                            while (cnt > 0u && abuf[cnt - 1u] == '\0') --cnt;
                            utf8_text = decode_target_bytes(std::string_view(abuf.data(), cnt), r->target_charset);
                        }
                    }
                    if (!utf8_text.empty()) {
                        while (!utf8_text.empty() && (utf8_text.back() == '\r' || utf8_text.back() == '\n'))
                            utf8_text.pop_back();
                        // ERT 在 err_pipe 模式下已通过 EASYLENS_DEBUG_STDERR_PIPE=1 跳过重复的 ODS 发送；
                        // 此处保留全部 ODS（覆盖 暂停 / spec::调试输出 / 第三方直接调用 OutputDebugString）。
                        if (!utf8_text.empty()) {
                            self->post_program_output(utf8_text);
                        }
                    }
                    break;
                }
                case EXCEPTION_DEBUG_EVENT: {
                    const EXCEPTION_RECORD& ex = ev.u.Exception.ExceptionRecord;
                    const DWORD raw_code = ex.ExceptionCode;
                    const uint64_t address = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ex.ExceptionAddress));

                    if (stopping) break;

                    // 1) 接收 easycl 运行时 ImageReady 握手异常 (0x40655944)
                    if (r->engine.payload.runtime_reports_image && r->engine.stage == 0u &&
                        raw_code == protocol::ImageReady && ex.NumberParameters >= protocol::ThreadTable) {
                        r->engine.code_base     = static_cast<uint64_t>(ex.ExceptionInformation[protocol::CodeBase]);
                        r->engine.variable_base = static_cast<uint64_t>(ex.ExceptionInformation[protocol::VariableBase]);
                        if (r->engine.payload.llvm_debug_map) {
                            if (ex.NumberParameters >= protocol::FieldCount)
                                r->engine.thread_table = static_cast<uint64_t>(ex.ExceptionInformation[protocol::ThreadTable]);
                            r->engine.text_pool = static_cast<uint64_t>(ex.ExceptionInformation[protocol::ConstantBase]);
                            uint32_t magic = 0;
                            if (!LiveDebugEngine::read_mem(pi.hProcess, r->engine.text_pool, &magic, sizeof(magic)) ||
                                magic != EASY_DEBUG_TEXT_MAGIC) r->engine.text_pool = 0;
                            self->can_replace_text = r->engine.text_pool != 0;
                            r->engine.stage = 4u;
                            for (const auto& pt : r->engine.payload.points) {
                                if (pt.marked != 0u) {
                                    (void)r->engine.bind(pi.hProcess, pt.handler, pt.source, true);
                                }
                            }
                            self->apply_pending_binds(*r, pi.hProcess);
                        } else {
                            r->engine.stage = 3u;
                        }
                        break;
                    }

                    // 2) 吞掉系统加载器初始断点（Win64 调试 WOW64 32 位目标会收到 64+32 两次）
#if defined(_WIN64)
                    if (r->engine.target_is_wow64) {
                        if (raw_code == EXCEPTION_BREAKPOINT && initial_bp_64) {
                            initial_bp_64 = false;
                            break;
                        }
                        if (raw_code == kStatusWx86Breakpoint && initial_bp_32 && r->engine.stage < 4u) {
                            initial_bp_32 = false;
                            break;
                        }
                    } else
#endif
                    {
                        if (raw_code == EXCEPTION_BREAKPOINT && initial_bp_32 && r->engine.stage < 4u) {
                            initial_bp_32 = false;
                            break;
                        }
                    }

                    DWORD norm_code = raw_code;
#if defined(_WIN64)
                    if (r->engine.target_is_wow64) {
                        if (raw_code == kStatusWx86Breakpoint) norm_code = EXCEPTION_BREAKPOINT;
                        else if (raw_code == kStatusWx86SingleStep) norm_code = EXCEPTION_SINGLE_STEP;
                    }
#endif

                    // 3) 源码断点 / 单步重装命中
                    RawDebugPoint hit_point{};
                    bool is_temp_only = false;
                    int source_hit = 0;
                    if (r->engine.stage == 4u) {
                        HANDLE th = ::OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, ev.dwThreadId);
                        if (th) {
                            source_hit = r->engine.handle_hit(pi.hProcess, th, ev.dwProcessId, ev.dwThreadId,
                                                              address, norm_code, hit_point, is_temp_only);
                            ::CloseHandle(th);
                        }
                        if (source_hit == 1) {
                            break; // 已完成单步重装或跳过非目标帧，继续运行
                        }
                        if (source_hit < 0) {
                            self->post_output("调试断点状态异常，已终止被调试进程。", true);
                            ::TerminateProcess(pi.hProcess, ERROR_BAD_FORMAT);
                            break;
                        }
                    }

                    continuation = DBG_EXCEPTION_NOT_HANDLED;
                    const bool ext_first_bp =
                        (ev.u.Exception.dwFirstChance != 0u) && (norm_code == EXCEPTION_BREAKPOINT) && (source_hit != 2);
                    if (!ext_first_bp &&
                        (ev.u.Exception.dwFirstChance == 0u ||
                         norm_code == EXCEPTION_BREAKPOINT ||
                         norm_code == EXCEPTION_SINGLE_STEP)) {
                        HANDLE th = ::OpenThread(THREAD_GET_CONTEXT, FALSE, ev.dwThreadId);
                        std::string reg_line;
                        r->engine.planner.frames.clear();
                        if (th) {
                            TargetCtx ctx{};
                            if (read_target_ctx(th, r->engine.target_is_64, true, ctx)) {
                                char rbuf[160]{};
                                if (r->engine.target_is_64) {
                                    std::snprintf(rbuf, sizeof(rbuf), "RIP=%016llX RSP=%016llX RBP=%016llX RAX=%016llX",
                                                  static_cast<unsigned long long>(ctx.ip),
                                                  static_cast<unsigned long long>(ctx.sp),
                                                  static_cast<unsigned long long>(ctx.bp),
                                                  static_cast<unsigned long long>(ctx.ax));
                                } else {
                                    std::snprintf(rbuf, sizeof(rbuf), "EIP=%08X ESP=%08X EBP=%08X EAX=%08X",
                                                  static_cast<unsigned>(ctx.ip),
                                                  static_cast<unsigned>(ctx.sp),
                                                  static_cast<unsigned>(ctx.bp),
                                                  static_cast<unsigned>(ctx.ax));
                                }
                                reg_line = rbuf;
                                r->engine.planner.frames = r->engine.walk_stack(pi.hProcess, ev.dwThreadId, ctx, address);
                            }
                            ::CloseHandle(th);
                        }

                        auto frames = r->engine.thread_stack(ev.dwThreadId);
                        std::vector<DebugStackFrame> ui_frames = r->build_ui_frames(r->engine.planner.frames);
                        std::vector<DebugThread> threads;
                        std::vector<DebugVariableSnapshot> ui_vars;
                        if (source_hit == 2) {
                            ui_vars = self->read_live_variables(pi.hProcess, *r, frames);
                            // 若命中的是用户持久断点且附带条件/跳过计数未满足，自动静默继续！
                            if (!is_temp_only &&
                                self->should_auto_continue_condition(hit_point.handler, hit_point.source, ui_vars)) {
                                continuation = DBG_CONTINUE;
                                break;
                            }
                        }

                        const bool is_rt_err = (norm_code != EXCEPTION_BREAKPOINT && norm_code != EXCEPTION_SINGLE_STEP);
                        {
                            char msg[320]{};
                            if (r->engine.target_is_64) {
                                std::snprintf(msg, sizeof(msg),
                                              "调试暂停：%s (0x%08X) @ 0x%016llX%s",
                                              win32_exception_name(norm_code),
                                              static_cast<unsigned>(norm_code),
                                              static_cast<unsigned long long>(address),
                                              reg_line.empty() ? "" : ("  [" + reg_line + "]").c_str());
                            } else {
                                std::snprintf(msg, sizeof(msg),
                                              "调试暂停：%s (0x%08X) @ 0x%08X%s",
                                              win32_exception_name(norm_code),
                                              static_cast<unsigned>(norm_code),
                                              static_cast<unsigned>(address),
                                              reg_line.empty() ? "" : ("  [" + reg_line + "]").c_str());
                            }
                            self->post_output(msg, is_rt_err, is_rt_err);
                        }

                        ::ResetEvent(self->resume_event);
                        if (source_hit == 2)
                            threads = r->build_ui_threads(r->engine.inspect_threads(pi.hProcess));
                        self->publish_pause(source_hit == 2, hit_point.handler, hit_point.source,
                                            ev.dwThreadId, std::move(threads), std::move(ui_frames), std::move(ui_vars));

                        uint32_t frame_index = 0;
                        detail::WindowsMemory<4> memory32{pi.hProcess, r->target_charset, r->engine.text_pool};
                        detail::WindowsMemory<8> memory64{pi.hProcess, r->target_charset, r->engine.text_pool};
                        memory32.owner_thread = memory64.owner_thread = ev.dwThreadId;
                        HANDLE waits[2] = {self->stop_event, self->resume_event};
                        DWORD sel = WAIT_OBJECT_0;
                        for (;;) {
                            sel = ::WaitForMultipleObjects(2, waits, FALSE, 80);
                            if (sel == WAIT_TIMEOUT) {
                                self->apply_pending_binds(*r, pi.hProcess);
                                auto edit = self->take_edit();
                                if (edit.op == wire::SelectThread) {
                                    frames = r->engine.thread_stack(edit.node);
                                    frame_index = 0;
                                    auto vars = self->read_live_variables(pi.hProcess, *r, frames);
                                    self->publish_variables(0, std::move(vars), true, nullptr, edit.node,
                                                            r->build_ui_frames(frames));
                                } else if (edit.op == wire::SelectFrame) {
                                    frame_index = edit.node;
                                    auto vars = self->read_live_variables(pi.hProcess, *r, frames, frame_index);
                                    self->publish_variables(frame_index, std::move(vars), true);
                                } else if (edit.op) {
                                    uint64_t release_frame = 0;
                                    if (edit.op == wire::Assign && edit.node && edit.node <= r->tree.rows.size()) {
                                        // 只有独立局部槽能确定所属帧。间接形参、成员及全局量
                                        // 可能与更早的调用者共享，等最外层语句完成再回收。
                                        const auto& var = r->tree.rows[edit.node - 1].value;
                                        const auto dit = r->declarations.find(var.id);
                                        const bool is_static = dit != r->declarations.end() && (dit->second.flags & 0x01u) != 0u;
                                        release_frame = var.group == 2 && !var.parent && !is_static
                                            ? frames[frame_index].frame : frames.back().frame;
                                    }
                                    bool success = false;
                                    const char* edit_err = nullptr;
                                    bool invalid_pool = false;
                                    if (r->engine.target_is_64) {
                                        memory64.error = nullptr;
                                        if (edit.op == wire::Assign) memory64.release_frame = release_frame;
                                        success = r->tree.apply(memory64, r->slots, edit);
                                        edit_err = memory64.error;
                                        invalid_pool = memory64.invalid_pool;
                                    } else {
                                        memory32.error = nullptr;
                                        if (edit.op == wire::Assign) memory32.release_frame = release_frame;
                                        success = r->tree.apply(memory32, r->slots, edit);
                                        edit_err = memory32.error;
                                        invalid_pool = memory32.invalid_pool;
                                    }
                                    if (invalid_pool) {
                                        self->post_output("无法恢复文本缓冲区，已停止本次调试。", true);
                                        sel = WAIT_OBJECT_0;
                                        break;
                                    }
                                    const auto handler = frames[frame_index].handler;
                                    auto vars = describe_rows(*r, handler, r->tree.rows, r->engine.ptr_size());
                                    self->publish_variables(frame_index, std::move(vars), success, edit_err);
                                }
                                continue;
                            }
                            if (sel == WAIT_OBJECT_0 + 1) {
                                self->apply_pending_binds(*r, pi.hProcess);
                                const uint32_t smode = self->pending_step_mode.exchange(0u);
                                if (smode >= 1u && smode <= 3u) {
                                    if (!r->engine.plan_step(pi.hProcess, ev.dwThreadId, smode)) {
                                        if (!r->engine.clear_temporary(pi.hProcess)) {
                                            ::TerminateProcess(pi.hProcess, ERROR_BAD_FORMAT);
                                            sel = WAIT_OBJECT_0;
                                            break;
                                        }
                                        self->resume_after_seq.store(0);
                                        self->post_output("源码步进规划失败，仍停在当前源码位置。", false);
                                        continue;
                                    }
                                }
                            }
                            break;
                        }

                        r->slots.clear();
                        r->tree.release();
                        self->paused.store(false);
                        self->can_step.store(false);
                        self->post_locate(0u, 0u);
                        self->post_state(false);

                        if (sel == WAIT_OBJECT_0) {
                            stopping = true;
                            continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
                            already_continued = true;
                            ::TerminateProcess(pi.hProcess, 0);
                        } else if (norm_code == EXCEPTION_BREAKPOINT || norm_code == EXCEPTION_SINGLE_STEP) {
                            continuation = DBG_CONTINUE;
                        }
                    }
                    break;
                }
                case EXIT_PROCESS_DEBUG_EVENT: {
                    self->exit_code.store(ev.u.ExitProcess.dwExitCode);
                    char msg[128]{};
                    std::snprintf(msg, sizeof(msg), "调试进程已结束，退出码 %u (0x%08X)。",
                                  static_cast<unsigned>(ev.u.ExitProcess.dwExitCode),
                                  static_cast<unsigned>(ev.u.ExitProcess.dwExitCode));
                    self->post_output(msg, false);
                    exit_loop = true;
                    break;
                }
                default:
                    break;
            }

            if (exit_loop) {
                continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
                break;
            }
            if (already_continued) continue;
            if (!continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, continuation)) {
                break;
            }
        }

        if (stopping) {
            self->stop_requested.store(true);
            ::WaitForSingleObject(pi.hProcess, 5000);
        }
        self->target_exited.store(true);
        self->cv.notify_all();
        close_handle_safe(pi.hProcess);
        close_handle_safe(job);
        if (err_thread.joinable()) {
            HANDLE th = static_cast<HANDLE>(err_thread.native_handle());
            if (th && ::WaitForSingleObject(th, 300) == WAIT_TIMEOUT) {
                ::CancelSynchronousIo(th);
            }
            err_thread.join();
        }

        self->finish();
        self->cleanup_stage_dir();
        return 0;
    }

    void release_handles() {
        close_handle_safe(thread_handle);
        close_handle_safe(stop_event);
        close_handle_safe(ready_event);
        close_handle_safe(resume_event);
    }
#endif // _WIN32
};

// 7. IdeDebugSession 公开接口实现

IdeDebugSession::IdeDebugSession() : impl_(std::make_unique<Impl>()) {}

IdeDebugSession::~IdeDebugSession() {
    (void)stop();
}

bool IdeDebugSession::start(const DebugStartOptions& opts, std::string& out_error) {
    out_error.clear();
#ifndef _WIN32
    (void)opts;
    out_error = "当前平台暂未接入源码级单步调试器（Windows 支持 x86/x64 原生源码调试）。";
    return false;
#else
    if (impl_->active.load()) {
        out_error = "已有调试会话正在运行。";
        return false;
    }
    (void)stop();

    if (opts.executable_utf8.empty()) {
        out_error = "调试可执行文件路径为空。";
        return false;
    }

    auto req = std::make_unique<Impl::WorkerRequest>();
    req->self = impl_.get();
    req->executable = utf8_to_wide_win(opts.executable_utf8);
    req->working_dir = utf8_to_wide_win(opts.working_dir_utf8);
    req->args.reserve(opts.args_utf8.size());
    for (const auto& a : opts.args_utf8) {
        req->args.push_back(utf8_to_wide_win(a));
    }
    req->new_console = opts.new_console;
    if (!make_debug_environment(opts.source_path_utf8, req->environment)) {
        out_error = "无法读取调试进程所需的环境变量。";
        return false;
    }

    // 1) 加载 .debug.bin 映射
    if (!opts.payload_path_utf8.empty()) {
        if (!req->engine.payload.load_file(opts.payload_path_utf8, out_error)) {
            return false;
        }
    }

    // 2) 解析 snapshot.e，构建步进规划表与变量/子程序声明索引
    if (!opts.snapshot_path_utf8.empty()) {
        auto loaded = eobjparse::LoadProjectFile(utf8_to_fs_path(opts.snapshot_path_utf8));
        if (!loaded) {
            out_error = "无法解析调试快照工程：" + loaded.error().message;
            return false;
        }
        const auto& proj = *loaded;
        req->load(proj);
        for (const auto& h : proj.program.handlers) {
            StepSource ss;
            ss.id = h.id;
            ss.code.assign(h.code.statements.data(), h.code.statements.data() + h.code.statements.size());
            ss.regions.assign(h.code.blocks.data(), h.code.blocks.data() + h.code.blocks.size());
            ss.enter = true;
            if (auto ait = req->asm_names.find(h.assembly); ait != req->asm_names.end()) {
                if (ait->second.starts_with("_模块_")) ss.enter = false;
            }
            for (const auto& pt : req->engine.payload.points) {
                if (pt.handler == h.id) ss.mapped.push_back(pt.source);
            }
            req->engine.planner.sources.push_back(std::move(ss));
        }
    }

    impl_->prepare(opts, req->engine.payload.points, true);

    impl_->stop_event   = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->ready_event  = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->resume_event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!impl_->stop_event || !impl_->ready_event || !impl_->resume_event) {
        impl_->release_handles();
        out_error = "无法创建调试同步事件对象。";
        return false;
    }

    impl_->start_error = 0;
    impl_->activate();

    Impl::WorkerRequest* raw_req = req.release();
    impl_->thread_handle = ::CreateThread(nullptr, 0, &Impl::worker_proc, raw_req, 0, nullptr);
    if (!impl_->thread_handle) {
        delete raw_req;
        impl_->active.store(false);
        impl_->release_handles();
        out_error = "无法启动调试工作线程。";
        return false;
    }

    const DWORD ready_res = ::WaitForSingleObject(impl_->ready_event, 5000);
    if (ready_res != WAIT_OBJECT_0 || impl_->start_error != 0u) {
        const DWORD err = impl_->start_error;
        (void)stop();
        out_error = "启动调试目标失败（错误码 " + std::to_string(err) + "）。";
        return false;
    }

    impl_->post_state(false);
    return true;
#endif
}

bool IdeDebugSession::start_remote(const DebugStartOptions& opts, const eobjparse::Project& project,
                                   uint16_t& port, std::string& token, std::string& out_error) {
    out_error.clear();
    if (impl_->active) {
        out_error = "已有调试会话正在运行。";
        return false;
    }
    (void)stop();
    auto link = std::make_unique<detail::DebugLink>(impl_->stopping_link);
    if (!link->prepare(port, token, opts.linux_target)) {
        out_error = "无法建立本机源码调试连接。";
        return false;
    }

    SourceIndex index;
    index.load(project);
    std::vector<RawDebugPoint> points;
    for (const auto& [id, rows] : index.stmt_rows_by_handler) {
        for (const auto& row : rows) {
            if (row.executable) points.push_back({id, row.offset});
        }
    }
    impl_->prepare(opts, std::move(points), false);
    impl_->stopping_link.store(false);
    impl_->activate();
    impl_->post_state();
    impl_->link_thread = std::thread([self = impl_.get(), link = std::move(link),
                                     index = std::move(index), entry = opts.break_at_entry, linux_target = opts.linux_target] {
        self->remote_worker(*link, index, entry, linux_target);
        self->finish();
    });
    return true;
}

bool IdeDebugSession::stop() {
    if (impl_->link_thread.joinable()) {
        const bool was_active = impl_->active.load();
        impl_->stopping_link.store(true);
        impl_->link_thread.join();
        return was_active;
    }
#ifndef _WIN32
    impl_->cleanup_stage_dir();
    return false;
#else
    if (!impl_->thread_handle) {
        impl_->cleanup_stage_dir();
        return false;
    }
    const bool was_active = impl_->active.load();
    impl_->stop_requested.store(true);
    if (impl_->stop_event) ::SetEvent(impl_->stop_event);
    impl_->cv.notify_all();
    ::WaitForSingleObject(impl_->thread_handle, 7000);
    impl_->release_handles();
    impl_->active.store(false);
    impl_->paused.store(false);
    impl_->can_step.store(false);
    impl_->cleanup_stage_dir();
    return was_active;
#endif
}

bool IdeDebugSession::select_thread(uint32_t tid, std::string& error) {
    std::lock_guard lock(impl_->mu);
    if (!impl_->can_inspect(error)) return false;
    const auto& threads = impl_->latest_stack.threads;
    const auto it = std::ranges::find(threads, tid, &DebugThread::tid);
    if (it == threads.end() || !it->frames) {
        error = "该线程没有停在可查看的源码位置。";
        return false;
    }
    impl_->pending_edit = {wire::SelectThread, tid, {}};
    impl_->editing = true;
    return true;
}

uint32_t IdeDebugSession::stopped_thread() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.stopped_tid : 0u;
}

uint32_t IdeDebugSession::selected_thread() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.selected_tid : 0u;
}

bool IdeDebugSession::select_frame(uint32_t index, std::string& error) {
    std::lock_guard lock(impl_->mu);
    if (!impl_->can_inspect(error)) return false;
    if (index >= impl_->latest_stack.frames.size() || !impl_->latest_stack.frames[index].handler_id) {
        error = "此调用层没有可用的源码信息。";
        return false;
    }
    impl_->pending_edit = {wire::SelectFrame, index, {}};
    impl_->editing = true;
    return true;
}

uint32_t IdeDebugSession::selected_frame() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->selected : 0u;
}

uint32_t IdeDebugSession::selected_handler() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused && impl_->selected < impl_->latest_stack.frames.size()
        ? impl_->latest_stack.frames[impl_->selected].handler_id : 0u;
}

bool IdeDebugSession::expand_variable(const DebugVariableSnapshot& var, bool expanded, std::string& error) {
    return impl_->request_edit(var, expanded ? wire::Expand : wire::Collapse, {}, error);
}

bool IdeDebugSession::set_variable(const DebugVariableSnapshot& var, std::string_view value, std::string& error) {
    return impl_->request_edit(var, wire::Assign, value, error);
}

bool IdeDebugSession::resume() {
    if (!impl_->queue_resume(0)) return false;
    if (impl_->link_thread.joinable()) return true;
#ifdef _WIN32
    return impl_->resume_event && ::SetEvent(impl_->resume_event) != FALSE;
#else
    return false;
#endif
}

bool IdeDebugSession::step(DebugStepMode mode) {
    if (!impl_->queue_resume(static_cast<uint32_t>(mode))) return false;
    if (impl_->link_thread.joinable()) return true;
#ifdef _WIN32
    return impl_->resume_event && ::SetEvent(impl_->resume_event) != FALSE;
#else
    return false;
#endif
}

bool IdeDebugSession::bind_breakpoint(uint32_t handler_id, uint32_t stmt_offset, bool enabled) {
    if (!impl_->active.load()) return false;
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    if (mapped == 0xFFFFFFFFu) return false;
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->pending_binds.push_back({handler_id, mapped, enabled});
    return true;
}

void IdeDebugSession::set_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset,
                                               const std::string& expr_utf8, int32_t skip_count) {
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    const uint32_t target_src = (mapped != 0xFFFFFFFFu) ? mapped : stmt_offset;
    std::lock_guard<std::mutex> lk(impl_->mu);
    if (expr_utf8.empty() && skip_count <= 0) {
        impl_->conditions.erase({handler_id, target_src});
    } else {
        impl_->conditions[{handler_id, target_src}] = {expr_utf8, std::max<int32_t>(0, skip_count), 0};
    }
}

void IdeDebugSession::remove_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset) {
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->conditions.erase({handler_id, stmt_offset});
    if (mapped != 0xFFFFFFFFu) impl_->conditions.erase({handler_id, mapped});
}

void IdeDebugSession::clear_breakpoint_conditions() {
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->conditions.clear();
}

uint32_t IdeDebugSession::resolve_source_point(uint32_t handler_id, uint32_t stmt_offset) const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->resolve_point(handler_id, stmt_offset);
}

bool IdeDebugSession::is_active() const noexcept { return impl_->active.load(); }
bool IdeDebugSession::is_paused() const noexcept { return impl_->active.load() && impl_->paused.load(); }
bool IdeDebugSession::can_step() const noexcept { return impl_->active.load() && impl_->paused.load() && impl_->can_step.load(); }
uint32_t IdeDebugSession::process_id() const noexcept { return impl_->pid.load(); }
uint32_t IdeDebugSession::exit_code() const noexcept { return impl_->exit_code.load(); }
uint32_t IdeDebugSession::current_handler() const noexcept { return impl_->cur_handler.load(); }
uint32_t IdeDebugSession::current_source() const noexcept { return impl_->cur_source.load(); }

std::vector<DebugThread> IdeDebugSession::latest_threads() const {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.threads : std::vector<DebugThread>{};
}

std::vector<DebugStackFrame> IdeDebugSession::latest_frames() const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->latest_stack.frames;
}

std::vector<DebugVariableSnapshot> IdeDebugSession::latest_variables() const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->latest_variables;
}

size_t IdeDebugSession::poll_events(std::vector<DebugEvent>& out_events) {
    constexpr size_t kMaxProgramOutputsPerPoll = 512u;
    size_t popped = 0;
    size_t prog_popped = 0;
    {
        std::lock_guard<std::mutex> lk(impl_->mu);
        while (!impl_->events.empty()) {
            const bool is_prog = (impl_->events.front().kind == DebugEvent::Kind::ProgramOutput);
            if (is_prog && prog_popped >= kMaxProgramOutputsPerPoll) break;
            if (is_prog) {
                ++prog_popped;
                if (impl_->pending_program_outputs > 0) --impl_->pending_program_outputs;
            }
            out_events.push_back(std::move(impl_->events.front()));
            impl_->events.pop_front();
            ++popped;
        }
    }
    if (prog_popped > 0) impl_->cv.notify_all();
    return popped;
}

bool IdeDebugSession::has_pending_events() const noexcept {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return !impl_->events.empty();
}

bool IdeDebugSession::wait_for_paused(uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lk(impl_->mu);
    const auto ready = [&] {
        return (impl_->paused.load() && impl_->pause_seq.load() > impl_->resume_after_seq.load()) ||
               !impl_->active.load();
    };
    return impl_->cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), ready) &&
           impl_->paused.load() && impl_->pause_seq.load() > impl_->resume_after_seq.load();
}

bool IdeDebugSession::wait_for_exit(uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lk(impl_->mu);
    return impl_->cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] {
        return !impl_->active.load();
    });
}

DebugExprResult IdeDebugSession::evaluate(std::string_view expr_utf8) const {
    if (!is_paused()) {
        DebugExprResult r;
        r.error = "当前未暂停在调试位置";
        return r;
    }
    const auto vars = latest_variables();
    return evaluate_debug_expression(expr_utf8, vars, vars.empty() ? 0u : vars.front().handler_id);
}

} // namespace easycore_ide::core
