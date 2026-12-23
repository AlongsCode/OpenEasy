#pragma once

// 离线支持库元数据目录：扫描 *.meta.json / lib.meta.json，按 GUID/stem 索引，
// 并提供 ExtOs 平台支持判断、arch_overrides 签名解析及 Tier 1 插入模板渲染。

#include <easy_libmeta/meta_model.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easy_libmeta {

// ---- 64-bit ExtOs platform resolution (delegates to edk::platform) ----

[[nodiscard]] edk::platform::os_mask_t resolve_library_os(const LibraryMeta& lib) noexcept;

[[nodiscard]] edk::platform::ResolvedOs resolve_command_os(
    const LibraryMeta& lib,
    std::int32_t cmd_index) noexcept;

[[nodiscard]] edk::platform::ResolvedOs resolve_type_os(
    const LibraryMeta& lib,
    std::int32_t type_index) noexcept;

[[nodiscard]] edk::platform::ResolvedOs resolve_property_os(
    const LibraryMeta& lib,
    std::int32_t type_index,
    std::int32_t prop_index) noexcept;

[[nodiscard]] edk::platform::ResolvedOs resolve_event_os(
    const LibraryMeta& lib,
    std::int32_t type_index,
    std::int32_t event_index) noexcept;

[[nodiscard]] bool is_library_supported(
    const LibraryMeta& lib,
    edk::platform::ExtOs target_os) noexcept;

[[nodiscard]] bool is_command_supported(
    const LibraryMeta& lib,
    std::int32_t cmd_index,
    edk::platform::ExtOs target_os) noexcept;

[[nodiscard]] bool is_type_supported(
    const LibraryMeta& lib,
    std::int32_t type_index,
    edk::platform::ExtOs target_os) noexcept;

[[nodiscard]] bool is_property_supported(
    const LibraryMeta& lib,
    std::int32_t type_index,
    std::int32_t prop_index,
    edk::platform::ExtOs target_os) noexcept;

[[nodiscard]] bool is_event_supported(
    const LibraryMeta& lib,
    std::int32_t type_index,
    std::int32_t event_index,
    edk::platform::ExtOs target_os) noexcept;

// ---- Sparse architecture override resolution ("x64", "x86", "arm64") ----

[[nodiscard]] std::optional<ResolvedCommandSignature> resolved_command_signature(
    const LibraryMeta& lib,
    std::int32_t cmd_index,
    std::string_view arch);

[[nodiscard]] std::vector<edk::abi::data_type_t> resolved_type_element_types(
    const LibraryMeta& lib,
    std::int32_t type_index,
    std::string_view arch);

// ---- Tier 1 declarative insert template rendering ----
// Supports `{{key}}` variable substitution (falling back to field.default_value)
// and `{{#if key}}...{{else}}...{{/if}}` inline, whole-line, multi-line, and
// nested conditionals.
[[nodiscard]] std::string render_insert_template(
    const IdeInsertItem& item,
    const std::map<std::string, std::string>& values);

// ---- Offline Support Library Metadata Catalog ----

struct CatalogScanResult {
    std::size_t              loaded = 0;
    std::vector<std::string> errors;
};

class LibraryMetaCatalog {
public:
    void clear() noexcept;

    [[nodiscard]] std::size_t size() const noexcept { return libraries_.size(); }
    [[nodiscard]] bool empty() const noexcept { return libraries_.empty(); }
    [[nodiscard]] const std::vector<LibraryMeta>& libraries() const noexcept { return libraries_; }

    // Registers (or replaces by matching file_stem / canonical GUID) a parsed LibraryMeta.
    bool add_library(LibraryMeta meta, std::string* err = nullptr);

    // Loads a single `*.meta.json` / `lib.meta.json` file and registers it.
    bool load_file(const std::filesystem::path& path, std::string* err = nullptr);

    // Scans a directory (recursively by default) for `*.meta.json` / `lib.meta.json`.
    CatalogScanResult scan_directory(
        const std::filesystem::path& dir,
        bool recursive = true);

    // Looks up by GUID (case/brace/hyphen insensitive; resolves EPL 5.9 shared GUID aliases
    // via `eobjparse::library_identity` when `hint_file_stem` is supplied).
    [[nodiscard]] const LibraryMeta* find_by_guid(
        std::string_view guid,
        std::string_view hint_file_stem = {}) const noexcept;

