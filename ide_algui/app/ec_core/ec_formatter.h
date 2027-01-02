#pragma once

#include "../ide_core/ide_code_compiler.hpp"
#include <easy_lang/statement_formatter.hpp>
#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/project.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ec::core {

std::string to_lower_ascii(std::string_view sv);
std::string strip_nul(std::string_view sv);
std::string clean_field(std::string_view sv);
std::string clean_stmt_text(std::string_view sv);
std::string format_double_val(double v);
std::string format_ole_date_val(double serial);
size_t binary_payload_size(const eobjparse::sections::ResourceConstant& c) noexcept;
std::string format_constant_display(const eobjparse::sections::ResourceConstant& c);

const eobjparse::sections::DataType* find_data_type(const eobjparse::Project& proj, uint32_t id) noexcept;
const eobjparse::sections::DllCommand* find_dll_command(const eobjparse::Project& proj, uint32_t id) noexcept;
const eobjparse::sections::ResourceConstant* find_constant(const eobjparse::Project& proj, uint32_t id) noexcept;
const eobjparse::sections::Form* find_form(const eobjparse::Project& proj, uint32_t id) noexcept;

std::string array_dims_text(const eobjparse::sections::Variable& v);
void append_extended_attributes(std::string& out,
                                const eobjparse::Project& proj,
                                uint32_t target_id,
                                uint32_t owner_id,
                                std::string_view indent);
std::string type_name(const eobjparse::Project& proj, uint32_t dt,
                      const easycore_ide::core::SdkMetadataIndex* sdk = nullptr);

namespace detail {

using Arg = eobjparse::program::Argument;

struct FormatContext {
    const eobjparse::Project& proj;
    const eobjparse::sections::Assembly* cur_asm = nullptr;
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr;
    std::unordered_map<uint32_t, std::string> sym_names;
    std::unordered_map<uint32_t, uint32_t>    sym_types;
    std::unordered_map<uint32_t, std::string> local_names;
    std::unordered_map<uint32_t, uint32_t>    local_types;
    std::unordered_map<uint32_t, std::string> member_names;
    std::unordered_map<uint32_t, const eobjparse::sections::Handler*>          handlers_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::ResourceConstant*> constants_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::DllCommand*>       dlls_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::Form*>             forms_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::DataType*>         data_types_by_id;
    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*>         assemblies_by_id;
    std::unordered_set<uint32_t>                                               implicit_form_roots;
    std::unordered_set<std::string>                                            cur_asm_handler_names_low;
    std::unordered_map<std::string, std::vector<const eobjparse::sections::Handler*>> callable_handlers_by_low;
    std::unordered_set<std::string>                                            local_dll_names_low;
    std::unordered_set<std::string>                                            imported_dll_names_low;
    std::unordered_set<std::string>                                            project_const_names_low;
    uint32_t                                                                   cur_form_root_type = 0u;

    explicit FormatContext(const eobjparse::Project& p,
                           const eobjparse::sections::Assembly* asm_cur,
                           const eobjparse::sections::Handler* h_cur,
                           const easycore_ide::core::SdkMetadataIndex* sdk_meta = nullptr);

    void set_handler(const eobjparse::sections::Handler* h_cur);

    const std::string* find_sym_name(uint32_t id) const noexcept;
    uint32_t find_sym_type(uint32_t id) const noexcept;

    const eobjparse::sections::Handler* find_handler_fast(uint32_t id) const noexcept;
    const eobjparse::sections::ResourceConstant* find_constant_fast(uint32_t id) const noexcept;
    const eobjparse::sections::DllCommand* find_dll_fast(uint32_t id) const noexcept;
    const eobjparse::sections::Form* find_form_fast(uint32_t id) const noexcept;
    const eobjparse::sections::DataType* find_data_type_fast(uint32_t id) const noexcept;
    const eobjparse::sections::Assembly* find_assembly_fast(uint32_t id) const noexcept;

