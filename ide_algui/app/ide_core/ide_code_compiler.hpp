#pragma once

#include "edk/abi.hpp"
#include "edk/attributes.hpp"
#include "edk/platform.hpp"
#include "edk/runtime_identity.hpp"
#include "edk/universal_event.hpp"
#include "edk/ids.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/text.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

// 支持库元数据索引（启动为空，由加载的核心库与扩展库通过 add/replace_library_metadata 注入）

struct SdkArgMeta {
    uint32_t             type = 0;
    uint32_t             state = 0;
    std::string          name;
    std::string          explain;
    std::vector<uint8_t> default_token; // 预先编码好的缺省参数令牌（空表示无默认值，回退 0x16）
};

inline std::string format_sdk_default_arg_literal(const SdkArgMeta& arg,
                                                  eobjparse::text::Charset cs) {
    const auto& tok = arg.default_token;
    if (tok.empty()) return {};
    if (tok[0] == 0x17u && tok.size() == 9u) {
        double val = 0.0;
        std::memcpy(&val, tok.data() + 1, sizeof(double));
        if (!std::isfinite(val)) return {};
        if (std::fabs(val) < 9007199254740992.0 && std::floor(val) == val) {
            return std::to_string(static_cast<int64_t>(val));
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15g", val);
        return buf;
    }
    if (tok[0] == 0x18u && tok.size() == 3u) {
        const uint16_t raw = static_cast<uint16_t>(tok[1]) |
                             static_cast<uint16_t>(static_cast<uint16_t>(tok[2]) << 8u);
        return raw != 0u ? "真" : "假";
    }
    if (tok[0] == 0x1Au && tok.size() >= 6u) {
        uint32_t len = 0;
        std::memcpy(&len, tok.data() + 1, sizeof(uint32_t));
        if (len == 0u || static_cast<size_t>(len) > tok.size() - 5u) return {};
        size_t str_len = static_cast<size_t>(len);
        if (str_len > 0u && tok[5u + str_len - 1u] == 0u) --str_len;
        const std::string_view raw_sv(reinterpret_cast<const char*>(tok.data() + 5u), str_len);
        const std::string u8 = eobjparse::text::DecodeToUtf8(raw_sv, cs);
        if (u8.find('\n') != std::string::npos || u8.find('\r') != std::string::npos) {
            return {};
        }
        if (u8.find('"') != std::string::npos) {
            if (u8.find("”") != std::string::npos) return {};
            return "“" + u8 + "”";
        }
        return "\"" + u8 + "\"";
    }
    return {};
}

struct SdkCommandMeta {
    uint16_t                library_slot = 0;
    uint32_t                command_id = 0;
    uint16_t                state = 0;
    uint16_t                syntax_key = 0;
    uint32_t                return_type = 0;
    int32_t                 arg_count = 0;
    int16_t                 category = -1;  // 1-based 分类号（-1 表示对象成员/无分类）
    int16_t                 user_level = 1; // 1=初级, 2=中级, 3=高级
    bool                    hidden = false;
    std::string             name;
    std::string             english;
    std::string             explain;
    std::vector<SdkArgMeta> args;
    uint64_t                ext_os_mask = 0;      // 64 位扩展目标平台掩码（edk::platform::ExtOs）
    bool                    explicit_os_mask = false;
    bool                    ui_unavailable = false;
};

struct SdkPropertyMeta {
    uint32_t                 owner_type = 0;  // ((lib_slot + 1) << 16) | (type_idx + 1)
    uint32_t                 member_id = 0;   // 1-based 属性/元素序号
    uint32_t                 value_type = 0;
    uint16_t                 prop_state = 0;  // PropertyState 位（当 !is_element）
    int16_t                  prop_kind = 0;   // PropertyKind（当 !is_element）
    bool                     is_element = false; // true = lib_data_type_element（结构成员/枚举常量值）
    uint32_t                 element_state = 0;  // ElementState 位（当 is_element）
    int32_t                  default_value = 0;  // 枚举常量值或成员默认整数值
    std::string              default_text;       // 文本型成员默认值（若存在）
    std::string              array_spec;         // 结构数组维数文本（如 "0" / "3,4"）
    std::vector<std::string> pick_options;       // 属性备选值列表（PickInt/PickSpecInt/PickText/EditPickText）
    std::string              name;
    std::string              english;
    std::string              explain;
    uint64_t                 ext_os_mask = 0;      // 64 位扩展目标平台掩码（edk::platform::ExtOs）
    bool                     explicit_os_mask = false;
};

struct SdkEventArgMeta {
    uint32_t    type = 0;
    bool        by_ref = false;
    std::string name;
    std::string explain;
};

struct SdkEventMeta {
    uint32_t                     state = 0;
    uint32_t                     return_type = 0;
    std::string                  name;
    std::string                  explain;
    std::vector<SdkEventArgMeta> args;
    std::string key;
    uint64_t                     ext_os_mask = 0;
    bool                         explicit_os_mask = false;

    void decode_universal_description() {
        const auto info = edk::universal::parse_event_description(explain);
        if (info.key.empty()) return;
        key.assign(info.key);
        explain.erase(0, explain.size() - info.text.size());
    }
};

struct SdkTypeMeta {
    uint32_t                     type_id = 0; // ((lib_slot + 1) << 16) | (type_idx + 1)
    uint16_t                     library_slot = 0;
    uint32_t                     state = 0;   // DataTypeState 原始标志（含高16位 OS 需求）
    bool                         is_enum = false;
    bool                         is_window_unit = false;
    bool                         hidden = false;
    std::string                  name;
    std::string                  english;
    std::string                  explain;
    std::vector<SdkPropertyMeta> properties;     // 窗口组件属性与/或结构/枚举元素（is_element 区分）
    std::vector<SdkEventMeta>    events;         // 组件事件列表
    std::vector<uint32_t>        method_cmd_ids; // 本类型绑定的方法命令号
    uint64_t                     ext_os_mask = 0;      // 64 位扩展目标平台掩码（edk::platform::ExtOs）
    bool                         explicit_os_mask = false;
    bool                         ui_unavailable = false;
};

struct SdkConstMeta {
    uint32_t    encoded_id = 0; // ((const_index + 1) << 16) | (lib_slot + 1)
    uint16_t    library_slot = 0;
    int16_t     const_type = 0; // edk::abi::ConstType (0=Null, 1=Num, 2=Bool, 3=Text)
    double      num_value = 0.0;
    std::string text_value;
    std::string name;
    std::string english;
    std::string explain;
};

struct SdkLibraryInfo {
    uint16_t                 slot = 0;
    uint32_t                 state = 0;         // LibState 原始标志（含位0基本库、高16位 OS 需求）
    uint64_t                 ext_os_mask = 0;   // 64 位扩展目标平台掩码（edk::platform::ExtOs）
    int32_t                  language = 1;      // edk::abi::lang
    int32_t                  req_sys_major = 0;
    int32_t                  req_sys_minor = 0;
    std::string              file_stem;
    std::string              file_path;
    std::string              name;
    std::string              guid;
    std::string              explain;
    int32_t                  major_ver = 0;
    int32_t                  minor_ver = 0;
    std::string              author;
    std::string              zip_code;
    std::string              address;
    std::string              phone;
    std::string              qq_fax;
    std::string              email;
    std::string              homepage;
    std::string              other;
    std::vector<std::string> categories;
};

struct SdkAttrSchemaMeta {
    uint16_t    library_slot = 0; // 0xFFFF 表示系统内置
    std::string name;
    std::string alias;
    std::string group;
    std::string doc;
    std::string default_value;
    std::string enum_options;
    std::string namespace_name;
    uint32_t    target_mask = 0;
    uint8_t     value_kind = 0;
    uint8_t     origin = 0;
    uint16_t    flags = 0;
    int32_t     hook_cmd_slot = edk::attrs::kNoHookCmdSlot;
    uint32_t    hook_flags = 0;
};

inline SdkAttrSchemaMeta make_sdk_attr_schema(const edk::attrs::attr_schema_item& item,
                                              uint16_t library_slot = 0xFFFFu,
                                              std::string_view ns_utf8 = "系统内置") {
    SdkAttrSchemaMeta sm;
    sm.library_slot   = library_slot;
    sm.name           = item.name_utf8 ? item.name_utf8 : "";
    sm.alias          = item.alias_utf8 ? item.alias_utf8 : "";
    sm.group          = item.group_utf8 ? item.group_utf8 : "";
    sm.doc            = item.doc_utf8 ? item.doc_utf8 : "";
    sm.default_value  = item.default_value_utf8 ? item.default_value_utf8 : "";
    sm.enum_options   = item.enum_options_utf8 ? item.enum_options_utf8 : "";
    sm.namespace_name = std::string(ns_utf8);
    sm.target_mask    = item.target_mask;
    sm.value_kind     = item.value_kind;
    sm.origin         = item.origin;
    sm.flags          = item.flags;
    sm.hook_cmd_slot  = item.hook_cmd_slot;
    sm.hook_flags     = item.hook_flags;
    return sm;
}

struct CallName {
    std::string_view source;
    std::string_view name;
    explicit CallName(std::string_view spelling) : name(spelling) {
        if (const auto split = spelling.find("::"); split != std::string_view::npos) {
            source = spelling.substr(0, split);
            name.remove_prefix(split + 2);
        }
    }
};

struct ModuleCommand {
    std::string source, name, signature, remark;
};

class SdkMetadataIndex {
public:
    class BatchGuard {
    public:
        explicit BatchGuard(SdkMetadataIndex& sdk) noexcept : sdk_(&sdk) {
            sdk_->begin_batch();
        }
        ~BatchGuard() {
            if (sdk_) sdk_->end_batch();
        }
        BatchGuard(const BatchGuard&) = delete;
        BatchGuard& operator=(const BatchGuard&) = delete;
        BatchGuard(BatchGuard&& other) noexcept : sdk_(other.sdk_) { other.sdk_ = nullptr; }
        BatchGuard& operator=(BatchGuard&& other) noexcept {
            if (this != &other) {
                if (sdk_) sdk_->end_batch();
                sdk_ = other.sdk_;
                other.sdk_ = nullptr;
            }
            return *this;
        }

    private:
        SdkMetadataIndex* sdk_ = nullptr;
    };

    SdkMetadataIndex();

    void begin_batch() noexcept;
    void end_batch();
    [[nodiscard]] BatchGuard scoped_batch() noexcept { return BatchGuard(*this); }
    void flush_lookup_tables();

    // Rebuild only the project view. Numeric lookup stays available to format existing code.
    void set_ui_kind(edk::runtime::UiKind kind, bool rebuild_now = true);
    edk::runtime::UiKind ui_kind() const noexcept { return ui_kind_; }

    void clear();

    // 从 EDK LIB_INFO 注入支持库槽位（slot=0 为核心库）
    void add_library_metadata(uint16_t lib_slot,
                              const edk::abi::lib_info* info,
                              eobjparse::text::Charset project_charset = eobjparse::text::Charset::Gbk,
                              const std::string& file_path_utf8 = {},
                              bool rebuild_now = true);

    // 从跨进程 32 位 .fne 桥接流直接注入某支持库槽位的已解码 UTF-8 元数据
    void replace_library_metadata(uint16_t lib_slot,
                                  std::vector<SdkCommandMeta> commands,
                                  std::vector<SdkTypeMeta> types,
                                  std::vector<SdkConstMeta> consts,
                                  SdkLibraryInfo lib_info = {},
                                  std::vector<SdkAttrSchemaMeta> attr_schemas = {},
                                  std::optional<edk::platform::TableSnapshot> platform_table = std::nullopt,
                                  bool rebuild_now = true);

    // 从另一 SdkMetadataIndex 拷贝单个已加载支持库槽位到 dst_slot（重映射库内类型/常量槽号）
    bool copy_library_slot(const SdkMetadataIndex& src,
                           uint16_t src_slot,
                           uint16_t dst_slot,
                           bool rebuild_now = true);

    // 移除单个非核心支持库槽位或清空全部扩展支持库（slot >= 1）
    void remove_library_metadata(uint16_t lib_slot, bool rebuild_now = true);
    void clear_extra_libraries(bool rebuild_now = true);

    const SdkLibraryInfo* find_library_info(uint16_t lib_slot) const;
    const std::unordered_map<uint16_t, SdkLibraryInfo>& library_infos() const noexcept { return lib_infos_; }

    const SdkCommandMeta* find_command(std::string_view name_utf8, bool allow_hidden = false) const;
    bool matches_library(uint16_t slot, std::string_view source) const;
    bool type_available(const SdkTypeMeta& type, edk::platform::ExtOs os) const;
    bool type_available(const SdkTypeMeta& type, edk::abi::OsFlag os) const;
    bool command_available(const SdkCommandMeta& cmd, edk::platform::ExtOs os) const;
    bool command_available(const SdkCommandMeta& cmd, edk::abi::OsFlag os) const;
    const SdkCommandMeta* find_global_command(std::string_view spelling, edk::platform::ExtOs os,
                                              std::string* diagnostic = nullptr,
                                              bool* out_ambiguous = nullptr) const;
    const SdkCommandMeta* find_global_command(std::string_view spelling, edk::abi::OsFlag os,
                                              std::string* diagnostic = nullptr,
                                              bool* out_ambiguous = nullptr) const;
    using ModuleIndex = std::vector<ModuleCommand>;
    const ModuleIndex& module_commands() const;
    bool has_module_index(std::string_view key) const { return module_key_ == key; }
    void set_module_index(std::string key, std::shared_future<ModuleIndex> index) {
        module_key_ = std::move(key);
        module_index_ = std::move(index);
    }
    const SdkCommandMeta* find_command_by_id(uint16_t lib_slot, uint32_t cmd_id) const;
    const SdkCommandMeta* find_method(uint32_t owner_type_id, std::string_view name_utf8) const;

    const SdkTypeMeta*     find_type_by_name(std::string_view name_utf8) const;
    const SdkTypeMeta*     find_type_by_id(uint32_t type_id) const;
    const SdkPropertyMeta* find_property(uint32_t owner_type_id, std::string_view name_utf8) const;
    const SdkConstMeta*    find_const(std::string_view name_utf8) const;
    const SdkConstMeta*    find_qualified_const(std::string_view qualifier_utf8,
                                                std::string_view bare_name_utf8) const;
    const SdkConstMeta*    find_const_in_slot(uint16_t lib_slot, std::string_view bare_name_utf8) const;
    const SdkCommandMeta*  find_global_command_in_slot(uint16_t lib_slot,
                                                       std::string_view bare_name_utf8,
                                                       edk::platform::ExtOs os,
                                                       bool* out_unavailable = nullptr) const;

    // 供反编译/格式化器反向查名（空字符串表示未命中）
    std::string resolve_command_name(uint16_t lib_slot, uint32_t cmd_id) const;
    std::string resolve_type_name(uint32_t type_id) const;
    std::string resolve_property_name(uint32_t owner_type_id, uint32_t member_id) const;
    std::string resolve_const_name(uint32_t encoded_id) const;

    bool has_live_lib_info(uint16_t lib_slot) const;

    const std::vector<SdkCommandMeta>&    commands() const noexcept { return commands_; }
    const std::vector<SdkTypeMeta>&       types() const noexcept { return types_; }
    const std::vector<SdkConstMeta>&      constants() const noexcept { return consts_; }
    const std::vector<SdkAttrSchemaMeta>& attr_schemas() const noexcept { return attr_schemas_; }
    const SdkAttrSchemaMeta*              find_attr_schema(std::string_view name_or_alias_utf8) const;

private:
    edk::runtime::UiKind ui_kind_ = edk::runtime::UiKind::Win32;
    uint32_t             batch_depth_ = 0u;
    bool                 lookup_dirty_ = false;
    bool                 window_refs_applied_ = false;
    void maybe_rebuild_lookup_tables(bool rebuild_now);
    void rebuild_lookup_tables();
    void seed_builtin_attr_schemas();

    std::vector<SdkCommandMeta>    commands_;
    std::vector<SdkTypeMeta>       types_;
    std::vector<SdkConstMeta>      consts_;
    std::vector<SdkAttrSchemaMeta> attr_schemas_;
    std::unordered_map<uint16_t, bool>           live_slots_;
    std::unordered_map<uint16_t, SdkLibraryInfo> lib_infos_;

    // 快速索引（均在 rebuild_lookup_tables 中构建）
    std::unordered_map<std::string, size_t> cmd_by_name_;
    std::unordered_map<std::string, size_t> cmd_by_english_;
    std::unordered_multimap<std::string, size_t> global_commands_;
    std::string module_key_;
    std::shared_future<ModuleIndex> module_index_;
    std::unordered_map<uint64_t, size_t>    cmd_by_slot_id_;
    std::unordered_map<std::string, size_t> type_by_name_;
    std::unordered_multimap<std::string, size_t> type_by_low_name_;
    std::unordered_map<uint32_t, size_t>    type_by_id_;
    std::unordered_map<std::string, size_t> const_by_name_;
    std::unordered_multimap<std::string, size_t> const_by_low_name_;
    std::unordered_map<uint32_t, size_t>    const_by_id_;
};

// E 语言源码 -> eobjparse::Project 编译器结果与提交接口

struct CodeCompileDiagnostic {
    int32_t     line = 0; // 1-based 源码行号
    std::string code;
    std::string message;
    std::string sub_name;
    int32_t     kind = 0; // 0 = 错误, 1 = 警告
};

struct AttrValidationOutcome {
    bool        ok = true;      // false 表示阻断性错误（目标非法/类型不匹配/必填为空）
    bool        warning = false;// true 表示非阻断警告（如未登记的自定义属性名，提示拼写风险）
    std::string code;
    std::string message;
};

[[nodiscard]] edk::attrs::TargetMask attr_target_kind_to_mask(
    eobjparse::sections::AttrTargetKind kind) noexcept;

[[nodiscard]] AttrValidationOutcome validate_extended_attribute(
    const SdkMetadataIndex& sdk,
    std::string_view attr_name,
    std::string_view attr_value,
    edk::attrs::TargetMask target_mask);

struct CodeCommitResult {
    bool                               ok = true; // 每次 commit_*_source 调用后始终与函数 bool 返回值保持一致
    size_t                             handlers_compiled = 0;
    size_t                             statements_compiled = 0;
    std::vector<CodeCompileDiagnostic> diagnostics;
};

// 目标操作系统（Windows / Linux / Android）支持库命令、类型、属性、事件可用性判定
//   - 依据 EDK ABI 高位 OS 标志位（OsFlag::Windows / Linux / Unix / Android）：
//     * 命令 CommandState:    高 4 位 0xF000 (OsWindows=0x8000, OsLinux=0x4000, OsUnix=0x2000, OsAndroid=0x1000)
//     * 数据类型 DataTypeState: 高 4 位 0xF0000000 (OsWindows/OsLinux/OsUnix)
//     * 组件属性 PropertyState: 高 4 位 0xF000
//     * 组件事件 EventState:    bit 30..27 0x78000000 (OsFlag >> 1)

inline edk::runtime::UiKind project_ui_kind(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    using UI = edk::runtime::UiKind;
    if (target == CT::UniversalApp) return UI::AlGui;
    if (target == CT::LinuxConsole || target == CT::LinuxModule ||
        eobjparse::sections::IsMobileNativeTarget(target)) {
        return UI::None;
    }
    return UI::Win32;
}

inline edk::abi::OsFlag project_target_os(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    if (target == CT::LinuxConsole || target == CT::LinuxModule) {
        return edk::abi::OsFlag::Linux;
    }
    if (target == CT::AndroidNativeApp) {
        return edk::abi::OsFlag::Android;
    }
    return edk::abi::OsFlag::Windows;
}

inline edk::abi::OsFlag project_target_os(const eobjparse::Project& project) noexcept {
    const auto base = project_target_os(project.systemInfo.target);
    if (base != edk::abi::OsFlag::Windows)
        return base;
    if (const auto& target = project.compileConditions.target)
        return target->android() ? edk::abi::OsFlag::Android :
               target->windows() ? edk::abi::OsFlag::Windows : edk::abi::OsFlag::Linux;
    return edk::abi::OsFlag::Windows;
}

// 普通窗口随 WIN 一起生效。全平台项目的 AlGUI 窗口和页面不受此限制；移动原生程序不使用桌面窗体。
inline bool project_windows_enabled(const eobjparse::Project& project) noexcept {
    if (eobjparse::sections::IsMobileNativeTarget(project.systemInfo.target)) return false;
    return project.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp ||
           project_target_os(project) == edk::abi::OsFlag::Windows;
}

inline std::span<const eobjparse::sections::Form> visible_forms(const eobjparse::Project& project) noexcept {
    if (!project_windows_enabled(project)) return {};
    return project.resource.forms;
}

inline std::string strip_spaces_utf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == ' ' || s[i] == '\t') {
            ++i;
        } else if (s.substr(i).starts_with("\xE3\x80\x80")) { // U+3000
            i += 3u;
        } else {
            out.push_back(s[i++]);
        }
    }
    return out;
}