    // Looks up by case-insensitive file_stem (strips directory and `.fne`/`.fnr` if provided).
    [[nodiscard]] const LibraryMeta* find_by_stem(std::string_view file_stem) const noexcept;

    // Convenience lookup: tries stem first, then GUID.
    [[nodiscard]] const LibraryMeta* find(std::string_view guid_or_stem) const noexcept;

    // ---- 64-bit ExtOs queries ----

    [[nodiscard]] bool is_library_supported(
        const LibraryMeta& lib,
        edk::platform::ExtOs target_os) const noexcept;
    [[nodiscard]] bool is_library_supported(
        std::string_view guid_or_stem,
        edk::platform::ExtOs target_os) const noexcept;

    [[nodiscard]] bool is_command_supported(
        const LibraryMeta& lib,
        std::int32_t cmd_index,
        edk::platform::ExtOs target_os) const noexcept;
    [[nodiscard]] bool is_command_supported(
        std::string_view guid_or_stem,
        std::int32_t cmd_index,
        edk::platform::ExtOs target_os) const noexcept;

    [[nodiscard]] bool is_type_supported(
        const LibraryMeta& lib,
        std::int32_t type_index,
        edk::platform::ExtOs target_os) const noexcept;
    [[nodiscard]] bool is_type_supported(
        std::string_view guid_or_stem,
        std::int32_t type_index,
        edk::platform::ExtOs target_os) const noexcept;

    [[nodiscard]] bool is_property_supported(
        const LibraryMeta& lib,
        std::int32_t type_index,
        std::int32_t prop_index,
        edk::platform::ExtOs target_os) const noexcept;
    [[nodiscard]] bool is_property_supported(
        std::string_view guid_or_stem,
        std::int32_t type_index,
        std::int32_t prop_index,
        edk::platform::ExtOs target_os) const noexcept;

    [[nodiscard]] bool is_event_supported(
        const LibraryMeta& lib,
        std::int32_t type_index,
        std::int32_t event_index,
        edk::platform::ExtOs target_os) const noexcept;
    [[nodiscard]] bool is_event_supported(
        std::string_view guid_or_stem,
        std::int32_t type_index,
        std::int32_t event_index,
        edk::platform::ExtOs target_os) const noexcept;

    // ---- Sparse arch_overrides resolution ----

    [[nodiscard]] std::optional<ResolvedCommandSignature> resolved_command_signature(
        const LibraryMeta& lib,
        std::int32_t cmd_index,
        std::string_view arch) const;
    [[nodiscard]] std::optional<ResolvedCommandSignature> resolved_command_signature(
        std::string_view guid_or_stem,
        std::int32_t cmd_index,
        std::string_view arch) const;

    [[nodiscard]] std::vector<edk::abi::data_type_t> resolved_type_element_types(
        const LibraryMeta& lib,
        std::int32_t type_index,
        std::string_view arch) const;
    [[nodiscard]] std::vector<edk::abi::data_type_t> resolved_type_element_types(
        std::string_view guid_or_stem,
        std::int32_t type_index,
        std::string_view arch) const;

    // ---- Aggregated IDE & attribute contributions across loaded libraries ----

    [[nodiscard]] std::vector<const IdeInsertItem*> all_insert_items() const;
    [[nodiscard]] std::vector<const IdeToolContribution*> all_tools() const;
    [[nodiscard]] std::vector<const IdeToolContribution*> all_custom_editors() const;
    [[nodiscard]] std::vector<const AttrSchemaMeta*> all_attr_schemas() const;

    // Delegates to `easy_libmeta::render_insert_template`.
    [[nodiscard]] static std::string render_insert_template(
        const IdeInsertItem& item,
        const std::map<std::string, std::string>& values) {
        return easy_libmeta::render_insert_template(item, values);
    }

private:
    std::vector<LibraryMeta>                     libraries_;
    std::unordered_map<std::string, std::size_t> by_guid_;
    std::unordered_map<std::string, std::size_t> by_stem_;

    void rebuild_indices();
};

} // namespace easy_libmeta
