#pragma once

#include "ide_code_compiler.hpp"
#include "ide_text_utils.hpp"

#include "easy_lang/statement_compiler.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core::detail {

inline void push_u16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

inline void push_u32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

inline void push_u64(std::vector<uint8_t>& buf, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        buf.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    }
}

inline void push_f64(std::vector<uint8_t>& buf, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, 8);
    push_u64(buf, bits);
}

inline void push_text_token(std::vector<uint8_t>& buf,
                            std::string_view utf8,
                            eobjparse::text::Charset cs) {
    const std::string encoded = eobjparse::text::EncodeFromUtf8(utf8, cs);
    buf.push_back(0x1Au);
    push_u32(buf, static_cast<uint32_t>(encoded.size() + 1u));
    buf.insert(buf.end(),
               reinterpret_cast<const uint8_t*>(encoded.data()),
               reinterpret_cast<const uint8_t*>(encoded.data() + encoded.size()));
    buf.push_back(0u);
}

inline void push_call_header(std::vector<uint8_t>& buf,
                             uint8_t tag,
                             uint32_t cmd_id,
                             uint16_t lib_slot,
                             uint16_t flags,
                             std::string_view first_text_utf8,
                             std::string_view second_text_utf8,
                             eobjparse::text::Charset cs) {
    buf.push_back(tag);
    push_u32(buf, cmd_id);
    push_u16(buf, lib_slot);
    push_u16(buf, flags);

    if (first_text_utf8.empty()) {
        push_u32(buf, 0u);
    } else {
        const std::string enc1 = eobjparse::text::EncodeFromUtf8(first_text_utf8, cs);
        push_u32(buf, static_cast<uint32_t>(enc1.size() + 1u));
        buf.insert(buf.end(),
                   reinterpret_cast<const uint8_t*>(enc1.data()),
                   reinterpret_cast<const uint8_t*>(enc1.data() + enc1.size()));
        buf.push_back(0u);
    }

    if (second_text_utf8.empty()) {
        push_u32(buf, 0u);
    } else {
        const std::string enc2 = eobjparse::text::EncodeFromUtf8(second_text_utf8, cs);
        push_u32(buf, static_cast<uint32_t>(enc2.size() + 1u));
        buf.insert(buf.end(),
                   reinterpret_cast<const uint8_t*>(enc2.data()),
                   reinterpret_cast<const uint8_t*>(enc2.data() + enc2.size()));
        buf.push_back(0u);
    }
}

inline void split_lines(std::string_view src, std::vector<std::string_view>& out_lines) {
    out_lines.clear();
    if (src.starts_with("\xEF\xBB\xBF")) src.remove_prefix(3);
    size_t pos = 0;
    while (pos < src.size()) {
        const size_t nl = src.find('\n', pos);
        std::string_view ln = (nl == std::string_view::npos) ? src.substr(pos) : src.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == '\r') ln.remove_suffix(1);
        out_lines.push_back(ln);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
}

inline bool is_quoted_easy_literal(std::string_view trimmed) noexcept {
    return (trimmed.size() >= 2 && trimmed.front() == '"' && trimmed.back() == '"') ||
           (trimmed.size() >= 6 &&
            trimmed.starts_with("\xE2\x80\x9C") && trimmed.ends_with("\xE2\x80\x9D"));
}

inline bool has_error_diagnostics(const CodeCommitResult& res) noexcept {
    return std::any_of(res.diagnostics.begin(), res.diagnostics.end(),
                       [](const CodeCompileDiagnostic& d) { return d.kind == 0; });
}

inline bool has_condition(const std::vector<eobjparse::sections::ExtendedAttribute>& attrs,
                          uint32_t id) {
    return std::any_of(attrs.begin(), attrs.end(), [id](const auto& a) {
        return a.targetId == id && eobjparse::sections::IsEnableCondition(a.name);
    });
}

inline std::string format_unsupported_type_os_reason(const SdkTypeMeta& tm,
                                                     edk::abi::OsFlag target_os,
                                                     std::string_view label_prefix = "数据类型") {
    return std::string(label_prefix) + "「" + tm.name + "」不支持当前 " +
           std::string(target_os_display_name(target_os)) + " 目标平台（仅支持 " +
           format_supported_ext_os_list(
               tm.explicit_os_mask ? tm.ext_os_mask : edk::platform::from_legacy_bits(tm.state),
               tm.explicit_os_mask) + "）";
}

// 暂存式工程 ID 分配器，提交失败时不修改 proj.program.allocatedId。
struct StagedIdAllocator {
    uint32_t cursor = 0u;