inline bool is_core_runtime_qualifier(std::string_view source) noexcept {
    return eobjparse::text::CaseInsensitiveEqualUtf8(source, "ert") ||
           eobjparse::text::CaseInsensitiveEqualUtf8(source, "krnln") ||
           source == "系统核心支持库" ||
           source == "核心支持库";
}

inline bool matches_name_or_compact_utf8(std::string_view source, std::string_view candidate) {
    if (candidate.empty()) return false;
    if (eobjparse::text::CaseInsensitiveEqualUtf8(source, candidate)) return true;
    const std::string compact = strip_spaces_utf8(candidate);
    return compact.size() != candidate.size() &&
           eobjparse::text::CaseInsensitiveEqualUtf8(source, compact);
}

inline bool matches_library_descriptor_qualifier(uint16_t slot,
                                                 const eobjparse::sections::LibraryDescriptor& desc,
                                                 std::string_view source) {
    if (source.empty()) return true;
    if (slot == 0u && is_core_runtime_qualifier(source)) return true;
    const std::string_view file_stem = eobjparse::library_identity::stem(desc.file);
    return matches_name_or_compact_utf8(source, file_stem) ||
           matches_name_or_compact_utf8(source, desc.name);
}

inline std::string_view module_path_stem(std::string_view path) noexcept {
    while (!path.empty() && (path.front() == ' ' || path.front() == '\t')) path.remove_prefix(1);
    while (!path.empty() && (path.back() == ' ' || path.back() == '\t')) path.remove_suffix(1);
    if (!path.empty() && path.front() == '$') path.remove_prefix(1);
    if (const size_t slash = path.find_last_of("/\\"); slash != std::string_view::npos) {
        path.remove_prefix(slash + 1u);
    }
    if (path.size() >= 3u &&
        path[path.size() - 3u] == '.' &&
        (path[path.size() - 2u] == 'e' || path[path.size() - 2u] == 'E') &&
        (path[path.size() - 1u] == 'c' || path[path.size() - 1u] == 'C')) {
        path.remove_suffix(3u);
    }
    return path;
}

