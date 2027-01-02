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

#include <algorithm>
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

std::string format_sdk_default_arg_literal(const SdkArgMeta& arg,
                                           eobjparse::text::Charset cs);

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
    std::string                  key;
    uint64_t                     ext_os_mask = 0;
    bool                         explicit_os_mask = false;

    void decode_universal_description();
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

SdkAttrSchemaMeta make_sdk_attr_schema(const edk::attrs::attr_schema_item& item,
                                       uint16_t library_slot = 0xFFFFu,
                                       std::string_view ns_utf8 = "系统内置");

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

    // 仅重建工程可用视图；数值 ID 查找保持全量可用以便反编译既有代码。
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

// 易语言源码 -> eobjparse::Project 编译器结果与提交接口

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

edk::runtime::UiKind project_ui_kind(eobjparse::sections::CompileTarget target) noexcept;
edk::abi::OsFlag project_target_os(eobjparse::sections::CompileTarget target) noexcept;
edk::abi::OsFlag project_target_os(const eobjparse::Project& project) noexcept;

// 普通窗口随 WIN 一起生效。全平台项目的 AlGUI 窗口和页面不受此限制；移动原生程序不使用桌面窗体。
bool project_windows_enabled(const eobjparse::Project& project) noexcept;
std::span<const eobjparse::sections::Form> visible_forms(const eobjparse::Project& project) noexcept;

std::string strip_spaces_utf8(std::string_view s);
bool is_core_runtime_qualifier(std::string_view source) noexcept;
bool matches_name_or_compact_utf8(std::string_view source, std::string_view candidate);
bool matches_library_descriptor_qualifier(uint16_t slot,
                                          const eobjparse::sections::LibraryDescriptor& desc,
                                          std::string_view source);

std::string_view module_path_stem(std::string_view path) noexcept;
bool module_record_matches_qualifier(const eobjparse::sections::ModuleRecord& mod,
                                     std::string_view qualifier) noexcept;

// 查找某 ID（handler 或 assembly）所属的导入易模块记录或名称（基于 moduleRecords.ranges 的 Low24 区间）
const eobjparse::sections::ModuleRecord* find_module_record_for_id(
    const eobjparse::Project& proj,
    uint32_t id) noexcept;
std::string_view find_module_name_for_id(const eobjparse::Project& proj, uint32_t id) noexcept;

// 判断一个 Assembly 是否为导入易模块声明桩，并返回其所属模块名与模块记录。
bool is_imported_module_assembly(const eobjparse::Project& proj,
                                 const eobjparse::sections::Assembly& asm_obj,
                                 std::string_view* out_module_name = nullptr,
                                 const eobjparse::sections::ModuleRecord** out_module_record = nullptr) noexcept;

// 判断一个 Handler 是否为导入易模块的公开子程序桩，并提取其所属模块名与模块记录。
bool is_imported_module_handler(const eobjparse::Project& proj,
                                const eobjparse::sections::Handler& h,
                                const eobjparse::sections::Assembly* owner,
                                std::string_view* out_module_name = nullptr,
                                const eobjparse::sections::ModuleRecord** out_module_record = nullptr) noexcept;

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

const char* target_os_display_name(edk::platform::ExtOs os) noexcept;
const char* target_os_display_name(edk::abi::OsFlag os) noexcept;
std::string format_supported_ext_os_list(uint64_t ext_os_mask, bool explicit_mask = false);
std::string format_supported_os_list(uint16_t os_bits_hi16);

inline constexpr uint32_t library_os_mask(uint32_t state) noexcept {
    const auto mask = state & edk::abi::os_all;
    return mask ? mask : edk::abi::os_win;
}

uint64_t library_ext_os_mask(const SdkLibraryInfo& lib) noexcept;

inline constexpr bool library_supports_ext_os(uint64_t ext_os_mask, edk::platform::ExtOs os) noexcept {
    const uint64_t mask = ext_os_mask != 0ull ? ext_os_mask : edk::platform::Raw(edk::platform::ExtOs::Windows);
    return edk::platform::HasOs(mask, os);
}

bool library_supports_os(const SdkLibraryInfo& lib, edk::platform::ExtOs os) noexcept;

inline constexpr bool library_supports_os(uint32_t state, edk::abi::OsFlag os) noexcept {
    return (library_os_mask(state) & edk::abi::target_os_bits(os)) != 0;
}

uint64_t query_library_ext_os_mask(const edk::abi::lib_info* info) noexcept;

bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                edk::platform::ExtOs target_os,
                                bool live_lib_loaded) noexcept;
bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                edk::abi::OsFlag target_os,
                                bool live_lib_loaded) noexcept;

bool is_type_supported_on_os(const SdkTypeMeta& type,
                             edk::platform::ExtOs target_os,
                             bool live_lib_loaded) noexcept;
bool is_type_supported_on_os(const SdkTypeMeta& type,
                             edk::abi::OsFlag target_os,
                             bool live_lib_loaded) noexcept;

bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                 edk::platform::ExtOs target_os,
                                 bool legacy_sys = false) noexcept;
bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                 edk::abi::OsFlag target_os,
                                 bool legacy_sys = false) noexcept;

bool is_event_supported_on_os(const SdkEventMeta& ev,
                              edk::platform::ExtOs target_os,
                              bool legacy_sys = false) noexcept;
bool is_event_supported_on_os(const SdkEventMeta& ev,
                              edk::abi::OsFlag target_os,
                              bool legacy_sys = false) noexcept;

// 解析数据类型名称（支持基础型、用户自定义数据类型、类模块、支持库类型与 类型_HEX）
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

// 单行语句实时轻量校验（无弹窗、不修改 Project、复用编译器词法/表达式/参数表规则）：
// 供编辑器回车/失焦提交后标红或标黄；正常语句/空行/注释行返回 ok=true。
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

// 常量表长文本 / 多行 / 含引号文本折叠占位符规则（<文本长度: N> 样式）
inline constexpr size_t kConstantInlineTextMaxBytes = 64u;

bool constant_text_uses_length_placeholder(std::string_view text) noexcept;
bool is_constant_length_placeholder(std::string_view val, size_t* out_len = nullptr) noexcept;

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