    explicit StagedIdAllocator(uint32_t initial_cursor = 0u) noexcept : cursor(initial_cursor) {}

    [[nodiscard]] static uint32_t next_from(uint32_t& raw_cursor, uint32_t kind_high_byte) noexcept {
        uint32_t low = raw_cursor & edk::ids::kLow24Mask;
        if (low < 0x10000u || low >= 0x00FFFFF0u) low = 0x10000u;
        ++low;
        raw_cursor = low;
        return (kind_high_byte & edk::ids::kHighByteMask) | low;
    }

    [[nodiscard]] uint32_t next(uint32_t kind_high_byte) noexcept {
        return next_from(cursor, kind_high_byte);
    }

    void commit_to(eobjparse::Project& proj) const noexcept {
        proj.program.allocatedId = cursor;
    }
};

struct PendingAttrSpec {
    uint32_t                            target_id = 0u;
    uint32_t                            owner_id = 0u;
    eobjparse::sections::AttrTargetKind target_kind = eobjparse::sections::AttrTargetKind::Unknown;
    bool                                has_anchor = true;
    int32_t                             line_no = 0;
    std::string                         sub_ctx;
    std::string_view                    missing_name_code;
    std::string_view                    missing_anchor_code;
    std::string_view                    missing_anchor_message;
    std::string_view                    dup_code;
    std::string_view                    dup_scope_label;
};

struct HandlerFlowTraits {
    bool        is_async = false;
    bool        is_fallible = false;
    bool        has_byref_param = false;
    std::string name;
};

struct LayoutReferences {
    const std::vector<eobjparse::universal::Control>& controls;
    const std::vector<eobjparse::sections::ExtendedAttribute>& pending_attrs;
    bool used = false;
};

struct LiveExtraScope {
    struct ExtraSub {
        std::string                  assembly_name;
        eobjparse::sections::Handler handler;
    };
    std::vector<eobjparse::sections::Variable>         globals;
    std::vector<eobjparse::sections::ResourceConstant> constants;
    std::vector<eobjparse::sections::DllCommand>       dll_cmds;
    std::vector<ExtraSub>                              subs;
    std::vector<eobjparse::sections::DataType>         datatypes;
};

// 工程级 O(1) 符号哈希索引（每次 commit_assembly_source / validate_live_statement 构建一次，
// 替代 O(A²·H + S·H·A) 线性全表扫描，同时统一模块别名/stem 与支持库别名匹配）。
struct ProjectSymbolIndex {
    struct ModuleRangeSpan {
        uint32_t start_low24 = 0u;
        uint32_t end_low24 = 0u;
        uint32_t prefix_max_end = 0u;
        uint32_t mod_index = 0u;
    };

    struct FormIndex {
        const eobjparse::sections::Form* form = nullptr;
        uint32_t window_asm_id = 0u;
        std::unordered_map<std::string, const eobjparse::sections::FormUnit*> units_by_name;
        std::unordered_map<std::string, const eobjparse::sections::FormUnit*> non_root_units_by_name;
        std::unordered_map<std::string, const eobjparse::sections::FormMenu*> menus_by_name;
    };

    bool windows_enabled = true;
    bool has_compile_target = false;

    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*> asm_by_id;
    std::unordered_map<std::string, const eobjparse::sections::Assembly*> class_by_name;
    std::unordered_map<uint32_t, uint32_t> form_window_asm_id;

    std::vector<ModuleRangeSpan> sorted_module_ranges;
    // assembly.id -> module index in proj.moduleRecords.modules, or -1 for orphan __HIDDEN_TEMP_MOD__
    std::unordered_map<uint32_t, int32_t> imported_asm_mod_index;
    std::unordered_map<std::string, std::vector<size_t>> mod_indices_by_alias;

    std::unordered_map<uint32_t, std::vector<const eobjparse::sections::ExtendedAttribute*>> top_attrs_by_target;
    std::unordered_set<uint32_t> targets_with_enable_cond;
    std::unordered_set<uint32_t> targets_cond_disabled;

    std::unordered_map<std::string, std::vector<const eobjparse::sections::Handler*>> handlers_by_low_name;
    std::unordered_map<std::string, std::vector<const eobjparse::sections::Handler*>> cur_asm_handlers_by_low_name;
    std::unordered_map<std::string, const eobjparse::sections::Variable*> cur_asm_vars_by_name;
    std::unordered_set<uint32_t> pending_enable_cond_targets;
    std::unordered_set<uint32_t> pending_cond_disabled_targets;

