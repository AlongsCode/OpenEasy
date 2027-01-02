#pragma once

// Internal shared declarations for the split statement_compiler translation units.

#include "easy_lang/statement_compiler.hpp"

#include "eobjparse/program/token.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang::stmt_detail {

using eobjparse::program::CallLibrary::kPendingText;
using eobjparse::program::kCallResultReferenceId;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;

// ----------------------------------------------------------------------------
// Internal AST / Compilation Outcome Types
// ----------------------------------------------------------------------------

struct ExprVal {
    std::vector<uint8_t> bytes;
    uint32_t             type = 0u;
    bool                 is_array = false;
    uint8_t              array_dims = 0u;
    bool                 owner_only = false;
    uint16_t             call_syntax_key = 0u;
};

struct RawLiteralMap {
    const std::vector<std::string>* literals = nullptr;
    std::vector<size_t>             index_by_token; // Maps token index in original token vector -> literal index
};

struct ExecutableOutcome {
    bool                          ok = false;
    std::vector<uint8_t>          call_bytes; // Starts with 0x21, header has empty first/second text
    uint32_t                      command_id = 0u;
    uint16_t                      library_slot = kPendingText;
    uint16_t                      syntax_key = 0u;
    uint16_t                      call_flags = 0u;
    int                           error_code = 0;
    std::string                   error_message;
    std::string                   failing_symbol;
    size_t                        error_column = 0u;
    std::vector<StatementWarning> warnings;
};

// ----------------------------------------------------------------------------
// Recursive-Descent Expression & Statement Compiler Engine
// ----------------------------------------------------------------------------

struct CompilerEngine {
    StatementCompileEnv&           env;
    const StatementCompileOptions& opts;
    const StatementToken*          tokens = nullptr;
    size_t                         token_count = 0u;
    size_t                         token_base_offset = 0u; // Index in full statement token stream for RawLiteralMap
    const RawLiteralMap*           raw_lit_map = nullptr;

    CompilerEngine(StatementCompileEnv& e,
                   const StatementCompileOptions& o,
                   const StatementToken* toks,
                   size_t count,
                   size_t base_off,
                   const RawLiteralMap* rmap) noexcept
        : env(e),
          opts(o),
          tokens(toks),
          token_count(count),
          token_base_offset(base_off),
          raw_lit_map(rmap) {}

    size_t                         pos = 0u;
    bool                           prefer_json_brace = false;
    bool                           assignment_lhs = false;
    bool                           speculative = false;

    int                            error_code = 0;
    std::string                    error_message;
    std::string                    failing_symbol;
    size_t                         error_column = 0u;

    std::vector<std::string>       called_fallibles;
    std::vector<std::string>       called_byref_handlers;
    std::vector<std::string>       referenced_vars;
    std::vector<StatementWarning>  warnings;

    const StatementToken& peek(size_t offset = 0u) const noexcept {
        static const StatementToken kEndTok{StatementTokenKind::End, {}, 0u, 0u, false};
        if (!tokens || token_count == 0u) return kEndTok;
        const size_t idx = std::min(pos + offset, token_count - 1u);
        return tokens[idx];
    }

    bool at_end() const noexcept {
        return peek().kind == StatementTokenKind::End;
    }

    bool fail(int code, std::string msg, std::string sym = {}, size_t col = 0u) {
        if (error_code == 0) {
            error_code = code;
            error_message = std::move(msg);
            if (!sym.empty()) failing_symbol = std::move(sym);
            error_column = (col > 0u) ? col : (peek().offset + 1u);
        }
        return false;
    }

    // Defined in stmt_emit.cpp
    void emit_text_token_at(size_t local_tok_idx, std::string_view utf8, std::vector<uint8_t>& out) const;
    void emit_default_arg(const ResolvedCall& rc, size_t arg_idx, std::vector<uint8_t>& out) const;
    bool emit_json_ctor_call(bool is_array,
                             const std::vector<std::optional<ExprVal>>& args,
                             ExprVal& out);
    bool emit_binary_op(uint16_t syntax_key,
                        const char* op_label,
                        const ExprVal& lhs,
                        const ExprVal& rhs,
                        ExprVal& out);
    static bool wrap_call_as_chain_if_needed(ExprVal& v);

    // Defined in stmt_call.cpp
    std::optional<ResolvedCall> lookup_syntax_op(uint16_t syntax_key, const char* fallback_label);
    bool arg_prefers_json(const ResolvedCall* rc, size_t arg_idx) const;
    bool emit_call_with_args(uint8_t tag,
                             const ResolvedCall& rc,
                             const std::vector<uint8_t>& receiver_chain,
                             const std::vector<std::optional<ExprVal>>& passed,
                             std::string_view comment_utf8,
                             const std::string* raw_comment_override,
                             std::vector<uint8_t>& out);
    bool parse_arg_list(std::vector<std::optional<ExprVal>>& out_args,
                        const ResolvedCall* target_call = nullptr);

    // Defined in stmt_expr.cpp
    bool validate_json_literal_value(const ExprVal& v, const std::string& slot_label);
    bool parse_json_value_item(std::optional<ExprVal>& out_item, const std::string& slot_label);
    bool parse_or(ExprVal& out);
    bool parse_and(ExprVal& out);
    bool parse_compare(ExprVal& out);
    bool parse_add(ExprVal& out);
    bool parse_mod(ExprVal& out);
    bool parse_idiv(ExprVal& out);
    bool parse_mul(ExprVal& out);
    bool parse_unary(ExprVal& out);
    bool parse_postfix(ExprVal& out);
    bool parse_primary(ExprVal& out);
};

// ----------------------------------------------------------------------------
// UTF-8 / Lexing Helpers (Defined in stmt_lexer.cpp)
// ----------------------------------------------------------------------------

