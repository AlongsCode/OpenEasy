#pragma once

// 语句编译环境与实时单行校验子模块内部共享头（供 ide_statement_env*.cpp 共用）

#include "ide_code_compiler_internal.hpp"
#include "ide_universal_symbols.hpp"
#include "ide_window_types.hpp"

#include "easy_lang/call_resolver.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/text.hpp"

#include <string>
#include <string_view>

namespace easycore_ide::core::stmt_env_detail {

// 将单行语句编译错误信息映射为编辑器实时波浪线诊断码（E1001..E1004）
std::string classify_live_statement_error_code(std::string_view msg);

// 判断剥离可选前导 '.' 后的行体是否为纯块闭合/分隔或条件编译指令行
bool is_pure_control_or_cond_directive(std::string_view body, bool is_inside_concurrent) noexcept;

} // namespace easycore_ide::core::stmt_env_detail
