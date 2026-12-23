#pragma once

#include "ide_code_compiler.hpp"

#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <easy_libmeta/meta_model.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

// Encodes an easy_libmeta::TypedDefault into the binary default-argument token
// format consumed by ide_code_compiler (0x17 number / 0x18 bool / 0x1A text).
[[nodiscard]] std::vector<uint8_t> encode_typed_default_token(
    const easy_libmeta::TypedDefault& def,
    eobjparse::text::Charset project_cs);

// 将离线 lib.meta.json v2 元数据注入 SdkMetadataIndex（不加载原生二进制）
void inject_library_meta_into_sdk(
    SdkMetadataIndex& sdk,
    uint16_t slot,
    const easy_libmeta::LibraryMeta& meta,
    eobjparse::text::Charset project_cs = eobjparse::text::Charset::Utf8,
    std::string_view arch = "x64",
    const std::string& file_path_utf8 = {});

// 从磁盘解析 *.meta.json 并注入 sdk
[[nodiscard]] bool load_library_meta_into_sdk(
    SdkMetadataIndex& sdk,
    uint16_t slot,
    const std::filesystem::path& meta_json_path,
    eobjparse::text::Charset project_cs = eobjparse::text::Charset::Utf8,
    std::string_view arch = "x64",
    std::string* out_err = nullptr);

} // namespace easycore_ide::core
