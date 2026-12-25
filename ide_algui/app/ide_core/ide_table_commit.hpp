#pragma once

#include "ide_code_compiler.hpp"
#include "eobjparse/project.hpp"

#include <string_view>

namespace easycore_ide::core {

// 提交“图片与声音资源”代码表（.图片资源 / .声音资源 / .图片 / .声音 / .资源）的增删改名/公开/备注写回，
// 保留既有二进制载荷与原始 0x28/0x38 ID 不变。
bool commit_resources_source(eobjparse::Project& proj,
                             std::string_view source_utf8,
                             CodeCommitResult& out_result);

} // namespace easycore_ide::core
