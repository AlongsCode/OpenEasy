#pragma once

// UTF-8 易语言单行语句与表达式编译器（供 IDE 与 easycl 共用，无 GUI/Win32 依赖）。

#include "edk/abi.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easy_lang {

// 1. Core Library Compiler Syntax Keys (`CMD_INFO::m_wReserved`)

namespace SyntaxKey {

inline constexpr uint16_t kIf              = 1u;     // 如果
inline constexpr uint16_t kIfTrue          = 2u;     // 如果真
inline constexpr uint16_t kSwitch          = 3u;     // 判断
inline constexpr uint16_t kWhile           = 4u;     // 判断循环首
inline constexpr uint16_t kWhileTail       = 5u;     // 判断循环尾
inline constexpr uint16_t kDoWhile         = 6u;     // 循环判断首
inline constexpr uint16_t kDoWhileTail     = 7u;     // 循环判断尾
inline constexpr uint16_t kFor             = 8u;     // 变量循环首
inline constexpr uint16_t kForTail         = 9u;     // 变量循环尾
inline constexpr uint16_t kCounter         = 10u;    // 计次循环首
inline constexpr uint16_t kCounterTail     = 11u;    // 计次循环尾
inline constexpr uint16_t kContinue        = 12u;    // 到循环尾
inline constexpr uint16_t kBreak           = 13u;    // 跳出循环
inline constexpr uint16_t kReturn          = 14u;    // 返回
inline constexpr uint16_t kEnd             = 15u;    // 结束
inline constexpr uint16_t kNegate          = 16u;    // 负
inline constexpr uint16_t kMultiply        = 17u;    // 相乘
inline constexpr uint16_t kDivide          = 18u;    // 相除
inline constexpr uint16_t kAdd             = 19u;    // 相加
inline constexpr uint16_t kSubtract        = 20u;    // 相减
inline constexpr uint16_t kEqual           = 21u;    // 等于
inline constexpr uint16_t kNotEqual        = 22u;    // 不等于
inline constexpr uint16_t kLess            = 23u;    // 小于
inline constexpr uint16_t kGreater         = 24u;    // 大于
inline constexpr uint16_t kLessEqual       = 25u;    // 小于或等于
inline constexpr uint16_t kGreaterEqual    = 26u;    // 大于或等于
inline constexpr uint16_t kAnd             = 27u;    // 并且
inline constexpr uint16_t kOr              = 28u;    // 或者
inline constexpr uint16_t kNot             = 29u;    // 取反
inline constexpr uint16_t kAssign          = 30u;    // 赋值
inline constexpr uint16_t kAssignChain     = 31u;    // 连续赋值

// Modern e26 structured / async / error-handling reserved codes
inline constexpr uint16_t kAsyncSpawn      = 63u;    // 异步 (0x003F)
inline constexpr uint16_t kReturnError     = 66u;    // 返回错误 (0x0042)
inline constexpr uint16_t kTryBegin        = 67u;    // 尝试 (0x0043)
inline constexpr uint16_t kTryCatch        = 68u;    // 出错 (0x0044)
inline constexpr uint16_t kTryEnd          = 69u;    // _尝试结束 (0x0045)
inline constexpr uint16_t kConcurrentBegin = 70u;    // 并发 (0x0046)
inline constexpr uint16_t kConcurrentEnd   = 71u;    // _并发结束 (0x0047)

// Classic krnln high-bit operator syntax keys
inline constexpr uint16_t kLike            = 33769u; // 近似等于 (0x83E9)
inline constexpr uint16_t kIDiv            = 33770u; // 整除 (0x83EA)
inline constexpr uint16_t kMod             = 33771u; // 求余数 (0x83EB)

} // namespace SyntaxKey

// Derive statement record tag (0x6A / 0x6B / 0x6C / 0x6E / 0x70 / 0x71)
// from a core command's `syntax_key` (1..11).
[[nodiscard]] constexpr uint8_t statement_tag_for_syntax_key(uint16_t syntax_key) noexcept {
    if (syntax_key >= 1u && syntax_key <= 11u) {
        if (syntax_key == 1u) return 0x6Bu; // IfStatement
        if (syntax_key == 2u) return 0x6Cu; // IfTrueStatement
        if (syntax_key == 3u) return 0x6Eu; // CaseStatement
        return (syntax_key & 1u) != 0u ? 0x71u : 0x70u; // LoopTail : LoopBegin
    }
    return 0x6Au; // CallStatement
}

// 2. Native UTF-8 Statement Lexer (Exposed for preview/tools & shared parser)

