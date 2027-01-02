#pragma once

#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang {

// Display metadata returned when resolving a support-library / core command.
struct ResolvedCommandDisplay {
    std::string name;
    uint16_t syntax_key = 0; // CMD_INFO::m_wReserved (0 if unknown / none)
    bool found = false;
};

// Display metadata returned when resolving a member or property accessor.
struct ResolvedMemberDisplay {
    std::string name;
    uint32_t value_type = 0; // Optional next owner type ID for chained `.` propagation
};

// 语法/符号解析接口（由 IDE / easy_migrate / easycl 实现，与 GUI/Win32 解耦）
class StatementFormatResolver {
public:
    virtual ~StatementFormatResolver() = default;

    [[nodiscard]] virtual ResolvedCommandDisplay resolve_command(
        uint16_t library_slot,
        uint32_t command_id,
        bool has_receiver) const = 0;

    [[nodiscard]] virtual std::string resolve_symbol(uint32_t id) const = 0;
    [[nodiscard]] virtual std::string resolve_member(uint32_t owner_type, uint32_t member_id) const = 0;
    [[nodiscard]] virtual std::string resolve_constant(uint32_t const_id) const = 0;
    [[nodiscard]] virtual std::string resolve_library_constant(uint32_t encoded_id) const = 0;
    [[nodiscard]] virtual std::string resolve_sdk_type_element(uint32_t owner_type, uint32_t elem_id) const = 0;
    [[nodiscard]] virtual std::string resolve_handler(uint32_t handler_id) const = 0;
    [[nodiscard]] virtual std::string resolve_dll_command(uint32_t dll_id) const = 0;

    // Optional: resolve a form or control unit symbol (defaults to resolve_symbol).
    [[nodiscard]] virtual std::string resolve_unit_or_form(uint32_t id) const {
        return resolve_symbol(id);
    }

    // Optional: identify JSON object/array literal constructor calls (out_kind: "object" or "array").
    [[nodiscard]] virtual bool is_json_command(
        uint16_t library_slot,
        uint32_t command_id,
        std::string* out_kind = nullptr) const {
        (void)library_slot;
        (void)command_id;
        (void)out_kind;
        return false;
    }

    // Optional: resolve a symbol's declared type ID to seed chained `.` member lookups.
    [[nodiscard]] virtual uint32_t resolve_symbol_type(uint32_t id) const {
        (void)id;
        return 0u;
    }

    // Optional: resolve a member/property along with its value type for chained `.` propagation.
    [[nodiscard]] virtual ResolvedMemberDisplay resolve_property(
        uint32_t owner_type,
        uint32_t member_id) const {
        return ResolvedMemberDisplay{resolve_member(owner_type, member_id), 0u};
    }

    // Optional: return true when `id` denotes an implicit unnamed Win32 root form unit
    // (units[0] with empty name), so chained member/method accesses omit the receiver prefix.
    [[nodiscard]] virtual bool is_implicit_form_root(uint32_t id) const {
        (void)id;
        return false;
    }
};

// Formatting options. Defaults produce canonical Easy source syntax.
struct StatementFormatOptions {
    bool use_fullwidth_assign = true;    // " ＝ " vs " = " for 赋值 / 连续赋值
    bool use_fullwidth_operators = true; // × ÷ ＋ － ＜ ＞ vs * / + - < >
    bool use_fullwidth_comma = false;    // "，" vs ", " between call / literal items
    bool dot_control_keywords = true;    // ".如果"/".否则"/".判断开始"/".尝试" vs bare keywords
    bool prefer_smart_quotes = true;     // Wrap strings containing '"' with “...” (else "" escaping)
    bool indent_blocks = true;           // Indent lines according to block depth in format_handler_body
    std::string indent_unit = "    ";    // Indentation string per block nesting level
    int base_indent_level = 0;           // Extra leading indentation levels in format_handler_body
    bool preserve_comment_prefix = true; // Preserve existing ', //, ‘, ’ prefix on comment-row text
    bool emit_blank_lines = true;        // Emit empty lines for blank 0xFFFF statements
    bool include_masked = true;          // Emit flags & 0x20 masked statements prefixed with "' "
    bool double_high_precision = false;  // Lossless shortest round-trip IEEE-754 double formatting
    bool space_before_index = true;      // "a [i]" vs "a[i]"
    bool close_unclosed_blocks = true;   // Synthesize missing block closers at end of truncated stream
};

// Structured line output for tooling (e.g. `easycl source --json` and `easycl search`).
struct FormattedLine {
    uint32_t line_no = 0; // 1-based emitted line index
    uint32_t offset = 0;  // Original Statement::offset in binary stream
    int depth = 0;        // Block indentation level (>= 0)
    std::string code;     // Formatted code without leading indentation or trailing comment
    std::string comment;  // Inline trailing comment without "' " prefix (empty if none)
};

// Canonical literal formatters.
[[nodiscard]] std::string format_double_literal(double value, bool high_precision = false);
[[nodiscard]] std::string format_ole_datetime_literal(double serial);
[[nodiscard]] std::string quote_easy_text_literal(std::string_view utf8, bool prefer_smart_quotes = true);

// Expression / argument / call formatters.
[[nodiscard]] std::string format_argument(
    const eobjparse::program::Argument& arg,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts = {});

[[nodiscard]] std::string format_call_expression(
    uint16_t library_slot,
    uint32_t command_id,
    const eobjparse::program::Argument* receiver,
    std::span<const eobjparse::program::Argument> args,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts = {});

// Single-statement and whole-handler body formatters.
[[nodiscard]] std::string format_statement_line(
    const eobjparse::program::Statement& st,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts = {});

[[nodiscard]] std::vector<FormattedLine> format_handler_lines(
    std::span<const eobjparse::program::Statement> statements,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts = {});

[[nodiscard]] std::vector<std::string> format_handler_body(
    std::span<const eobjparse::program::Statement> statements,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts = {});

} // namespace easy_lang
