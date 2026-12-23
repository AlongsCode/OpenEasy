#pragma once

// EasyLibView .ec Module Inspector Core — Pure Static Archive Parser
// Parses any .ec (or .e) module archive via `eobjparse::LoadProjectFile`
// without executing a single instruction of untrusted code. Supports both
// plaintext and WTLE-protected .ec modules, resolves types against the
// module's own classes/structs and installed `bin/libs/` metadata catalog,
// and produces rich structured data + exportable JSON summary.

#include <easy_libmeta/meta_catalog.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace libview {

struct EcParam {
    std::string name;
    std::string type_name;
    int32_t     target_type_index = -1; // index into LoadedEcModule::types_and_classes, or -1
    bool        by_ref   = false;
    bool        optional = false;
    bool        is_array = false;
    std::string array_dims;
    std::string remark;
};

struct EcSubroutine {
    int32_t              index = 0;
    uint32_t             id = 0;
    std::string          name;
    std::string          assembly_name;
    bool                 is_class_method = false;
    bool                 is_window_event = false;
    bool                 is_public = false;
    std::string          return_type;
    int32_t              return_type_index = -1;
    std::string          signature;
    std::string          remark;
    std::vector<EcParam> args;
    int32_t              local_count = 0;
    int32_t              statement_count = 0;
};

struct EcMemberField {
    std::string name;
    std::string type_name;
    int32_t     target_type_index = -1; // index into LoadedEcModule::types_and_classes, or -1
    bool        by_ref = false;
    std::string array_dims;
    std::string remark;
};

struct EcTypeOrClass {
    enum class Kind : uint8_t {
        Class = 0,
        DataType = 1,
        Form = 2,
    };
    int32_t                    index = 0;
    uint32_t                   id = 0;
    Kind                       kind = Kind::Class;
    std::string                name;
    std::string                base_name;
    int32_t                    base_type_index = -1;
    bool                       is_public = false;
    bool                       name_stripped = false; // true when .ec compiler stripped private name
    std::string                remark;
    std::vector<EcMemberField> members;
    std::vector<int32_t>       method_indices; // indices into LoadedEcModule::subroutines
    int32_t                    unit_count = 0; // for Form
    int32_t                    menu_count = 0; // for Form
};

struct EcConstantItem {
    enum class Kind : uint8_t {
        Constant = 0,
        Global = 1,
        DllCommand = 2,
        Picture = 3,
        Sound = 4,
    };
    int32_t              index = 0;
    Kind                 kind = Kind::Constant;
    std::string          name;
    std::string          type_label;   // e.g. "数值" / "文本" / "文本型" / DLL return type
    int32_t              type_index = -1;
    std::string          value_or_sig; // Constant value, global dims, or DLL signature
    std::string          dll_library;
    std::string          dll_api;
    std::vector<EcParam> dll_args;
    uint64_t             byte_size = 0;
    bool                 is_public = false;
    std::string          remark;
};

struct EcRequiredLib {
    std::string           file_stem;
    std::string           display_name;
    std::string           guid;
    std::string           version_str;
    uint32_t              min_cmds = 0;
    uint32_t              min_types = 0;
    uint32_t              min_consts = 0;
    bool                  installed = false;
    std::filesystem::path installed_pkg_dir;
};

struct EcSectionInfo {
    uint32_t    id = 0;
    std::string name;
    uint32_t    important = 0;
    uint64_t    bytes = 0;
};

struct LoadedEcModule {
    std::filesystem::path opened_path;
    std::string           file_stem;
    std::string           name;
    std::string           version_str;
    std::string           author;
    std::string           description;
    std::string           copyright;
    std::string           homepage;
    std::string           email;
    std::string           charset_name;
    std::string           file_type_name;
    std::string           target_name;
    bool                  protected_module = false;
    bool                  was_encrypted = false;
    std::string           password_hint;
    uint64_t              file_bytes = 0;
    std::string           sha256_hex;
    double                load_ms = 0.0;

    std::vector<EcSubroutine>   subroutines;
    std::vector<EcTypeOrClass>  types_and_classes;
    std::vector<EcConstantItem> consts_and_dlls;
    std::vector<EcRequiredLib>  required_libs;
    std::vector<EcSectionInfo>  sections;
    std::vector<std::string>    nested_modules;
    std::string                 summary_json;

    // Precomputed summary metrics
    int public_sub_count = 0;
    int total_sub_count = 0;
    int public_class_count = 0;
    int public_datatype_count = 0;
    int form_count = 0;
    int public_const_count = 0;
    int public_global_count = 0;
    int public_dll_count = 0;
    int resource_count = 0;
    int installed_lib_count = 0;
};

[[nodiscard]] bool load_ec_module_file(const std::filesystem::path& path,
                                       const std::filesystem::path& libs_root,
                                       LoadedEcModule& out,
                                       std::string& out_error);

[[nodiscard]] std::string format_ec_cli_dump(const LoadedEcModule& mod);

} // namespace libview