enum class StatementTokenKind : uint8_t {
    End = 0,
    Ident,
    Number,
    Text,
    DateTime,
    ConstRef,   // #常量 / #枚举.成员 / #库::枚举.成员
    SubAddr,    // &子程序 / &程序集::子程序
    BoolTrue,   // 真 / True
    BoolFalse,  // 假 / False
    EmptyArg,   // ?? / ？？
    LParen,     // ( / （
    RParen,     // ) / ）
    LBracket,   // [ / ［
    RBracket,   // ] / ］
    LBrace,     // { / ｛
    RBrace,     // } / ｝
    Comma,      // , / ，
    Colon,      // : / ：
    Dot,        // . / ． / 。
    AssignOrEq, // = / ＝ (statement-level assign or equality)
    PlusAssign, // += / ＋＝
    MinusAssign,// -= / －＝
    MulAssign,  // *= / ×＝ / ＊＝
    DivAssign,  // /= / ÷＝ / ／＝
    IDivAssign, // \= / ＼＝
    ModAssign,  // %= / ％＝
    PlusPlus,   // ++ / ＋＋
    MinusMinus, // -- / －－
    EqualEqual, // == / ＝＝ (always equality, never assignment)
    Neq,        // ≠ / <> / !=
    Lt,         // < / ＜
    Gt,         // > / ＞
    Le,         // ≤ / <=
    Ge,         // ≥ / >=
    Like,       // ≈ / ?=
    Plus,       // + / ＋
    Minus,      // - / －
    Mul,        // * / × / ＊ (/ ☆ / ★ in legacy_compat)
    Div,        // / / ÷ / ／
    IDiv,       // \ / ＼
    Mod,        // % / ％ (/ MOD in legacy_compat)
    And,        // 且 / && (/ AND / QIE / QUE in legacy_compat)
    Or,         // 或 / || (/ OR / HUO in legacy_compat)
    Not,        // ! / ！ / 非 (only when allow_prefix_not == true)
};

struct StatementToken {
    StatementTokenKind kind = StatementTokenKind::End;
    std::string        text;
    size_t             offset = 0;            // 0-based UTF-8 byte offset in line
    size_t             length = 0;            // UTF-8 byte length in line
    bool               had_leading_space = false;
};

struct StatementLexOptions {
    bool legacy_compat = true;         // ??, True/False, AND/OR/MOD/QIE/QUE/HUO, fullwidth digits/dots, D exp, .5, +-/- folding, @/#/! suffix
    bool allow_slash_comments = true;  // Treat // outside strings as line-end comment
    bool allow_prefix_not = false;     // Recognize unary ! / ！ / 非 / NOT
    bool allow_json_literals = true;   // Allow prefix [...] that is not a date as JSON array
    bool trim_comment_trailing = true; // Trim trailing spaces/tabs from comments (false keeps exact legacy comment tail)
};

struct StatementLexResult {
    bool                        ok = false;
    std::vector<StatementToken> tokens; // Always ends with StatementTokenKind::End when ok == true
    std::string                 comment;
    int                         error_code = 0;
    std::string                 error_message;
    size_t                      error_column = 0; // 1-based UTF-8 byte column
};

// Parse E-language OLE Automation date/time string (supports Chinese units,
// ASCII `-`/`/`/`.`/`:`, fullwidth digits/separators, and e.exe 5.9 bit-exact
// DATE fraction rounding).
[[nodiscard]] bool parse_statement_ole_datetime(std::string_view inner_utf8,
                                                double& out_serial) noexcept;

[[nodiscard]] StatementLexResult lex_statement_tokens(std::string_view line_utf8,
                                                      const StatementLexOptions& opts = {});

// 3. Semantic Environment Interface (`StatementCompileEnv`)

struct ResolvedReference {
    uint32_t         id = 0;
    uint32_t         type = 0;
    bool             is_array = false;
    uint8_t          array_dims = 0;
    bool             owner_only = false;          // Classic implicit-owner class reference (method call sets flags |= 0x10)
    uint32_t         implicit_member_id = 0;      // Classic Win32 implicit form property: emits 0x1D 0x38 <id> 0x39 <member> <owner> 0x37
    uint32_t         implicit_owner_type = 0;
    eobjparse::bytes custom_operand;              // Optional pre-encoded operand (overrides standard 0x1D 0x38 ... 0x37 emission)
};

struct ResolvedMember {
    uint32_t member_id = 0;
    uint32_t encoded_owner_type = 0; // If 0, compiler emits the queried owner_type
    uint32_t value_type = 0;
    bool     is_array = false;
    uint8_t  array_dims = 0;
};

