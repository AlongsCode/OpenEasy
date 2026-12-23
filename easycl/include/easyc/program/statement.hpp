#pragma once

// 复用共享前端 eobjparse/program/statement.hpp 的语句流 AST、块配对与 3 张引用表模型，
// 并保留使用 edk::bytes::view / easyc::Diagnostic 的轻量适配函数以兼容编译器既有代码。

#include <expected>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/program.hpp"
#include "easyc/types.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/statement.hpp"
#include <edk/bytes.hpp>

namespace easyc::program {

using eobjparse::program::CallPrefix;
using eobjparse::program::Argument;
using eobjparse::program::Statement;
using Node = eobjparse::program::StatementNode;
using eobjparse::program::IsBlockOpen;

using eobjparse::program::BlockKindName;
using eobjparse::program::CallReferenceKind;
using eobjparse::program::CallReference;
using eobjparse::program::VariableReferenceKind;
using eobjparse::program::VariableReference;
using eobjparse::program::ConstantReference;
using eobjparse::program::HandlerReferences;

struct LineStatements {
    std::vector<Statement> statements;
    std::vector<Diagnostic> failures;
};

[[nodiscard]] LineStatements DecodeStatementsByLine(edk::bytes::view stream,
                                                    const std::vector<u32>& offsets,
                                                    text::Charset charset);

[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatements(
    edk::bytes::view stream, text::Charset charset);

[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatementStream(
    edk::bytes::view stream, text::Charset charset);

using eobjparse::sections::HandlerCode;
// 单条编码记录的字节大小（不含计数注释尾部紧跟的折叠代码块）。
[[nodiscard]] u32 EncodedRecordSize(edk::bytes::view stream, std::size_t at);
// 根据 code.statements 重新生成全部 5 张 IDE 索引/引用表。
[[nodiscard]] bool ReindexHandlerCode(HandlerCode& code);

[[nodiscard]] std::vector<Node> BuildTree(const std::vector<Statement>& statements);

void RemoveCommentedStatements(std::vector<Statement>& statements, edk::bytes::view stream);

} // namespace easyc::program
