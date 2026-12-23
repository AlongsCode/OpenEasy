#pragma once

#include "easyc/diagnostic.hpp"
#include "easyc/types.hpp"
#include <edk/bytes.hpp>
#include <expected>
#include <string_view>
#include <vector>

namespace easyc::program {

// 表 C 与局部变量集合共用同一记录格式。名称、数组维度和说明随记录体按值保留。
struct DeclarationRow {
    u32 id = 0;
    edk::bytes body;
    void SetType(u32 type);
};

[[nodiscard]] std::expected<std::vector<DeclarationRow>, Diagnostic> ReadDeclarations(
    edk::bytes::view blob, std::size_t count, std::string_view what);
[[nodiscard]] edk::bytes BuildDeclarationBlob(const std::vector<DeclarationRow>& rows);

}  // namespace easyc::program
