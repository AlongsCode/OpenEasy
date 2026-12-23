#pragma once

// 解码子程序的语句流，并按需应用模块合并后的 IdMap 重映射表。

#include <expected>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/util/text.hpp"

namespace easyc::program {

[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeHandlerStatements(
    const Handler& handler, text::Charset charset, const IdMap* idMap = nullptr);

// 发射需要保留块结束标记，并拒绝无法完整解码的输入。
[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeHandlerForEmission(
    const Handler& handler, text::Charset charset, const IdMap* idMap = nullptr);

[[nodiscard]] LineStatements DecodeHandlerStatementsByLine(
    const Handler& handler, text::Charset charset, const IdMap* idMap = nullptr);

}  // namespace easyc::program