inline bool module_record_matches_qualifier(const eobjparse::sections::ModuleRecord& mod,
                                            std::string_view qualifier) noexcept {
    if (qualifier.empty()) return false;
    if (!mod.name.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(qualifier, mod.name)) {
        return true;
    }
    const std::string_view stem = module_path_stem(mod.path);
    return !stem.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(qualifier, stem);
}

// 查找某 ID（handler 或 assembly）所属的导入易模块记录（基于 moduleRecords.ranges 的 Low24 区间）
inline const eobjparse::sections::ModuleRecord* find_module_record_for_id(
    const eobjparse::Project& proj,
    uint32_t id) noexcept {
    if (id == 0u || proj.moduleRecords.modules.empty()) return nullptr;
    const uint32_t low = edk::ids::Low24(id);
    for (const auto& mod : proj.moduleRecords.modules) {
        for (const auto& r : mod.ranges) {
            const uint32_t start = edk::ids::Low24(r.id);
            if (low >= start && low - start < r.count) {
                return &mod;
            }
        }
    }
    return nullptr;
}

// 查找某 ID（handler 或 assembly）所属的导入易模块名（基于 moduleRecords.ranges 的 Low24 区间）
inline std::string_view find_module_name_for_id(const eobjparse::Project& proj, uint32_t id) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, id)) return mod->name;
    return {};
}

