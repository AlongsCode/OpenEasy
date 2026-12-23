#pragma once

// lib.meta.json v2 JSONC 解析与序列化。

#include <easy_libmeta/meta_model.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace easy_libmeta {

// Parses an EDK v2 `lib.meta.json` document (accepting JSONC comments,
// trailing commas, and optional UTF-8 BOM). Strictly validates schema_version==2
// and dense 0-based array index invariants.
[[nodiscard]] bool parse_library_meta_json(
    std::string_view jsonc_utf8,
    LibraryMeta& out,
    std::string* err = nullptr);

// Serializes a `LibraryMeta` document to canonical UTF-8 JSON matching
// `edk::meta::export_library_meta_json`, plus optional `arch_overrides`
// and `ideContributes`.
[[nodiscard]] std::string write_library_meta_json(
    const LibraryMeta& meta,
    bool pretty = true);

// Loads and parses a `*.meta.json` / `lib.meta.json` file from disk.
[[nodiscard]] bool load_library_meta_file(
    const std::filesystem::path& path,
    LibraryMeta& out,
    std::string* err = nullptr);

// Writes a `LibraryMeta` document to disk as UTF-8 JSON.
[[nodiscard]] bool save_library_meta_file(
    const std::filesystem::path& path,
    const LibraryMeta& meta,
    bool pretty = true,
    std::string* err = nullptr);

} // namespace easy_libmeta