struct ResolvedCall {
    uint32_t                      command_id = 0;
    uint16_t                      library_slot = 0;
    uint16_t                      syntax_key = 0;     // CMD_INFO::m_wReserved
    uint16_t                      call_flags = 0;     // CallPrefix::flags
    uint32_t                      return_type = 0;
    int32_t                       expected_args = -1; // < 0: emit exact passed args; >= 0: pad to expected_args and check overflow
    bool                          varargs = false;    // CommandState::AllowAppendNewArg (state & 0x20)
    bool                          returns_array = false;
    bool                          is_fallible = false;
    bool                          has_byref_param = false;
    std::string                   display_name;       // Optional diagnostic label (e.g. "命令「信息框」")
    std::vector<eobjparse::bytes> default_tokens;     // Optional pre-encoded default argument tokens
    std::vector<uint32_t>         param_types;        // Optional parameter data types (for prefer_json_brace)
    std::vector<bool>             param_optional;     // Optional per-param optionality (for W1005)
    std::vector<std::string>      param_names;        // Optional per-param names (for W1005)
};

struct ResolvedConstant {
    enum class Kind : uint8_t {
        ProjectConstant = 0x1Bu, // 0x1B + u32 id
        LibraryConstant = 0x1Cu, // 0x1C + u32 (((const_idx + 1) << 16) | (lib_slot + 1))
        SdkTypeElement  = 0x23u, // 0x23 + u32 owner_type + u32 element_id
    };
    Kind     kind = Kind::ProjectConstant;
    uint32_t id = 0;
    uint32_t owner_type = 0; // Used only for SdkTypeElement
    uint32_t value_type = 0; // Optional inferred value type
};

struct StatementWarning {
    std::string code;
    std::string message;
};

// Default standard krnln / ERT core library command metadata for a SyntaxKey.
[[nodiscard]] std::optional<ResolvedCall> default_core_call_for_syntax_key(uint16_t syntax_key);

class StatementCompileEnv {
public:
    virtual ~StatementCompileEnv() = default;

    virtual std::optional<ResolvedCall> find_call(std::string_view name_utf8,
                                                  std::string& out_error) = 0;

    // speculative == true 表示前瞻试探，不应写入非幂等诊断
    virtual std::optional<ResolvedReference> find_reference(std::string_view name_utf8,
                                                            bool is_assignment_lhs,
                                                            bool speculative,
                                                            std::string& out_error) = 0;

    virtual std::optional<ResolvedMember> find_member(uint32_t owner_type,
                                                      std::string_view member_utf8,
                                                      bool is_assignment_lhs,
                                                      bool speculative,
                                                      std::string& out_error) = 0;

    virtual std::optional<ResolvedCall> find_member_call(uint32_t owner_type,
                                                         std::string_view method_utf8,
                                                         std::string& out_error) = 0;

    virtual std::optional<ResolvedConstant> resolve_constant(std::string_view name_utf8,
                                                             std::string& out_error) = 0;

    virtual std::optional<uint32_t> resolve_subprogram_address(std::string_view name_utf8,
                                                               std::string& out_error) = 0;

    // 按核心库 SyntaxKey (m_wReserved) 查找命令；EasyclStatementCompileEnv 覆盖此方法严格查 libraries[0]
    virtual std::optional<ResolvedCall> resolve_syntax_call(uint16_t syntax_key,
                                                            std::string& out_error);

    virtual std::optional<ResolvedCall> resolve_json_ctor(bool is_array,
                                                          std::string& out_error);

    virtual std::optional<ResolvedCall> find_owner_call(uint32_t owner_type,
                                                        std::string_view method_utf8,
                                                        std::string& out_error);

    virtual std::optional<uint32_t> declare_catch_local(std::string_view var_name_utf8,
                                                        std::string& out_error);

    [[nodiscard]] virtual uint32_t current_handler_return_type() const;
    [[nodiscard]] virtual std::string describe_type(uint32_t type_id, bool is_array) const;
    virtual void take_env_warnings(std::vector<StatementWarning>& out_warnings);
};

// 4. Compilation Options, Control-Flow Stack & Result Structures

struct StatementCompileOptions {
    eobjparse::text::Charset target_charset = eobjparse::text::Charset::Utf8;

    // Statement header flags preserved for isolated saved statements (`compile_statement_record`).
    uint16_t preserved_flags = 0u;
    uint16_t flags_preserve_mask = 0x8784u;

    // Lexer & syntax compatibility knobs
    bool legacy_compat = true;
    bool allow_slash_comments = true;
    bool allow_prefix_not = false;
    bool allow_json_literals = true;
    bool allow_chained_assignment = true;
    bool allow_bare_member_call = true;
    bool trim_comment_trailing = true;

