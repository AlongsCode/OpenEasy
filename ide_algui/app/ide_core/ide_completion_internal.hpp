#pragma once

#include "ide_completion.hpp"
#include "ide_live_source_index.hpp"
#include "ide_text_utils.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

inline LiveSymbolIndex build_live_index(const CompletionRequest& req) {
    LiveSourceParseOptions opts;
    opts.project = req.project;
    opts.assembly = req.assembly;
    opts.handler = req.handler;
    opts.live_active_sub = req.live_active_sub;
    opts.respect_compile_conditions = true;
    opts.include_unnamed_subs = false;
    return build_live_index(req.live_active_source, req.live_extra_sources, opts);
}

namespace completion_detail {

inline bool is_delim_ascii(unsigned char c) noexcept {
    return c == ' ' || c == '\t' || c == '(' || c == ')' || c == ',' ||
           c == '=' || c == '+' || c == '-' || c == '*' || c == '/' ||
           c == '\\' || c == '%' || c == '<' || c == '>' || c == '"' ||
           c == '\'' || c == '[' || c == ']' || c == '{' || c == '}' ||
           c == '!' || c == '?';
}

inline std::string fold_ident_key(std::string_view sv) {
    return to_lower_ascii(sv);
}

inline std::string format_attr_value_kind_hint(const SdkAttrSchemaMeta& schema,
                                               bool verbose_hint = false) {
    const auto vk = static_cast<edk::attrs::ValueKind>(schema.value_kind);
    if (vk == edk::attrs::ValueKind::Bool || vk == edk::attrs::ValueKind::None) {
        return "布尔: 真/假";
    }
    if (vk == edk::attrs::ValueKind::Int) {
        if (edk::attrs::HasSchemaFlag(schema.flags, edk::attrs::SchemaFlags::Positive)) {
            return verbose_hint ? "正整数 (>0)" : "正整数";
        }
        return "整数";
    }
    if (vk == edk::attrs::ValueKind::Enum && !schema.enum_options.empty()) {
        return "枚举: " + schema.enum_options;
    }
    if (vk == edk::attrs::ValueKind::RoutePath) {
        return verbose_hint ? "路由: /..." : "路由";
    }
    if (vk == edk::attrs::ValueKind::Range) {
        return verbose_hint ? "范围: 最小..最大" : "范围";
    }
    return {};
}

bool starts_with_ident_char(std::string_view sv) noexcept;
size_t find_expr_chain_start(std::string_view prefix) noexcept;
bool find_last_dot_utf8(std::string_view chain, size_t& out_pos, size_t& out_len) noexcept;

std::string describe_type(const eobjparse::Project* proj,
                          const SdkMetadataIndex* sdk,
                          uint32_t dt);
std::string resolve_sdk_lib_display_name(const SdkMetadataIndex* sdk, uint16_t slot);
std::string resolve_sdk_category_name(const SdkMetadataIndex* sdk, uint16_t slot, int16_t cat_id);

struct ChainSegment {
    std::string name;
    bool        is_call = false;
};

struct ResolvedType {
    uint32_t              type_id = 0u;
    std::string           display_name;
    const LiveStructDecl* live_struct = nullptr;
    const LiveClassDecl*  live_class = nullptr;

    bool valid() const noexcept {
        return type_id != 0u || live_struct != nullptr || live_class != nullptr;
    }
};

std::vector<ChainSegment> split_receiver_chain(std::string_view chain);

inline edk::abi::OsFlag request_target_os(const CompletionRequest& req) noexcept {
    return req.project ? project_target_os(*req.project)
                       : edk::abi::OsFlag::Windows;
}

bool sdk_cmd_allowed(const CompletionRequest& req, const SdkCommandMeta& cmd) noexcept;
bool sdk_type_allowed(const CompletionRequest& req, const SdkTypeMeta& t) noexcept;
const char* sdk_property_label(const SdkTypeMeta& owner, const SdkPropertyMeta& prop) noexcept;
bool sdk_prop_allowed(const CompletionRequest& req,
                      const SdkTypeMeta& owner,
                      const SdkPropertyMeta& p) noexcept;

const SdkCommandMeta* find_sdk_command_for_req(const CompletionRequest& req,
                                               std::string_view name);
const SdkTypeMeta* find_sdk_type_for_req(const CompletionRequest& req,
                                         std::string_view name);
const SdkCommandMeta* find_sdk_method_for_req(const CompletionRequest& req,
                                              uint32_t owner_type_id,
                                              std::string_view name);
const SdkPropertyMeta* find_sdk_property_for_req(const CompletionRequest& req,
                                                 uint32_t owner_type_id,
                                                 std::string_view name);

ResolvedType resolve_type_from_name(const CompletionRequest& req,
                                    const LiveSymbolIndex& live,
                                    std::string_view type_name);
ResolvedType make_resolved_from_id(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   uint32_t dt);
ResolvedType resolve_root_type(const CompletionRequest& req,
                               const LiveSymbolIndex& live,
                               const ChainSegment& root);
ResolvedType step_member_type(const CompletionRequest& req,
                              const LiveSymbolIndex& live,
                              const ResolvedType& owner,
                              const ChainSegment& seg);
ResolvedType resolve_receiver_expr(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   std::string_view recv_expr);

// Defined in ide_signature_help.cpp and shared with ide_hover_tip.cpp.
bool resolve_callee_signature_impl(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   std::string_view callee_expr,
                                   SignatureHelpResult& out);

} // namespace completion_detail

} // namespace easycore_ide::core