// 判断一个 Assembly 是否为导入易模块声明桩（__HIDDEN_TEMP_MOD__、ID 区间或程序集表连续区间），
// 并尽量返回其所属模块名与模块记录（空串/nullptr 表示未在 moduleRecords 中登记的孤立内部桩）。
inline bool is_imported_module_assembly(const eobjparse::Project& proj,
                                        const eobjparse::sections::Assembly& asm_obj,
                                        std::string_view* out_module_name = nullptr,
                                        const eobjparse::sections::ModuleRecord** out_module_record = nullptr) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, asm_obj.id)) {
        if (out_module_name) *out_module_name = mod->name;
        if (out_module_record) *out_module_record = mod;
        return true;
    }
    const auto& assemblies = proj.program.assemblies;
    for (const auto& mod : proj.moduleRecords.modules) {
        for (const auto& r : mod.ranges) {
            for (size_t i = 0; i < assemblies.size(); ++i) {
                if (assemblies[i].id == r.id) {
                    const size_t end = std::min(assemblies.size(), i + static_cast<size_t>(r.count));
                    for (size_t k = i; k < end; ++k) {
                        if (assemblies[k].id == asm_obj.id) {
                            if (out_module_name) *out_module_name = mod.name;
                            if (out_module_record) *out_module_record = &mod;
                            return true;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (asm_obj.name == "__HIDDEN_TEMP_MOD__") {
        if (out_module_name) *out_module_name = {};
        if (out_module_record) *out_module_record = nullptr;
        return true;
    }
    return false;
}

// 判断一个 Handler 是否为导入易模块的公开子程序桩，并提取其所属模块名与模块记录。
inline bool is_imported_module_handler(const eobjparse::Project& proj,
                                       const eobjparse::sections::Handler& h,
                                       const eobjparse::sections::Assembly* owner,
                                       std::string_view* out_module_name = nullptr,
                                       const eobjparse::sections::ModuleRecord** out_module_record = nullptr) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, h.id)) {
        if (out_module_name) *out_module_name = mod->name;
        if (out_module_record) *out_module_record = mod;
        return true;
    }
    if (owner) {
        std::string_view mn;
        const eobjparse::sections::ModuleRecord* mr = nullptr;
        if (is_imported_module_assembly(proj, *owner, &mn, &mr)) {
            if (out_module_name) *out_module_name = mn;
            if (out_module_record) *out_module_record = mr;
            return true;
        }
    }
    if (h.assembly != 0u) {
        if (const auto* mod = find_module_record_for_id(proj, h.assembly)) {
            if (out_module_name) *out_module_name = mod->name;
            if (out_module_record) *out_module_record = mod;
            return true;
        }
    }
    return false;
}

inline bool declaration_enabled(const eobjparse::Project& project, const auto& decl) {
    if constexpr (requires { decl.IsWindow(); }) {
        if (decl.IsWindow() && !project_windows_enabled(project)) return false;
    } else if constexpr (requires { decl.assembly; }) {
        if (edk::ids::AssemblyKindOf(decl.assembly) == edk::ids::AssemblyKind::Window &&
            !project_windows_enabled(project)) return false;
    }
    const auto& cc = project.compileConditions;
    if (!cc.IncludesRemark(decl.remark)) return false;
    for (const auto& attr : project.extendedAttributes.entries)
        if (attr.targetId == decl.id && eobjparse::sections::IsEnableCondition(attr.name) &&
            !cc.Evaluate(attr.value).value_or(false)) return false;
    return true;
}

inline const char* target_os_display_name(edk::platform::ExtOs os) noexcept {
    return edk::platform::display_name(os);
}

inline const char* target_os_display_name(edk::abi::OsFlag os) noexcept {
    return target_os_display_name(edk::platform::from_legacy_os(os));
}

inline std::string format_supported_ext_os_list(uint64_t ext_os_mask, bool explicit_mask = false) {
    if (explicit_mask && ext_os_mask == 0ull) return "无";
    return edk::platform::format_os_list(ext_os_mask, "/");
}

inline std::string format_supported_os_list(uint16_t os_bits_hi16) {
    return format_supported_ext_os_list(edk::platform::from_legacy_cmd_state(os_bits_hi16));
}

inline constexpr uint32_t library_os_mask(uint32_t state) noexcept {
    const auto mask = state & edk::abi::os_all;
    return mask ? mask : edk::abi::os_win;
}

inline uint64_t library_ext_os_mask(const SdkLibraryInfo& lib) noexcept {
    if (lib.ext_os_mask != 0ull) return lib.ext_os_mask;
    return edk::platform::resolve_library_os(lib.state, nullptr);
}

inline constexpr bool library_supports_ext_os(uint64_t ext_os_mask, edk::platform::ExtOs os) noexcept {
    const uint64_t mask = ext_os_mask != 0ull ? ext_os_mask : edk::platform::Raw(edk::platform::ExtOs::Windows);
    return edk::platform::HasOs(mask, os);
}

inline bool library_supports_os(const SdkLibraryInfo& lib, edk::platform::ExtOs os) noexcept {
    return library_supports_ext_os(library_ext_os_mask(lib), os);
}

inline constexpr bool library_supports_os(uint32_t state, edk::abi::OsFlag os) noexcept {
    return (library_os_mask(state) & edk::abi::target_os_bits(os)) != 0;
}

inline uint64_t query_library_ext_os_mask(const edk::abi::lib_info* info) noexcept {
    if (!info) return 0ull;
    const edk::platform::platform_support_table* tbl = nullptr;
    if (info->m_pfnNotify) {
        const auto ret = info->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto raw = static_cast<uintptr_t>(ret);
        if (ret != 0 && ret != edk::abi::Raw(edk::abi::NotifyResult::Err) &&
            raw >= 0x10000u && raw <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
            const auto* candidate = reinterpret_cast<const edk::platform::platform_support_table*>(raw);
            if (edk::platform::is_valid_table(candidate)) tbl = candidate;
        }
    }
    return edk::platform::resolve_library_os(edk::abi::Raw(info->m_dwState), tbl);
}

inline bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                       edk::platform::ExtOs target_os,
                                       bool live_lib_loaded) noexcept {
    if (cmd.ui_unavailable) return false;
    if (cmd.explicit_os_mask) {
        return edk::platform::HasOs(cmd.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_cmd_state(cmd.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    if (!live_lib_loaded) return true;
    return target_os == edk::platform::ExtOs::Windows;
}

inline bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                       edk::abi::OsFlag target_os,
                                       bool live_lib_loaded) noexcept {
    return is_command_supported_on_os(cmd, edk::platform::from_legacy_os(target_os), live_lib_loaded);
}

inline bool is_type_supported_on_os(const SdkTypeMeta& type,
                                    edk::platform::ExtOs target_os,
                                    bool live_lib_loaded) noexcept {
    if (type.ui_unavailable) return false;
    if (type.is_window_unit && target_os != edk::platform::ExtOs::Windows &&
        !edk::runtime::is_universal_unit(type.state)) return false;
    if (type.explicit_os_mask) {
        return edk::platform::HasOs(type.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_bits(type.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    if (!live_lib_loaded) return true;
    return target_os == edk::platform::ExtOs::Windows;
}

inline bool is_type_supported_on_os(const SdkTypeMeta& type,
                                    edk::abi::OsFlag target_os,
                                    bool live_lib_loaded) noexcept {
    return is_type_supported_on_os(type, edk::platform::from_legacy_os(target_os), live_lib_loaded);
}

inline bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                        edk::platform::ExtOs target_os,
                                        bool legacy_sys = false) noexcept {
    if (prop.is_element) return true;
    if (prop.explicit_os_mask) {
        return edk::platform::HasOs(prop.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_cmd_state(prop.prop_state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    (void)legacy_sys;
    return target_os == edk::platform::ExtOs::Windows;
}

inline bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                        edk::abi::OsFlag target_os,
                                        bool legacy_sys = false) noexcept {
    return is_property_supported_on_os(prop, edk::platform::from_legacy_os(target_os), legacy_sys);
}

inline bool is_event_supported_on_os(const SdkEventMeta& ev,
                                     edk::platform::ExtOs target_os,
                                     bool legacy_sys = false) noexcept {
    if (ev.explicit_os_mask) {
        return edk::platform::HasOs(ev.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_event_state(ev.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    (void)legacy_sys;
    return target_os == edk::platform::ExtOs::Windows;
}

inline bool is_event_supported_on_os(const SdkEventMeta& ev,
                                     edk::abi::OsFlag target_os,
                                     bool legacy_sys = false) noexcept {
    return is_event_supported_on_os(ev, edk::platform::from_legacy_os(target_os), legacy_sys);
}

// 解析数据类型名称（支持基础型、用户自定义数据类型、类模块、支持库类型与 类型_HEX）
// 若命中了不支持当前工程目标平台的库数据类型，返回 0 并可选写入具体原因到 out_unsupported_reason
uint32_t resolve_type_name(const eobjparse::Project& proj,
                           const SdkMetadataIndex& sdk,
                           std::string_view type_name_utf8,
                           std::string* out_unsupported_reason = nullptr);

// 分配一个唯一声明 ID（基于 proj.program.allocatedId 递增并叠加 edk::ids::* 高字节）
uint32_t allocate_project_id(eobjparse::Project& proj, uint32_t kind_high_byte);

enum class StatementPolicy { RequireCompiled, PreservePending };

// 只预览由编译宏和布尔运算组成的分支，含运行时操作数时返回空。
std::optional<bool> preview_compile_branch(std::string_view line,
    const eobjparse::sections::CompileConditions& conditions);

// 未预编译的正文保存在语句的第一段文本中，和空行、注释独立。
size_t count_pending_statements(const eobjparse::sections::Handler& handler);

struct LiveStatementDiagnostic {
    bool        ok = true;
    bool        is_warning = false; // false = 红波浪线错误, true = 黄波浪线警告
    std::string code;
    std::string message;
};

// 单行语句实时轻量校验（零弹窗、不修改 Project、复用编译器真实词法/表达式/参数表规则）：
// 供编辑器回车/失焦提交后非阻塞标红或标黄；正常语句/空行/注释行返回 ok=true。
[[nodiscard]] LiveStatementDiagnostic validate_live_statement(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly* asm_obj,
    const SdkMetadataIndex& sdk,
    std::string_view live_active_source,
    std::string_view live_active_sub,
    std::string_view stmt_utf8,
    std::span<const std::string_view> live_extra_sources = {},
    bool is_inside_loop = false,
    bool is_inside_try = false,
    bool is_inside_concurrent = false);

// 将程序集/类模块代码页 UTF-8 源码编译并原子写回 eobjparse::Project（保留既有 ID，同步重建 5 张依赖表）
[[nodiscard]] bool commit_assembly_source(eobjparse::Project& proj,
                                          size_t asm_index,
                                          std::string_view source_utf8,
                                          const SdkMetadataIndex& sdk,
                                          CodeCommitResult& out_result,
                                          StatementPolicy policy = StatementPolicy::RequireCompiled);

// 将全局变量表代码页写回 proj.program.globals
[[nodiscard]] bool commit_globals_source(eobjparse::Project& proj,
                                         std::string_view source_utf8,
                                         const SdkMetadataIndex& sdk,
                                         CodeCommitResult& out_result);

// 将自定义数据类型代码页写回 proj.program.dataTypes
[[nodiscard]] bool commit_datatypes_source(eobjparse::Project& proj,
                                           std::string_view source_utf8,
                                           const SdkMetadataIndex& sdk,
                                           CodeCommitResult& out_result);

// 将 DLL 命令表代码页写回 proj.program.dllCommands
[[nodiscard]] bool commit_dll_commands_source(eobjparse::Project& proj,
                                              std::string_view source_utf8,
                                              const SdkMetadataIndex& sdk,
                                              CodeCommitResult& out_result);

// 常量表长文本 / 多行 / 含引号文本折叠占位符规则（对齐原版 e.exe 的 <文本长度: N> 样式）
inline constexpr size_t kConstantInlineTextMaxBytes = 64u;

inline bool constant_text_uses_length_placeholder(std::string_view text) noexcept {
    if (text.size() > kConstantInlineTextMaxBytes) return true;
    for (char ch : text) {
        if (ch == '\r' || ch == '\n' || ch == '"') return true;
    }
    return false;
}

inline bool is_constant_length_placeholder(std::string_view val, size_t* out_len = nullptr) noexcept {
    constexpr std::string_view kPrefix = "<文本长度";
    if (val.size() < kPrefix.size() + 3 || !val.starts_with(kPrefix) || val.back() != '>') return false;
    std::string_view inner = val.substr(kPrefix.size(), val.size() - kPrefix.size() - 1);
    while (!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
    if (inner.starts_with(":")) {
        inner.remove_prefix(1);
    } else if (inner.starts_with("：")) {
        inner.remove_prefix(std::string_view("：").size());
    } else {
        return false;
    }
    while (!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
    while (!inner.empty() && inner.back() == ' ') inner.remove_suffix(1);
    if (inner.empty()) return false;
    size_t n = 0;
    for (char ch : inner) {
        if (ch < '0' || ch > '9') return false;
        n = n * 10u + static_cast<size_t>(ch - '0');
    }
    if (out_len) *out_len = n;
    return true;
}

// 将常量/资源表代码页写回 proj.resource.constants（仅更新指定 kind 的可见条目）
[[nodiscard]] bool commit_constants_source(eobjparse::Project& proj,
                                           edk::ids::ResourceKind kind,
                                           std::string_view source_utf8,
                                           CodeCommitResult& out_result,
                                           const SdkMetadataIndex* sdk = nullptr);

// 结构化插入操作（供 IDE「插入」菜单直接修改 eobjparse::Project 并刷新编辑器）
uint32_t insert_new_subprogram(eobjparse::Project& proj,
                               size_t asm_index,
                               const std::string& base_name_utf8 = "子程序");

size_t insert_new_assembly(eobjparse::Project& proj,
                           bool is_class,
                           const std::string& base_name_utf8 = {});

} // namespace easycore_ide::core