    // Emission & validation knobs
    bool check_arity_overflow = true;
    bool check_missing_required_args = false;
    bool flatten_vararg_ops = true;
    bool validate_json_value_types = false;
    bool enforce_modern_keywords = false;     // Reject `异步`/`等待` in expressions and assignment LHS
    bool enforce_flow_rules = false;          // Enforce `@可错误`, `.并发` race/byref/jump, `.出错` readonly var, loop jumps
    bool handler_is_fallible = false;         // True when enclosing handler is marked `@可错误, 真`
    bool allow_empty_control_args = false;    // For live IDE validation while typing `.如果 ()`
    bool strict_array_literal_elements = false;

    // Line number stored in pushed ControlFrame::open_line (`compile_statement_line`).
    int32_t line_no = 0;

    // Optional raw-byte passthrough overrides for non-UTF8 legacy archives whose string literals
    // or trailing comment must keep exact original codepage bytes without UTF-8 round-trip loss.
    const std::vector<std::string>* raw_text_literals = nullptr;
    const std::string*              raw_comment = nullptr;
};

struct ControlFrame {
    enum class Kind : uint8_t {
        If = 0,
        IfTrue,
        Switch,
        Loop,
        Try,
        Concurrent,
    };

    Kind                            kind = Kind::If;
    int32_t                         open_line = 0;
    bool                            seen_else_or_default = false;
    uint32_t                        expected_tail_cmd = 0;
    uint16_t                        expected_tail_syntax_key = 0;
    std::string                     catch_var_name;
    uint32_t                        catch_var_id = 0;
    bool                            has_timeout = false;
    std::unordered_set<std::string> concurrent_written_vars;
};

struct PendingRowInfo {
    size_t   start = 0;
    uint8_t  tag = 0x6Au;
    uint32_t command_id = 0u;
};

struct StatementCompileResult {
    bool                          ok = false;
    eobjparse::bytes              record;            // Populated by `compile_statement_record`
    uint8_t                       statement_tag = 0x6Au;
    uint16_t                      library_slot = eobjparse::program::CallLibrary::kPendingText;
    uint32_t                      command_id = 0u;
    uint16_t                      syntax_key = 0u;
    int                           error_code = 0;
    std::string                   error_message;
    std::string                   failing_symbol;
    size_t                        error_column = 0;  // 1-based UTF-8 byte column
    PendingRowInfo                pending_row;       // Populated by `compile_statement_line`
    std::vector<StatementWarning> warnings;
};

struct ExpressionCompileResult {
    bool                          ok = false;
    eobjparse::bytes              tokens;
    uint32_t                      type = 0u;
    bool                          is_array = false;
    uint8_t                       array_dims = 0u;
    int                           error_code = 0;
    std::string                   error_message;
    std::string                   failing_symbol;
    size_t                        error_column = 0;  // 1-based UTF-8 byte column
    std::vector<StatementWarning> warnings;
};

// 5. Public Compiler Entry Points

// Compile ONE isolated saved/pending statement row (used by `easycl` `saved_statement.cpp`).
// Produces a complete statement record in `result.record` starting with the derived
// statement tag (`0x6A`..`0x71`) and ending with `0x01`, preserving `opts.preserved_flags`
// masked by `opts.flags_preserve_mask`.
[[nodiscard]] StatementCompileResult compile_statement_record(
    StatementCompileEnv& env,
    std::string_view source_utf8,
    const StatementCompileOptions& opts = {});

// Convenience alias matching `(source_utf8, flags, env, opts)` call sites.
[[nodiscard]] inline StatementCompileResult compile_statement(
    std::string_view source_utf8,
    uint16_t flags,
    StatementCompileEnv& env,
    StatementCompileOptions opts = {}) {
    opts.preserved_flags = flags;
    return compile_statement_record(env, source_utf8, opts);
}

// Compile ONE source line in a multi-line handler body with block-structure tracking
// (used by EasyLens IDE `commit_assembly_source` and `validate_live_statement`).
// When `block_stack == nullptr`, runs in stateless single-line validation mode
// (e.g. `validate_live_statement`) without enforcing enclosing block open/close pairs.
[[nodiscard]] StatementCompileResult compile_statement_line(
    StatementCompileEnv& env,
    std::string_view source_utf8,
    std::vector<ControlFrame>* block_stack,
    eobjparse::bytes& out_stream,
    const StatementCompileOptions& opts = {});

[[nodiscard]] StatementCompileResult compile_statement_line(
    StatementCompileEnv& env,
    std::string_view source_utf8,
    std::vector<ControlFrame>* block_stack,
    std::vector<uint8_t>& out_stream,
    const StatementCompileOptions& opts = {});

// Compile a single UTF-8 expression into binary `eobjparse` operand tokens.
[[nodiscard]] ExpressionCompileResult compile_expression_tokens(
    StatementCompileEnv& env,
    std::string_view expr_utf8,
    const StatementCompileOptions& opts = {},
    bool prefer_json_brace = false);

} // namespace easy_lang