    std::unordered_map<std::string, std::vector<const eobjparse::sections::DllCommand*>> dlls_by_low_name;
    std::unordered_map<std::string, std::vector<const ModuleCommand*>> sdk_mod_cmds_by_low_name;
    std::unordered_map<std::string, const eobjparse::sections::Variable*> globals_by_name;
    std::unordered_map<uint32_t, const eobjparse::sections::DataType*> datatype_by_id;
    std::unordered_map<std::string, const eobjparse::sections::DataType*> datatype_by_name;
    std::unordered_map<std::string, const eobjparse::sections::ResourceConstant*> const_by_name;
    std::unordered_map<std::string, std::vector<const eobjparse::sections::ResourceConstant*>> hidden_consts_by_low_name;

    std::unordered_map<uint32_t, const eobjparse::sections::Form*> all_forms_by_id;
    std::unordered_map<uint32_t, FormIndex> visible_forms_by_id;
    std::unordered_map<std::string, const eobjparse::sections::Form*> visible_forms_by_name;
    std::unordered_set<std::string> all_form_names;

    std::unordered_map<std::string, std::vector<uint16_t>> lib_slots_by_alias;

    void build_project(const eobjparse::Project& proj, const SdkMetadataIndex& sdk);
    void bind_current_assembly(const eobjparse::Project& proj,
                               const eobjparse::sections::Assembly& cur_asm,
                               const std::vector<eobjparse::sections::Handler>& cur_handlers,
                               const std::vector<eobjparse::sections::ExtendedAttribute>* pending_attrs = nullptr);

    [[nodiscard]] const eobjparse::sections::Assembly* find_assembly(uint32_t id) const noexcept;
    [[nodiscard]] const eobjparse::sections::ModuleRecord* find_module_for_id(
        const eobjparse::Project& proj, uint32_t id, size_t* out_index = nullptr) const noexcept;
    [[nodiscard]] bool is_imported_handler(
        const eobjparse::Project& proj,
        const eobjparse::sections::Handler& h,
        const eobjparse::sections::Assembly* owner,
        std::string_view* out_module_name = nullptr,
        const eobjparse::sections::ModuleRecord** out_module_record = nullptr,
        size_t* out_module_index = nullptr) const noexcept;
    [[nodiscard]] bool is_decl_enabled(const eobjparse::Project& proj,
                                       const eobjparse::sections::Assembly& a) const noexcept;
    [[nodiscard]] bool is_decl_enabled(const eobjparse::Project& proj,
                                       const eobjparse::sections::Handler& h) const noexcept;
    [[nodiscard]] bool is_decl_enabled(const eobjparse::Project& proj,
                                       const eobjparse::sections::DllCommand& d) const noexcept;
    [[nodiscard]] bool matches_module_source_alias(std::string_view mod_source,
                                                   std::string_view qualifier_low,
                                                   std::string& out_canonical_mod_key) const;
};

class IdeStatementCompileEnv final : public easy_lang::StatementCompileEnv {
public:
    IdeStatementCompileEnv(
        const eobjparse::Project& proj_in,
        const SdkMetadataIndex& sdk_in,
        const eobjparse::sections::Assembly& cur_asm_in,
        const eobjparse::sections::Handler& cur_handler_in,
        const std::vector<eobjparse::sections::Handler>& asm_handlers_in,
        const std::unordered_map<uint32_t, HandlerFlowTraits>* handler_traits_in = nullptr,
        LayoutReferences* layout_in = nullptr,
        const LiveExtraScope* live_extra_in = nullptr,
        eobjparse::sections::Handler* mutable_handler_in = nullptr,
        uint32_t* alloc_cursor_in = nullptr,
        const ProjectSymbolIndex* sym_index_in = nullptr);

    std::optional<easy_lang::ResolvedCall> find_call(std::string_view spelling,
                                                     std::string& out_error) override;

    std::optional<easy_lang::ResolvedReference> find_reference(std::string_view name_utf8,
                                                               bool is_assignment_lhs,
                                                               bool speculative,
                                                               std::string& out_error) override;

    std::optional<easy_lang::ResolvedMember> find_member(uint32_t owner_type,
                                                         std::string_view member_utf8,
                                                         bool is_assignment_lhs,
                                                         bool speculative,
                                                         std::string& out_error) override;

    std::optional<easy_lang::ResolvedCall> find_member_call(uint32_t owner_type,
                                                            std::string_view method_utf8,
                                                            std::string& out_error) override;

    std::optional<easy_lang::ResolvedConstant> resolve_constant(std::string_view cname,
                                                                std::string& out_error) override;

