// 委托共享前端 eobjparse/src/program/statement.cpp 实现语句流解码、块树构造与注释过滤。
#include "easyc/program/statement.hpp"

#include <span>

namespace easyc::program {

namespace {

std::span<const u8> ToSpan(edk::bytes::view view) noexcept {
    return {view.data(), view.size()};
}

eobjparse::text::Charset ToEobjCharset(text::Charset cs) noexcept {
    return static_cast<eobjparse::text::Charset>(static_cast<u32>(cs));
}

Diagnostic ConvertError(const eobjparse::Diagnostic& diag) {
    return MakeError(diag.code, diag.message);
}

} // namespace

u32 EncodedRecordSize(edk::bytes::view stream, std::size_t at) {
    return eobjparse::program::EncodedRecordSize(ToSpan(stream), at);
}

void RemoveCommentedStatements(std::vector<Statement>& statements, edk::bytes::view stream) {
    eobjparse::program::RemoveCommentedStatements(statements, ToSpan(stream));
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatements(edk::bytes::view stream,
                                                                   text::Charset charset) {
    auto res = eobjparse::program::DecodeStatements(ToSpan(stream), ToEobjCharset(charset));
    if (!res)
        return std::unexpected(ConvertError(res.error()));
    return std::move(*res);
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatementStream(edk::bytes::view stream,
                                                                        text::Charset charset) {
    auto res = eobjparse::program::DecodeStatementStream(ToSpan(stream), ToEobjCharset(charset));
    if (!res)
        return std::unexpected(ConvertError(res.error()));
    return std::move(*res);
}

LineStatements DecodeStatementsByLine(edk::bytes::view stream, const std::vector<u32>& offsets,
                                      text::Charset charset) {
    auto res =
        eobjparse::program::DecodeStatementsByLine(ToSpan(stream), offsets, ToEobjCharset(charset));
    LineStatements out;
    out.statements = std::move(res.statements);
    out.failures.reserve(res.failures.size());
    for (const auto& diag : res.failures)
        out.failures.push_back(ConvertError(diag));
    return out;
}

std::vector<Node> BuildTree(const std::vector<Statement>& statements) {
    return eobjparse::program::BuildStatementTree(statements);
}

} // namespace easyc::program
