#pragma once

#include "ez_export.hpp"
#include "eobjparse/universal_controls.hpp"

#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace migrate::ez_detail {

std::string ascii_lower(std::string_view s);
std::string_view trim_sv(std::string_view s) noexcept;
std::string normalize_slashes(std::string_view path);
std::string sanitize_stem(std::string_view raw, std::string_view fallback);
std::string strip_window_assembly_prefix(std::string_view name);
void mut_obj_set_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val);

struct EmittedFile {
    std::string rel_path;
    std::vector<u8> bytes;
};

struct ExportCollector {
    std::string src_dir = "src";
    std::string forms_dir = "forms";
    std::string assets_dir = "assets";
    std::unordered_set<std::string> used_paths_ci;
    std::vector<EmittedFile> files;
    std::vector<std::string> ui_files;
    std::vector<std::string> sidecar_blobs;
    std::vector<std::string> assets;

    bool is_taken(std::string_view rel_path) const;
    std::string reserve_path(std::string_view dir, std::string_view raw_stem,
                             std::string_view fallback_stem, std::string_view suffix);
    std::string reserve_form_pair_stem(std::string_view raw_stem, std::string_view fallback_stem, bool with_win);
    void add_text(std::string rel_path, std::string_view text);
    void add_bytes(std::string rel_path, std::span<const u8> data);
};

Result export_algui_form_ui(const Project& project,
                            const sec::Form& form,
                            const eobjparse::universal::Window& udesc,
                            std::string_view form_stem,
                            std::string_view paired_asm_name,
                            ExportCollector& collector,
                            Report* report);

Result export_win32_form_ui(const Project& project,
                            const sec::Form& form,
                            const core::SdkMetadataIndex* sdk,
                            std::string_view form_stem,
                            std::string_view paired_asm_name,
                            ExportCollector& collector);

std::string format_constants_with_assets(const Project& project,
                                         const std::unordered_set<u32>& consumed_ids,
                                         ExportCollector& collector);

} // namespace migrate::ez_detail
