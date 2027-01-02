#pragma once

// 语句级语义检查内部共享声明。
// 仅限 easycl/src/semantics/checker_stmts.cpp 与 checker_stmt_text.cpp 包含，不对外暴露。

#include <string>

#include "checker_internal.hpp"

namespace easyc::semantics::detail {

// 仅对归档中 flags & 0x40 的保存文本行重做预处理与词法/符号检查；若产生诊断返回 true。
bool CheckSavedStatementText(const Statement& statement,
                             const Scope& scope,
                             const ProgramModel& model,
                             const eobjparse::sections::ProgramResource* resource,
                             text::Charset charset,
                             const LibraryNameLookup& findLibraryName,
                             const LibraryCommandLookup& findLibraryCommand,
                             const std::string& where,
                             CheckResult& result);

}  // namespace easyc::semantics::detail
