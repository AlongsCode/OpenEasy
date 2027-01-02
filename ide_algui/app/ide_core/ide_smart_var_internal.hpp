#pragma once

#include "ide_smart_var.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core::smart_var_detail {

bool is_non_concrete_type_name(std::string_view tn) noexcept;
bool is_epl_keyword(std::string_view w) noexcept;

struct InferredType {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
    std::string reason;

    bool valid() const noexcept { return !is_non_concrete_type_name(type_name); }
};

struct ParamSig {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
};

struct CallableSig {
    std::string           display_name;
    std::string           return_type;
    uint32_t              return_type_id = 0u;
    bool                  return_array = false;
    std::vector<ParamSig> params;
    bool                  variadic = false;
};

struct VarBinding {
    std::string type_name;
    uint32_t    type_id = 0u;
    bool        is_array = false;
};

struct StructDef {
    std::unordered_map<std::string, VarBinding> members;
};

struct SmartVarContext {
    const eobjparse::Project* project = nullptr;
    const SdkMetadataIndex*   sdk = nullptr;
    std::string               enclosing_sub_name;
    std::string               enclosing_sub_return_type;

    std::unordered_set<std::string>                                               defined_symbols;
    std::unordered_map<std::string, VarBinding>                                   vars;
    std::unordered_map<std::string, CallableSig>                                  callables;
    std::unordered_map<std::string, StructDef>                                    structs;
    std::unordered_map<std::string, std::string>                                  const_types;
    std::unordered_map<std::string, std::unordered_map<std::string, VarBinding>>  form_units;
    std::unordered_map<std::string, std::unordered_map<std::string, CallableSig>> class_methods;

    bool is_defined(std::string_view name) const;
    uint32_t resolve_type_id_by_name(std::string_view type_name) const;
    InferredType lookup_member_type(const InferredType& base, std::string_view member_name) const;
    void fill_callable_from_sdk_cmd(const SdkCommandMeta& cmd,
                                    std::string_view fallback_name,
                                    CallableSig& out) const;
    bool lookup_callable(std::string_view name, CallableSig& out) const;
    bool lookup_method(const InferredType& owner, std::string_view method_name, CallableSig& out) const;
    std::string lookup_const_type(std::string_view name) const;
};

SmartVarContext build_smart_var_context(const SmartVarRequest& req);

enum class TokKind : uint8_t {
    Eof = 0,
    Ident,
    StringLit,
    IntLit,
    FloatLit,
    BoolLit,
    DateTimeLit,
    ConstRef,     // #常量 (text without '#')
    SubPtrRef,    // &子程序 (text without '&')
    LParen,       // ( / （
    RParen,       // ) / ）
    LBracket,     // [ / ［ / 【
    RBracket,     // ] / ］ / 】
    LBrace,       // { / ｛
    RBrace,       // } / ｝
    Comma,        // , / ，
    Dot,          // . / ．
    Eq,           // ＝ / = / ==
    Cmp,          // ≠ / != / <> / ＞ / > / ＜ / < / ≥ / >= / ≤ / <= / ≈ / ?=
    Plus,         // ＋ / +
    Minus,        // － / -
    Mul,          // × / * / ÷ / / / ＼ / \ / ％ / %
    And,          // 且
    Or,           // 或
    Not,          // 非
};

struct Token {
    TokKind     kind = TokKind::Eof;
    std::string text;
};

enum class ExprKind : uint8_t {
    Empty = 0,
    Ident,
    StringLit,
    IntLit,
    FloatLit,
    BoolLit,
    DateTimeLit,
    BinLit,       // { a, b, ... }
    ConstRef,
    SubPtrRef,
    Member,       // base.name
    Index,        // base[idx...]
    Call,         // callee(args...) — callee may be Ident or Member
    Unary,        // -x / +x / 非 x
    Binary,       // lhs op rhs (Eq/Cmp/Plus/Minus/Mul/And/Or)
    Assign,       // top-level lhs ＝ rhs
};

struct Expr {
    ExprKind                           kind = ExprKind::Empty;
    std::string                        text;   // identifier / member name / operator / const name
    std::unique_ptr<Expr>              left;   // base / lhs / callee / unary operand
    std::unique_ptr<Expr>              right;  // rhs
    std::vector<std::unique_ptr<Expr>> args;   // call args / index subscripts / bin-lit items
};

std::vector<Token> lex_smart_var_statement(std::string_view s);
std::unique_ptr<Expr> parse_smart_var_statement(const std::vector<Token>& toks);

} // namespace easycore_ide::core::smart_var_detail
