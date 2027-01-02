#pragma once

#include "migration.hpp"
#include "ec_core/ec_formatter.h"
#include "eobjparse/binary_io.hpp"

#include <expected>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace migrate::stmt_detail {

using Arg = prog::Argument;
using Token = prog::Token;
using Context = ec::core::detail::FormatContext;
using Command = core::SdkCommandMeta;
using Match = std::expected<const Command*, std::string>;

std::string ascii_lower(std::string_view s);
bool same_name_ci(std::string_view a, std::string_view b) noexcept;
std::string_view strip_nul_sv(std::string_view sv) noexcept;
std::string normalize_pure_comment_text(std::string_view first_utf8, std::string_view second_utf8);

struct CallHeader {
    size_t comment;
    size_t tokens;
};

std::expected<CallHeader, std::string> parse_call_header(std::span<const u8> raw);

// Reconnect stale module/declaration/form/control IDs recorded in savedNames
// to live declarations in the project.
struct SavedReconnect {
    static constexpr u32 kArrayFlag = 0x20000000u;

    std::unordered_map<u32, const sec::Assembly*> assemblies;
    std::unordered_map<u32, std::vector<const sec::Handler*>> assembly_handlers;
    std::unordered_map<u32, const sec::DataType*> data_types;
    std::unordered_map<u32, const sec::Handler*> handlers;
    std::unordered_map<u32, const sec::DllCommand*> dlls;
    std::unordered_map<u32, const sec::Variable*> globals;
    std::unordered_map<u32, const sec::ResourceConstant*> constants;

    std::unordered_map<std::string, u32> unique_class;
    std::unordered_map<std::string, u32> unique_datatype;
    std::unordered_map<std::string, u32> unique_dll;
    std::unordered_map<std::string, u32> unique_global;
    std::unordered_map<std::string, std::vector<const sec::Handler*>> nonclass_handlers_ci;
    std::map<std::pair<u32, std::string>, u32> constant_by_key;
    std::unordered_map<u32, u32> type_remap;

    static void index_unique(std::unordered_map<std::string, u32>& map, const std::string& name, u32 id);
    static const sec::Form* form_for_assembly(const Project& p, const sec::Assembly* a);
    static bool form_has_child(const sec::Form& form, u32 id);
    static u32 find_form_child_by_name(const sec::Form& form, std::string_view name);
    static std::string_view module_name_for_id(const Project& p, u32 id) noexcept;
    static const sec::Assembly* assembly_for_form(const Project& p, const sec::Form& form);
    static const sec::Variable* resolve_form_assembly_var(const Project& p, const sec::Form& form, u32 id);

    void rebuild_index(const Project& p);
    u32 remap_type_id(u32 encoded) const;
    void reconnect_declarations(Project& p);
    const sec::Handler* find_method(u32 owner, std::string_view name, bool& ambiguous) const;
    u32 resolve_handler_by_name(std::string_view name, u32 owner, bool explicit_receiver) const;
    std::vector<const sec::Handler*> collect_handler_candidates(std::string_view name, u32 owner,
                                                                bool explicit_receiver) const;
    std::string format_ambiguous_handler_hint(const Project& p,
                                              const std::vector<const sec::Handler*>& cands,
                                              u32 caller_assembly) const;
    u32 resolve_form_id(const Project& p, u32 id) const;
    u32 resolve_unit_in_form(const Project& p, const sec::Form* form, u32 id) const;
    u32 resolve_form_child_member(const Project& p, const sec::Form& form, u32 id) const;
    bool is_ambiguous_dll(std::string_view name) const;
    bool is_ambiguous_global(std::string_view name) const;
    bool is_ambiguous_constant(u32 id, std::string_view name) const;
    u32 resolve_handler_id(const Project& p, u32 id, u32 owner, bool explicit_receiver) const;
    u32 resolve_dll_id(const Project& p, u32 id) const;
    u32 resolve_global_by_name(std::string_view name) const;
    u32 resolve_global_id(const Project& p, u32 id) const;
    u32 resolve_constant_id(const Project& p, u32 id) const;
    u32 resolve_member_on_remapped_owner(const Project& p, u32 new_owner, u32 old_member_id) const;
};

// On-demand extension FNE metadata loader used when a statement degrades to pending text.
struct LazyExtSdk {
    const Project& project;
    const core::SdkMetadataIndex& base_sdk;
    const ExtSearchPaths* search_paths = nullptr;
    core::SdkMetadataIndex enriched_sdk;
    bool initialized = false;
    bool core_loaded = false;
    std::unique_ptr<app::EdkFneHost> host;
    std::unordered_set<u16> attempted_slots;
    std::unordered_set<u16> loaded_slots;

    void ensure_init();
    bool ensure_host();
    bool has_slot_loaded(u16 slot) const;
    std::vector<u16> resolve_slots(const std::unordered_set<u16>& slots);
    const core::SdkMetadataIndex* active_sdk() const;
};

struct Resolver {
    enum class ScopeMatch { None, Unique, Ambiguous };

    const Context& ctx;
    const Environment* target;
    const sec::Handler& handler;
    Report& report;
    const SavedReconnect& reconnect;
    LazyExtSdk* lazy_ext = nullptr;
    const sec::Assembly* current_assembly = nullptr;
    const sec::Form* current_form = nullptr;
    std::unordered_map<u32, u32> var_types;
    std::unordered_set<u32> live_var_ids;
    std::unordered_set<u32> inherited_var_ids;
    std::unordered_map<u32, const Arg*> nested_receivers;
    std::unordered_map<u32, u32> reconnected_nested;
    u32 row_offset = 0;
    u32 offset = 0;
    bool is_module = false;
    bool is_class_handler = false;
    bool complete = true;
    bool has_extension = false;
    std::unordered_set<u16> extension_slots;
    std::vector<std::string> degrade_reasons;
    std::unordered_map<u32, std::string> fallback_sym_names;
    std::unordered_map<u32, std::string> fallback_member_names;

    void reset_row_state();
    void note_extension_slot(u16 slot);
    void mark_degraded(std::string reason, u32 missing_id = 0, bool is_member = false, u32 member_owner = 0);
    void init_var_types(const sec::Assembly* asm_cur);
    void index_nested_receivers(const prog::Statement& st);
    static ScopeMatch find_unique_var(const std::vector<sec::Variable>& vars,
                                      std::string_view var_name, u32& out_id) noexcept;
    bool is_ambiguous_lexical_var(std::string_view var_name) const;
    u32 resolve_reference_id(u32 id) const;
    u32 resolve_receiver_type(const Arg& recv, int depth = 0) const;
    bool provider(u16 source_slot, u16 new_slot) const;
    bool same_type(u32 from, u32 to) const;
    bool signature(const Command& a, const Command& b) const;
    static bool belongs(const core::SdkTypeMeta& type, const Command& cmd);
    bool same_owner(const Command& a, const Command& b) const;
    bool saved_name(u32 id) const;
    bool current_member(u32 owner, u32 id) const;
    const core::SdkTypeMeta* source_type(u32 owner) const;
    Match call(u16 slot, u32 id, bool method, const Arg* receiver = nullptr, u32* resolved_id = nullptr);
    Result relocate(std::span<const u8> raw, size_t start, eobjparse::ByteWriter& out);
    Result check_argument_references(Arg& a);
    Result prepare_pending_literals(Arg& a);
};

} // namespace migrate::stmt_detail