    std::optional<uint32_t> resolve_subprogram_address(std::string_view sub_name,
                                                       std::string& out_error) override;

    std::optional<easy_lang::ResolvedCall> resolve_syntax_call(uint16_t syntax_key,
                                                               std::string& out_error) override;

    std::optional<easy_lang::ResolvedCall> resolve_json_ctor(bool is_array,
                                                             std::string& out_error) override;

    std::optional<uint32_t> declare_catch_local(std::string_view var_name_utf8,
                                                std::string& out_error) override;

    [[nodiscard]] uint32_t current_handler_return_type() const override;

    [[nodiscard]] std::string describe_type(uint32_t dt, bool is_arr) const override;

    void take_env_warnings(std::vector<easy_lang::StatementWarning>& out_warnings) override;

private:
    static bool is_form_assembly_match(const eobjparse::sections::Form& f,
                                       const eobjparse::sections::Assembly& a) noexcept;

    uint32_t resolve_menu_type(const eobjparse::sections::FormMenu& m) const;

    bool is_classic_window_assembly(const eobjparse::sections::Form** out_form = nullptr) const;

    static void populate_sdk_arg_metadata(easy_lang::ResolvedCall& rc,
                                          const SdkCommandMeta& cmd,
                                          bool include_optional);

    easy_lang::ResolvedCall make_sdk_call(const SdkCommandMeta& cmd) const;
    easy_lang::ResolvedCall make_user_call(const eobjparse::sections::Handler& h) const;
    easy_lang::ResolvedCall make_dll_call(const eobjparse::sections::DllCommand& d) const;

    std::optional<easy_lang::ResolvedMember> check_sdk_prop(uint32_t tid,
                                                            std::string_view name,
                                                            bool is_assignment_lhs,
                                                            std::string& out_error) const;

    std::optional<easy_lang::ResolvedCall> check_sdk_method(uint32_t tid,
                                                            std::string_view name,
                                                            std::string& out_error) const;

    const eobjparse::Project&                              proj_;
    const SdkMetadataIndex&                                sdk_;
    const eobjparse::sections::Assembly&                   cur_asm_;
    const eobjparse::sections::Handler&                    cur_handler_;
    const std::vector<eobjparse::sections::Handler>&       asm_handlers_;
    const std::unordered_map<uint32_t, HandlerFlowTraits>* handler_traits_ = nullptr;
    LayoutReferences*                                      layout_ = nullptr;
    const LiveExtraScope*                                  live_extra_ = nullptr;
    eobjparse::sections::Handler*                          mutable_handler_ = nullptr;
    uint32_t*                                              alloc_cursor_ = nullptr;
    const ProjectSymbolIndex*                              sym_index_ = nullptr;
    mutable std::optional<ProjectSymbolIndex>              owned_sym_index_;
    std::vector<easy_lang::StatementWarning>               env_warnings_;

    const ProjectSymbolIndex& symbols() const;
};

void parse_array_bounds(std::string_view text, eobjparse::sections::Variable& v);

uint32_t declaration_type(const eobjparse::Project& proj,
                          const SdkMetadataIndex& sdk,
                          std::string_view name,
                          std::string* error,
                          const ProjectSymbolIndex* sym_index = nullptr);

bool parse_attr_directive_line(std::string_view trimmed,
                               const SdkMetadataIndex& sdk,
                               std::string& out_name,
                               std::string& out_value);

bool parse_and_queue_pending_attr(
    std::string_view trimmed,
    const SdkMetadataIndex& sdk,
    const PendingAttrSpec& spec,
    std::vector<eobjparse::sections::ExtendedAttribute>& pending_attrs,
    CodeCommitResult& out_result,
    std::vector<int32_t>* pending_attr_lines = nullptr);

void write_pending_row(std::vector<uint8_t>& stream,
                       easy_lang::PendingRowInfo row,
                       std::string_view source,
                       eobjparse::text::Charset charset);

void sync_handler_tables(eobjparse::sections::Handler& h, eobjparse::text::Charset cs);

void validate_handler_boundary_encoding_gate(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const eobjparse::sections::Assembly& next_asm,
    const std::vector<eobjparse::sections::Handler>& compiled_handlers,
    const eobjparse::sections::Handler& h,
    const HandlerFlowTraits* traits,
    std::string_view raw_attr_value,
    int32_t attr_line,
    eobjparse::text::Charset charset,
    bool had_stmt_err,
    bool used_universal_layout,
    CodeCommitResult& out_result);

} // namespace easycore_ide::core::detail