bool decode_utf8(std::string_view s, size_t offset, uint32_t& out_cp, size_t& out_len) noexcept;
bool is_ascii_digit(unsigned char c) noexcept;
bool ascii_iequals(std::string_view a, std::string_view b) noexcept;
std::string_view trim_line_sv(std::string_view sv) noexcept;
std::string_view trim_ascii_ws(std::string_view sv) noexcept;
bool starts_with_directive(std::string_view text, std::string_view kw, bool had_dot) noexcept;

// ----------------------------------------------------------------------------
// Bytecode / Record Emission & Serialization Helpers (Defined in stmt_emit.cpp)
// ----------------------------------------------------------------------------

void push_u16(std::vector<uint8_t>& buf, uint16_t v);
void push_u32(std::vector<uint8_t>& buf, uint32_t v);
void push_u64(std::vector<uint8_t>& buf, uint64_t v);
void push_f64(std::vector<uint8_t>& buf, double v);
void push_vec(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src);
void push_eobj_bytes(std::vector<uint8_t>& dst, const eobjparse::bytes& src);
void push_raw_text_token(std::vector<uint8_t>& buf, std::string_view encoded_bytes);
void push_utf8_text_token(std::vector<uint8_t>& buf,
                          std::string_view utf8,
                          eobjparse::text::Charset cs);
void push_call_header_raw(std::vector<uint8_t>& buf,
                          uint8_t tag,
                          uint32_t cmd_id,
                          uint16_t lib_slot,
                          uint16_t flags,
                          std::string_view first_encoded,
                          std::string_view second_encoded);
void push_call_header_utf8(std::vector<uint8_t>& buf,
                           uint8_t tag,
                           uint32_t cmd_id,
                           uint16_t lib_slot,
                           uint16_t flags,
                           std::string_view first_utf8,
                           std::string_view second_utf8,
                           eobjparse::text::Charset cs,
                           const std::string* raw_second_override = nullptr);

bool parse_unsigned_literal(std::string_view text, uint64_t& value) noexcept;
bool parse_wide_uint64(std::string_view text, uint64_t& value) noexcept;
uint32_t encode_number_literal(std::string_view s, std::vector<uint8_t>& out_bytes);
void check_integer_literal_overflow_warning(uint32_t dst_type,
                                            bool dst_is_array,
                                            const std::vector<uint8_t>& rhs_bytes,
                                            std::vector<StatementWarning>& warnings);

bool is_allowed_json_value_type(uint32_t dt) noexcept;
bool is_var_chain(const std::vector<uint8_t>& b) noexcept;
bool is_call_expr_bytes(const std::vector<uint8_t>& b) noexcept;

bool build_raw_literal_map(const std::vector<StatementToken>& tokens,
                           const std::vector<std::string>* raw_literals,
                           RawLiteralMap& out_map,
                           int& out_err_code,
                           std::string& out_err_msg);
void merge_warnings(std::vector<StatementWarning>& dst, const std::vector<StatementWarning>& src);
void copy_engine_error(const CompilerEngine& ec, ExecutableOutcome& out);
void finalize_statement_record(const std::vector<uint8_t>& call_bytes,
                               uint8_t tag,
                               uint16_t flags,
                               std::string_view comment_utf8,
                               const std::string* raw_comment_override,
                               eobjparse::text::Charset cs,
                               std::vector<uint8_t>& out);
StatementLexOptions make_lex_options(const StatementCompileOptions& opts) noexcept;

// ----------------------------------------------------------------------------
// Control-Flow Compilation & Flow Rules (Defined in stmt_control.cpp)
// ----------------------------------------------------------------------------

bool in_try_body(const std::vector<ControlFrame>* stack) noexcept;
ControlFrame* innermost_concurrent(std::vector<ControlFrame>* stack) noexcept;
bool is_readonly_catch_var(const std::vector<ControlFrame>* stack, std::string_view name) noexcept;
bool has_enclosing_loop(const std::vector<ControlFrame>* stack, bool stop_at_concurrent) noexcept;
bool is_empty_paren_tail(std::string_view tail) noexcept;

bool check_engine_flow_rules(const CompilerEngine& ec,
                             const StatementCompileOptions& opts,
                             std::vector<ControlFrame>* block_stack,
                             bool allow_fallible_here,
                             ExecutableOutcome& out);

ExecutableOutcome compile_async_spawn_statement(StatementCompileEnv& env,
                                                const std::vector<StatementToken>& tokens,
                                                const RawLiteralMap& raw_lit_map,
                                                const StatementCompileOptions& opts,
                                                ControlFrame* conc_frame);

bool try_compile_control_directive_line(StatementCompileEnv& env,
                                        std::string_view trimmed,
                                        std::vector<ControlFrame>* block_stack,
                                        std::vector<uint8_t>& out_stream,
                                        const StatementCompileOptions& opts,
                                        StatementCompileResult& res);

// ----------------------------------------------------------------------------
// Executable Statement & Call Compilation (Defined in stmt_call.cpp & stmt_call_assign.cpp)
// ----------------------------------------------------------------------------

std::optional<ExecutableOutcome> try_compile_assignment_statement(
    StatementCompileEnv& env,
    const std::vector<StatementToken>& tokens,
    const RawLiteralMap& raw_lit_map,
    const StatementCompileOptions& opts,
    std::vector<ControlFrame>* block_stack);

ExecutableOutcome compile_executable_tokens(StatementCompileEnv& env,
                                            const std::vector<StatementToken>& tokens,
                                            const RawLiteralMap& raw_lit_map,
                                            const StatementCompileOptions& opts,
                                            std::vector<ControlFrame>* block_stack);

} // namespace easy_lang::stmt_detail