    bool is_implicit_form_root(uint32_t id) const;
    std::string resolve_var(uint32_t id) const;
    std::string resolve_sdk_prop_with_type(uint32_t owner_type, uint32_t id, uint32_t* out_next_type) const;
    std::string resolve_member(uint32_t owner, uint32_t id, uint32_t* out_next_type = nullptr) const;
    std::string resolve_cmd(uint16_t lib, uint32_t cmd) const;
    std::optional<size_t> find_module_index_for_id(uint32_t id) const noexcept;
    std::string module_qualifier_for_index(size_t idx) const;
    std::string library_qualifier(uint16_t lib_slot) const;
    static bool is_core_syntax_command(uint16_t lib_slot, uint32_t cmd_id, uint16_t syntax_key) noexcept;
    bool has_sdk_global_command(std::string_view name) const;
    std::string resolve_handler_display(uint32_t handler_id) const;
    std::string resolve_dll_display(uint32_t dll_id) const;
    easy_lang::ResolvedCommandDisplay resolve_sdk_command_display(
        uint16_t library_slot,
        uint32_t command_id,
        bool has_receiver) const;
    std::string resolve_library_constant_display(uint32_t encoded_id) const;

    std::string format_arg(const Arg& a) const;
    std::string format_call(uint16_t lib, uint32_t cmd, const Arg* recv,
                            const std::vector<Arg>& args) const;
};

class IdeFormatResolver final : public easy_lang::StatementFormatResolver {
public:
    explicit IdeFormatResolver(const FormatContext& ctx) noexcept : ctx_(ctx) {}

    [[nodiscard]] easy_lang::ResolvedCommandDisplay resolve_command(
        uint16_t library_slot,
        uint32_t command_id,
        bool has_receiver) const override;

    [[nodiscard]] std::string resolve_symbol(uint32_t id) const override;
    [[nodiscard]] std::string resolve_member(uint32_t owner_type, uint32_t member_id) const override;

    [[nodiscard]] easy_lang::ResolvedMemberDisplay resolve_property(
        uint32_t owner_type,
        uint32_t member_id) const override;

    [[nodiscard]] uint32_t resolve_symbol_type(uint32_t id) const override;
    [[nodiscard]] std::string resolve_constant(uint32_t const_id) const override;
    [[nodiscard]] std::string resolve_library_constant(uint32_t encoded_id) const override;
    [[nodiscard]] std::string resolve_sdk_type_element(
        uint32_t owner_type,
        uint32_t elem_id) const override;
    [[nodiscard]] std::string resolve_handler(uint32_t handler_id) const override;
    [[nodiscard]] std::string resolve_dll_command(uint32_t dll_id) const override;
    [[nodiscard]] bool is_json_command(
        uint16_t library_slot,
        uint32_t command_id,
        std::string* out_kind = nullptr) const override;
    [[nodiscard]] bool is_implicit_form_root(uint32_t id) const override;

private:
    const FormatContext& ctx_;
};

} // namespace detail

std::string format_assembly_source(
    const eobjparse::Project& proj, size_t asm_idx,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr);

std::string format_globals_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr);

std::string format_datatypes_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr);

std::string format_dll_commands_source(
    const eobjparse::Project& proj,
    const easycore_ide::core::SdkMetadataIndex* sdk = nullptr);

std::string format_constants_source(const eobjparse::Project& proj, edk::ids::ResourceKind kind);
std::string format_resources_source(const eobjparse::Project& proj);

// ---- VS 2026 风格支持库与工程信任清单（直接消费 eobjparse::Project） ----------
struct TrustRegistry {
    std::unordered_set<std::string> trusted_guids;
    std::unordered_set<std::string> trusted_project_hashes;
    std::unordered_set<std::string> trusted_binary_hashes;
    std::unordered_map<std::string, std::string> binary_hash_to_guid;

    bool is_builtin_safe(const eobjparse::sections::LibraryDescriptor& lib) const;
    bool is_library_trusted(const eobjparse::sections::LibraryDescriptor& lib) const;
    bool is_binary_trusted(const std::string& file_sha256) const;
    void trust_binary(const std::string& file_sha256, const std::string& guid = {});
    std::vector<eobjparse::sections::LibraryDescriptor> untrusted_libraries(
        const eobjparse::Project& proj) const;
    bool needs_trust_prompt(const eobjparse::Project& proj, const std::string& file_sha256) const;
    void trust_project(const eobjparse::Project& proj, const std::string& file_sha256);
};

} // namespace ec::core
