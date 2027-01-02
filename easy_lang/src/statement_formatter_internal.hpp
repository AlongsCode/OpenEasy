#pragma once

// Internal shared declarations for statement_formatter translation units.

#include "easy_lang/statement_formatter.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace easy_lang::fmt_detail {

inline constexpr uint8_t kStreamSeparatorLast = 0x56u;

// Special syntax operations (core slot-0 operators, JSON literals, structured blocks).
enum class SpecialOp : uint8_t {
    None = 0,
    Mul,
    Div,
    IDiv,
    Mod,
    Add,
    Sub,
    Neg,
    Eq,
    Neq,
    Lt,
    Gt,
    Le,
    Ge,
    Like,
    And,
    Or,
    Not,
    Assign,
    AssignChain,
    AsyncSpawn,
    Await,
    JsonObject,
    JsonArray,
    TryBegin,
    TryCatch,
    TryEnd,
    ConcurrentBegin,
    ConcurrentEnd,
};

[[nodiscard]] std::string clean_stmt_text(std::string_view sv);

[[nodiscard]] SpecialOp classify_special_op(
    uint16_t library_slot,
    uint32_t command_id,
    bool has_receiver,
    uint16_t syntax_key,
    const StatementFormatResolver& resolver);

[[nodiscard]] std::string join_arguments(
    std::span<const eobjparse::program::Argument> args,
    const StatementFormatResolver& resolver,
    const StatementFormatOptions& opts);

} // namespace easy_lang::fmt_detail
