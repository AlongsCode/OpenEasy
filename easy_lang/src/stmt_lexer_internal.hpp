#pragma once

// Internal shared character classification and date validation helpers for stmt_lexer units.

#include "statement_compiler_internal.hpp"

namespace easy_lang::stmt_detail {

bool is_ascii_hex(unsigned char c) noexcept;
bool is_ascii_bin(unsigned char c) noexcept;
bool is_ascii_letter(unsigned char c) noexcept;
bool is_fullwidth_digit_cp(uint32_t cp) noexcept;
bool is_non_ident_unicode_punct(uint32_t cp, bool legacy_compat) noexcept;
bool is_ident_start_at(std::string_view s, size_t offset, bool legacy_compat) noexcept;
bool is_ident_continue_at(std::string_view s, size_t offset, bool legacy_compat) noexcept;
bool is_space_at(std::string_view s, size_t offset, bool legacy_compat) noexcept;
bool peek_scope_op(std::string_view s, size_t offset, size_t& out_len) noexcept;
bool prev_ends_operand(StatementTokenKind kind) noexcept;
bool looks_like_malformed_date(std::string_view inner) noexcept;
bool looks_like_malformed_numeric_date(std::string_view inner) noexcept;

} // namespace easy_lang::stmt_detail
