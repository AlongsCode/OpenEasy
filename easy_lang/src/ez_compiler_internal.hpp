#pragma once

// Internal shared declarations for the split ez_compiler translation units.

#include "easy_lang/decl_line.hpp"
#include "easy_lang/ez_compiler.hpp"

#include "edk/ids.hpp"

#include <yyjson.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easy_lang::ez_detail {

inline constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

// ----------------------------------------------------------------------------
// Shared String, File, Library & JSON Utilities (Defined in ez_compiler.cpp)
// ----------------------------------------------------------------------------

std::string_view strip_bom(std::string_view s) noexcept;
std::string to_lower_ascii(std::string_view s);
bool is_valid_utf8_text(std::string_view s) noexcept;
std::string_view trim_sv(std::string_view s) noexcept;
std::string trim_str(std::string_view s);
std::string_view strip_embedded_nul_prefix(std::string_view s) noexcept;
std::string strip_all_nuls(std::string_view s);

bool read_text_file(const std::filesystem::path& path, std::string& out, std::string* error);
bool read_binary_file(const std::filesystem::path& path, eobjparse::bytes& out, std::string* error);
bool write_bytes_file(const std::filesystem::path& path,
                      const void* data,
                      size_t size,
                      std::string* error);
bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error);

std::string sanitize_filename_component(std::string_view raw, std::string_view fallback);
std::string strip_window_assembly_prefix(std::string_view asm_name);
bool parse_version_string(std::string_view s, EzVersion& out) noexcept;
std::string strip_lib_stem(std::string_view raw);
bool same_guid(std::string_view a, std::string_view b) noexcept;
bool is_core_library_ref(const eobjparse::sections::LibraryDescriptor& lib) noexcept;

std::string serialize_mut_doc(yyjson_mut_doc* doc, bool pretty);
std::string get_json_str(yyjson_val* obj, const char* key, std::string_view def = {});
int32_t get_json_i32(yyjson_val* obj, const char* key, int32_t def = 0) noexcept;
bool get_json_bool(yyjson_val* obj, const char* key, bool def = false) noexcept;
void add_str_field(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val);

// ----------------------------------------------------------------------------
// Source Line Helpers (Defined in ez_decl_parser.cpp)
// ----------------------------------------------------------------------------

struct LineInfo {
    uint32_t line_no = 1;
    uint32_t first_col = 1;
    std::string_view trimmed;
};

std::vector<LineInfo> split_source_lines(std::string_view content);
bool is_comment_line(std::string_view trimmed) noexcept;

// ----------------------------------------------------------------------------
// Shared Project Load Context
// ----------------------------------------------------------------------------

struct EzLoadContext {
    EzCompileLoadResult& out;
    const EzCompileLoadOptions& opts;
    std::filesystem::path root_dir;

    std::vector<EzSourceInput> sources;
    std::vector<EzUiInput> ui_inputs;

    uint32_t next_seq = 1u;

    std::unordered_map<std::string, size_t> form_index_by_name;
    std::unordered_map<std::string, size_t> form_index_by_stem_lower;
    std::unordered_map<std::string, size_t> form_index_by_asm;

    std::unordered_map<size_t, std::vector<LineInfo>> cached_lines;
    std::vector<std::string> src_norm_paths;
    std::vector<size_t> ordered_src;

    std::unordered_map<std::string, uint32_t> user_type_ids;
    std::unordered_map<std::string, uint32_t> class_ids;

    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_asm;
    std::unordered_map<size_t, size_t> file_implicit_asm;
    std::unordered_map<size_t, std::vector<std::pair<size_t, uint32_t>>> file_assemblies; // sidx -> [(asm_idx, header_line)]
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_handler;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dt;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_global;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dll;
    std::vector<std::string> handler_pkg_names;

    uint32_t alloc_id(uint32_t high_prefix) noexcept {
        return (high_prefix & edk::ids::kHighByteMask) | (next_seq++ & edk::ids::kLow24Mask);
    }

    uint32_t resolve_ext_type(std::string_view type_name) const {
        if (!opts.resolve_external_type) return 0u;
        return opts.resolve_external_type(out.project, type_name);
    }

    // Defined in ez_project_assembler.cpp
    bool has_lib_stem(std::string_view stem) const;
    bool has_lib_guid(std::string_view guid) const;
    void finalize_and_push_lib(eobjparse::sections::LibraryDescriptor desc);
    void sync_lib_reqs();
    void pair_window_assembly_with_form(eobjparse::sections::Assembly& a, const std::string& rel);

    // Defined in ez_decl_parser.cpp
    uint32_t resolve_type(std::string_view type_name, const SourceLocation& loc, bool allow_empty);
};

// ----------------------------------------------------------------------------
// Pipeline Stage Entry Points
// ----------------------------------------------------------------------------

// Defined in ez_reverse_export.cpp
bool export_project_to_ez_dir_impl(const eobjparse::Project& proj,
                                   const std::filesystem::path& out_dir,
                                   const ExportEzOptions& opts,
                                   std::string* err,
                                   ExportEzResult* out_result);

// Defined in ez_project_assembler.cpp / ez_project_ui_forms.cpp
void init_project_metadata_and_libraries(EzLoadContext& ctx);
void decode_and_build_ui_forms(EzLoadContext& ctx);
void sort_and_prepare_sources(EzLoadContext& ctx);
void register_ec_module_stubs(EzLoadContext& ctx);
void finalize_assembled_project(EzLoadContext& ctx);

// Defined in ez_decl_parser.cpp / ez_decl_pass2.cpp
void run_decl_discovery_pass1(EzLoadContext& ctx);
void run_decl_resolution_pass2(EzLoadContext& ctx);

} // namespace easy_lang::ez_detail
