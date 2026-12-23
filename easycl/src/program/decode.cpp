#include "easyc/program/decode.hpp"

#include <span>

#include "easyc/program/remap.hpp"

namespace easyc::program {

namespace {

LineStatements ChooseHandlerStatements(const Handler& handler, text::Charset charset) {
    const std::span<const u8> stream(handler.code.statements.data(), handler.code.statements.size());
    auto decoded = eobjparse::program::DecodeHandlerCode(stream, handler.code.offsets, charset);
    LineStatements chosen;
    chosen.statements = std::move(decoded.statements);
    chosen.failures.reserve(decoded.failures.size());
    for (const auto& failure : decoded.failures)
        chosen.failures.push_back(FromEobjparse(failure));
    return chosen;
}

void ApplyHandlerIdMap(const IdMap* idMap, std::vector<Statement>& statements) {
    if (!idMap)
        return;
    for (auto& statement : statements)
        ApplyIdMap(statement, *idMap);
}

}  // namespace

std::expected<std::vector<Statement>, Diagnostic> DecodeHandlerStatements(
    const Handler& handler, text::Charset charset, const IdMap* idMap) {
    LineStatements chosen = ChooseHandlerStatements(handler, charset);
    if (chosen.statements.empty() && !chosen.failures.empty())
        return std::unexpected(std::move(chosen.failures.front()));
    ApplyHandlerIdMap(idMap, chosen.statements);
    return chosen.statements;
}

std::expected<std::vector<Statement>, Diagnostic> DecodeHandlerForEmission(
    const Handler& handler, text::Charset charset, const IdMap* idMap) {
    const std::span<const u8> stream(handler.code.statements.data(), handler.code.statements.size());
    auto decoded = eobjparse::program::DecodeStatementsForEmission(stream, charset);
    if (!decoded)
        return std::unexpected(FromEobjparse(decoded.error()));
    ApplyHandlerIdMap(idMap, *decoded);
    return std::move(*decoded);
}

LineStatements DecodeHandlerStatementsByLine(
    const Handler& handler, text::Charset charset, const IdMap* idMap) {
    LineStatements chosen = ChooseHandlerStatements(handler, charset);
    ApplyHandlerIdMap(idMap, chosen.statements);
    return chosen;
}

}  // namespace easyc::program
