#pragma once

#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/types.hpp"
#include <edk/bytes.hpp>

namespace easyc::semantics {

struct CompileEvalContext {
    const program::Handler* handler = nullptr;
    const program::Assembly* assembly = nullptr;
    const projection::Input* input = nullptr;
    std::string_view label = {};
    bool evaluateMacros = false;
};

struct Constant {
    enum class Kind { Empty, Number, Text } kind = Kind::Empty;
    double number = 0.0;
    std::string text;
};

[[nodiscard]] u32 TruncateToInt32(double value);

// Encode UTF-8 string into UTF-16LE (wide=true) or raw bytes (wide=false), with optional NUL terminator.
[[nodiscard]] edk::bytes EncodeUnicodeTextBytes(std::string_view utf8, bool wide, bool terminated);

// Case-insensitive lookup in active compile-condition macro list.
[[nodiscard]] bool HasActiveCompileMacro(const projection::Input* input, std::string_view name);

// Compile-time constant folder (literals, project/library constants, arithmetic, hex/bin, unicode length, etc.).
[[nodiscard]] std::expected<Constant, Diagnostic> FoldConstant(
    const program::Argument& argument, const std::string& label, u32 depth = 0,
    const projection::Input* input = nullptr);

// Compile-time boolean predicate folder (IsDebugVersion, HasConditionalMacro, constant comparisons/logic).
[[nodiscard]] std::optional<bool> FoldReleasePredicate(
    const program::Argument& condition, const std::string& label,
    const projection::Input* input, unsigned depth = 0);

[[nodiscard]] std::optional<bool> ReleaseBranchCondition(
    const program::Statement& statement, const std::string& label, const projection::Input* input);

[[nodiscard]] std::optional<i32> FoldInt32(
    const program::Argument& argument, const std::string& label, const projection::Input* input);

[[nodiscard]] std::optional<i32> FoldIntegerResult(
    const program::Argument& argument, const std::string& label, const projection::Input* input);

// Expand expressions without changing the statement list or pruning branches.
using FoldedCallCheck = std::function<void(const program::Argument&)>;
void ExpandCompileTimeExpressions(program::Statement& statement, const CompileEvalContext& context,
                                  const FoldedCallCheck& beforeRewrite = {});
bool AppendConstantBytes(const program::Argument& literal, edk::bytes& payload,
                         const projection::Input* input, unsigned depth = 0);

std::vector<u32> InactiveConditionalCalls(const program::Handler& handler, text::Charset charset,
                                          const CompileEvalContext& context);

// Unified pre-lowering compile-time pass:
// 1. Bottom-up AST folding of compile-time keywords into literal Arguments:
//    GetProgramName(1..6), Hexadecimal, Binary, IsDebugVersion, HasConditionalMacro,
//    UnicodeTextLength, CloneConstData.
// 2. Dead-branch & release-only elimination (SelectReleaseStatements).
[[nodiscard]] std::optional<Diagnostic> PreprocessHandlerStatements(
    std::vector<program::Statement>& statements, const CompileEvalContext& context);

}  // namespace easyc::semantics
