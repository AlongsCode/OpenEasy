#pragma once

#include "edk/ids.hpp"
#include "edk/abi.hpp"
#include "eobjparse/project.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

// 5.0 was written by both krnln and early ERT builds. From 5.1 onward
// a krnln dependency is inconsistent with the source version.
inline constexpr uint16_t kErtSourceMajor = 5;
inline constexpr uint16_t kErtSourceMinor = 1;

inline bool predates_ert_source(const eobjparse::sections::SystemInfo& info) noexcept {
    return info.sourceMajor < kErtSourceMajor ||
           (info.sourceMajor == kErtSourceMajor && info.sourceMinor < kErtSourceMinor);
}

inline void set_ert_source_version(eobjparse::sections::SystemInfo& info) noexcept {
    info.sourceMajor = kErtSourceMajor;
    info.sourceMinor = kErtSourceMinor;
}

enum class ProjectTemplateKind : uint32_t {
    WinForm          = 0u,
    WinConsole       = 1u,
    WinDll           = 2u,
    WinModule        = 1000u,
    LinuxConsole     = 10000u,
    LinuxModule      = 11000u,
    UniversalApp     = static_cast<uint32_t>(eobjparse::sections::CompileTarget::UniversalApp),
    AndroidNativeApp = static_cast<uint32_t>(eobjparse::sections::CompileTarget::AndroidNativeApp),
    HarmonyNativeApp = static_cast<uint32_t>(eobjparse::sections::CompileTarget::HarmonyNativeApp),
};

// Cross-platform projects keep their own window format and runtime identity.
std::string project_target_change_error(const eobjparse::Project& raw,
                                        eobjparse::sections::CompileTarget target);

struct CoreLibraryMeta {
    std::string guid = edk::abi::kErtLibraryGuid;
    std::string name = "Easy Runtime";
    uint32_t    major_ver = 1;
    uint32_t    minor_ver = 0;
    uint32_t    cmd_count = 0;
    uint32_t    type_count = 0;
    uint32_t    const_count = 0;
};

struct FormUnitSnapshot {
    uint32_t id = 0;
    uint32_t data_type = 0;
    uint32_t parent_id = 0;
    std::string name;
    int32_t left = 0;
    int32_t top = 0;
    int32_t width = 0;
    int32_t height = 0;
    bool locked = false;
    std::string tag;
    bool visible = true;
    bool disabled = false;
    std::vector<uint8_t> cursor_data;
    std::vector<uint8_t> properties;
    uint32_t z_order = 0xFFFFFFFFu; // 0 = topmost sibling; 0xFFFFFFFFu = preserve snapshot array order
    bool has_tab_child_ids = false;
    std::vector<uint32_t> child_ids; // Optional authoritative 0-delimited childIds for TabUnit containers
};

enum class ProjectFormat : uint8_t {
    BinaryE = 0, // Legacy / single-file binary `.e` archive
    EzDir   = 1, // Easy text project (`*.eproj` + `<sourceDir>/*.ez`)
};

// 工程主文档模型（跨平台，零 Win32 / 零 AlGUI 依赖）：
// 直接持有唯一权威真源 eobjparse::Project（含 SystemInfo / UserInfo / Program / ProgramResource / CompileConditions 等全部 17 段），
// 不再维护第二套重复程序模型。
struct IdeProjectDoc {
    eobjparse::Project raw;
    ProjectFormat      project_format = ProjectFormat::BinaryE;
    std::string        path_utf8;
    std::string        file_sha256;
    std::string        source_password; // 若由加密 WTLE .e 解锁打开，保留原密码用于重新加密保存
    std::unordered_map<std::string, std::string> module_passwords; // 本次会话已解锁的加密 .ec 密码（按归一化路径/名索引，透传 easycl --password）
    bool               loaded = false;
    bool               dirty = false;
    eobjparse::text::Charset source_charset = eobjparse::text::Charset::Utf8; // 打开磁盘原件时的真实字符集（早于内存升级 UTF-8）
    bool               win32_props_converted_from_gbk = false;
    std::vector<eobjparse::sections::SourceStatementIssue> source_statement_issues;
    // 本次打开时的原始备注，保存工程前保留来源；不会写进扩展属性。
    std::unordered_map<uint32_t, std::string> legacy_condition_remarks;
    // 移动原生工程（AndroidNativeApp / HarmonyNativeApp）各页面的 @后端: mobile `.ui.ez` 源码，按页面名索引
    std::unordered_map<std::string, std::string> mobile_page_uis;
};

struct LoadProjectInfo {
    bool        needs_password = false;
    bool        wrong_password = false;
    bool        was_encrypted = false;
    bool        upgraded_from_gbk = false;
    eobjparse::text::Charset source_charset = eobjparse::text::Charset::Utf8;
    std::string password_hint;
};

struct SaveProjectOptions {
    bool create_backup = true;     // 覆写已存在 .e 前保留同名 .bak 备份（对齐 MFC SaveProjectTo）
    bool verify_roundtrip = true;  // 写出 .tmp 后立刻回读校验全部段与对象计数，失败绝不破坏原文件
    bool upgrade_to_utf8 = true;   // 新版工程统一采用 UTF-8
    std::string original_backup_suffix; // 保护性保存时保留原件并验证文件未变更
};

struct SaveProjectStats {
    size_t sections = 0;
    size_t assemblies = 0;
    size_t handlers = 0;
    size_t forms = 0;
    size_t units = 0;
    size_t menus = 0;
    bool   backup_written = false;
    std::string backup_path_utf8;
};

std::filesystem::path utf8_to_fs_path(const std::string& utf8);
std::string fs_path_to_utf8(const std::filesystem::path& p);
bool write_project_sidecar(const std::filesystem::path& path, std::string_view text, std::string& error);

const char* template_kind_title(ProjectTemplateKind kind) noexcept;

// 检查 UTF-8 文本能否无损往返 GBK（纯 ASCII 快速路径）
bool utf8_lossless_in_gbk(std::string_view utf8);

// 检查工程元数据、声明名、常量与菜单是否含 GBK 无法无损保存的文字
bool project_has_non_gbk_text(const eobjparse::Project& raw);

// 对齐 program.libraryRequirements 长度与 program.libraries 一致并重编码计数段
void sync_library_requirements(eobjparse::Project& raw);

// 早期工程可能只有窗口或程序集一侧记录了关联。
inline bool is_form_assembly(const eobjparse::sections::Form& form,
                             const eobjparse::sections::Assembly& assembly) noexcept {
    return assembly.IsWindow() &&
           ((form.record.assemblyId != 0 && form.record.assemblyId == assembly.id) ||
            (form.id != 0 && assembly.owner == form.id));
}

inline size_t assembly_index_for_form(const eobjparse::Project& raw,
                                      const eobjparse::sections::Form& form) noexcept {
    for (size_t i = 0; i < raw.program.assemblies.size(); ++i)
        if (is_form_assembly(form, raw.program.assemblies[i])) return i;
    return std::string::npos;
}

inline size_t form_index_for_assembly(const eobjparse::Project& raw,
                                      const eobjparse::sections::Assembly& assembly) noexcept {
    for (size_t i = 0; i < raw.resource.forms.size(); ++i)
        if (is_form_assembly(raw.resource.forms[i], assembly)) return i;
    return std::string::npos;
}

// 全平台页面复用窗体与窗口程序集，只有设计资源标记和默认名称不同。
bool insert_new_form(eobjparse::Project& raw,
                     std::string& out_form_name,
                     size_t& out_form_index,
                     size_t& out_assembly_index,
                     bool page = false);

// 按需为指定窗口创建配套窗口程序集（首次为该窗口或组件添加事件时延迟创建；若已存在则直接返回索引）
bool ensure_form_assembly(eobjparse::Project& raw,
                          size_t form_index,
                          size_t& out_assembly_index,
                          bool* out_created = nullptr);

// 工程树结构变更（重命名/删除窗口与程序集/类模块，自动联动窗口程序集与入口子程序）
// Rewrite only initialPage references. Empty targets clear the link, unchanged layouts return an empty string.
bool rewrite_initial_pages(const std::string& text, const std::unordered_map<std::string, std::string>& targets,
                           std::string& updated);

bool rename_form(eobjparse::Project& raw,
                 size_t form_index,
                 const std::string& new_name_utf8,
                 std::string& out_error);

bool delete_form(eobjparse::Project& raw,
                 size_t form_index,
                 std::string& out_error);

bool rename_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     const std::string& new_name_utf8,
                     std::string& out_error);

bool delete_assembly(eobjparse::Project& raw,
                     size_t asm_index,
                     std::string& out_error);

// 真实 .ec 易模块解析摘要与工程模块引用管理（段 0x0C / 0x0F）
enum class EcRuntimeKind : uint8_t {
    Unknown = 0,
    Ert     = 1, // 现代 ERT 运行时易模块
    Legacy  = 2, // 旧版 krnln 运行时易模块
};

struct EcModuleSymbol {
    std::string name;
    std::string signature;
    std::string remark;
};

struct EcModuleSummary {
    std::string name;
    std::string path;
    std::string version;
    std::string author;
    std::string description;
    std::string password_hint;
    bool file_exists = false;
    bool loaded = false;
    bool was_encrypted = false;
    bool needs_password = false;
    bool wrong_password = false;
    bool protected_module = false;
    bool suspected_decompiled_recompiled = false;
    bool has_pending_statements = false;
    std::vector<std::string> archive_warnings;
    EcRuntimeKind runtime_kind = EcRuntimeKind::Unknown;
    std::vector<EcModuleSymbol> public_subs;
    std::vector<EcModuleSymbol> public_dlls;
    std::vector<EcModuleSymbol> public_classes;
    std::vector<EcModuleSymbol> public_types;
    std::vector<EcModuleSymbol> public_consts;

    bool is_legacy_unencrypted() const noexcept {
        return loaded && runtime_kind == EcRuntimeKind::Legacy &&
               !was_encrypted && !protected_module;
    }
    bool is_legacy_encrypted_or_protected() const noexcept {
        return runtime_kind == EcRuntimeKind::Legacy &&
               (was_encrypted || needs_password || wrong_password || protected_module);
    }
};

bool inspect_ec_module_file(const std::string& path_utf8,
                            const std::string& password_utf8,
                            EcModuleSummary& out_summary,
                            std::string& out_error);

bool add_module_reference(eobjparse::Project& raw,
                          const std::string& ec_path_utf8,
                          const std::string& password_utf8,
                          std::string& out_error);

bool remove_module_reference(eobjparse::Project& raw,
                             size_t mod_index,
                             std::string& out_error);

bool relocate_module_reference(eobjparse::Project& raw,
                               size_t mod_index,
                               const std::string& new_ec_path_utf8,
                               std::string& out_error);

// 为旧版 .ec 计算升级后的 ERT 副本路径（同目录 <stem>.ert.ec，保留原件不覆盖）
std::string derive_ert_module_output_path(const std::string& source_ec_path_utf8);

// 升级旧版 .ec 后更新工程模块引用（若原引用带 `$` 前缀且新文件仍在工程目录，则保留 `$` 相对写法）
bool update_upgraded_module_reference(eobjparse::Project& raw,
                                      size_t mod_index,
                                      const std::string& new_ec_disk_path_utf8,
                                      const std::string& project_file_or_dir_utf8,
                                      std::string& out_error);

// 会话级加密 .ec 模块密码缓存与编译透传解析
std::string normalize_module_password_key(std::string_view path_or_name);
void remember_module_password(IdeProjectDoc& doc,
                              std::string_view ec_path_utf8,
                              std::string_view password_utf8);
std::string lookup_module_password(const IdeProjectDoc& doc,
                                   std::string_view ec_path_utf8,
                                   std::string_view mod_name_utf8 = {});
std::string resolve_build_password(const IdeProjectDoc& doc);
std::vector<std::pair<std::string, std::string>> resolve_build_module_passwords(const IdeProjectDoc& doc);

// 切换所引用易模块的「继续公开」标志（ModuleRecord::flags & 1，对齐 easycl/module_compile.cpp）
bool set_module_reexport(IdeProjectDoc& doc,
                         size_t mod_index,
                         bool reexport,
                         std::string* out_error = nullptr);

struct ModuleRefreshResult {
    bool            changed = false;        // 磁盘文件大小/时间戳或模块名变更时为 true
    bool            needs_password = false; // 磁盘 .ec 需要访问密码（A0012）
    bool            wrong_password = false; // 提供的或缓存的密码不正确（A0013）
    EcModuleSummary summary;
};

// 收集易模块搜索目录（环境变量 EASYCORE_MODULE_PATH/EASYC_MODULE_PATH > 配置 module_dirs > 工具链 ecom）
std::vector<std::string> collect_module_search_dirs(
    const std::vector<std::string>& configured_module_dirs = {});

// 解析工程中记录的易模块路径（含原版 `$` 前缀如 `$精易模块.ec`），与 easycl LoadModules 搜索顺序一致：
// 非 `$` 绝对路径 -> 工程同目录（按文件名与相对路径）-> 模块库搜索目录；未找到返回空串。
std::string resolve_module_reference_path(
    std::string_view recorded_path_utf8,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs = {});

// 从磁盘重新读取已引用的 .ec 易模块并更新文件戳、模块名与会话密码缓存
bool refresh_module_reference(IdeProjectDoc& doc,
                              size_t mod_index,
                              const std::string& password_utf8,
                              ModuleRefreshResult& out_result,
                              std::string& out_error,
                              const std::vector<std::string>& configured_module_dirs = {});

// 同步已引用易模块的公开声明签名桩（类型/类/方法/子程序/全局/DLL/常量），
// 用于打开旧 .e（ranges 为空）或 .eproj（PASS 1.5 仅含部分类型桩）后补全完整模块桩。
bool sync_module_reference_stubs_from_disk(
    eobjparse::Project& raw,
    size_t mod_index,
    const std::string& resolved_ec_path_utf8,
    const std::string& password_utf8 = {},
    bool* out_changed = nullptr);

void sync_missing_module_stubs(
    eobjparse::Project& raw,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs = {},
    bool force_upgrade_partial = false);

// 真实图片与声音二进制资源表（存于程序资源段 0x04 的 ResourceConstant 集合）
struct BinaryResourceItem {
    uint32_t               id = 0;
    edk::ids::ResourceKind kind = edk::ids::ResourceKind::Picture;
    std::string            name;
    std::string            remark;
    bool                   is_public = false;
    std::vector<uint8_t>   data;
};

// 返回图片/声音/二进制资源的纯载荷字节视图（已剥离 .e 资源段中的 [u32 len] 前缀）
inline std::span<const uint8_t> binary_resource_payload_span(
    const eobjparse::sections::ResourceConstant& c) noexcept {
    if (c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Binary) {
        return {c.decodedValue.binary.data(), c.decodedValue.binary.size()};
    }
    const uint8_t* p = c.rawValue.data();
    const size_t n = c.rawValue.size();
    if (p && n >= 4u) {
        const uint32_t declared =
            static_cast<uint32_t>(p[0]) |
            (static_cast<uint32_t>(p[1]) << 8u) |
            (static_cast<uint32_t>(p[2]) << 16u) |
            (static_cast<uint32_t>(p[3]) << 24u);
        if (declared == n - 4u) {
            return {p + 4u, n - 4u};
        }
    }
    return {p, n};
}

std::vector<BinaryResourceItem> list_binary_resources(const eobjparse::Project& raw,
                                                      edk::ids::ResourceKind kind);

std::vector<BinaryResourceItem> list_all_binary_resources(const eobjparse::Project& raw);

bool upsert_binary_resource(eobjparse::Project& raw,
                            const BinaryResourceItem& item,
                            uint32_t& out_id,
                            std::string& out_error);

bool delete_binary_resource(eobjparse::Project& raw,
                            uint32_t res_id,
                            std::string& out_error);

const char* detect_binary_resource_format(const uint8_t* data,
                                          size_t size,
                                          edk::ids::ResourceKind kind) noexcept;

// 工程配置辅助（DLG 281 程序配置：备注拆分拼接 / .ico 图标读写 / 编译插件校验 / 易模块编译密码 / 源程序加密密码）
inline constexpr std::string_view kProgramRemarkSeparator = "\r\n@备注:\r\n";
inline constexpr size_t kMaxModulePasswordHintChars = 500u;
inline constexpr size_t kMaxModulePasswordHintBytes = 1024u;

size_t count_utf8_codepoints(std::string_view utf8) noexcept;

void split_program_description_and_remark(std::string_view combined,
                                          std::string& out_description,
                                          std::string& out_remark);

std::string join_program_description_and_remark(std::string_view description,
                                                std::string_view remark);

bool validate_ico_bytes(const uint8_t* data,
                        size_t size,
                        uint16_t* out_image_count = nullptr,
                        std::string* out_error = nullptr);

bool load_project_icon_from_file(const std::string& ico_path_utf8,
                                 eobjparse::bytes& out_icon_bytes,
                                 std::string& out_error);

std::string format_project_icon_summary(const eobjparse::bytes& icon_bytes);

bool validate_compiler_plugin_name(std::string_view plugin_utf8,
                                   eobjparse::text::Charset charset,
                                   std::string& out_error);

bool apply_module_protection_change(eobjparse::Project& raw,
                                    std::string_view old_password_utf8,
                                    std::string_view new_password_utf8,
                                    std::string_view confirm_password_utf8,
                                    bool change_password,
                                    std::string_view hint_utf8,
                                    std::string& out_error);

bool apply_source_password_change(IdeProjectDoc& doc,
                                  std::string_view old_password_utf8,
                                  std::string_view new_password_utf8,
                                  std::string_view confirm_password_utf8,
                                  bool change_password,
                                  std::string& out_error);

// 通过 eobjparse 权威前端加载磁盘 .e / .ec 工程文件（支持加密 WTLE 探测与密码解锁）
bool load_project_from_file(const std::string& path_utf8,
                            const std::string& password_utf8,
                            IdeProjectDoc& out_doc,
                            std::string& out_error,
                            LoadProjectInfo* out_info = nullptr);

// 构造可被 easycl 直接编译的标准空白工程（Windows 窗口/控制台/DLL/模块、Linux 控制台/模块）
// entry_preference: 仅对 Windows 窗口程序生效（1 = 通过“_启动窗口”启动，2 = 通过“_启动子程序”启动）
bool create_new_project(ProjectTemplateKind kind,
                        const std::string& project_name_utf8,
                        const CoreLibraryMeta& core_meta,
                        IdeProjectDoc& out_doc,
                        uint32_t entry_preference = 1u);

// 写出标准 Easy 移动原生工程目录脚手架（<name>.eproj + src/主页面.win.ez + src/主页面.ui.ez）
bool scaffold_mobile_native_project_dir(eobjparse::sections::CompileTarget target,
                                        const std::string& project_name_utf8,
                                        const std::filesystem::path& project_dir,
                                        std::filesystem::path& out_manifest_path,
                                        std::string& out_error);

// 生成指定移动原生页面的默认 `@后端: mobile` .ui.ez 源码
std::string default_mobile_page_ui_ez(eobjparse::sections::CompileTarget target,
                                      const std::string& project_name_utf8,
                                      const std::string& page_name_utf8,
                                      bool is_main_page = true);

// 在移动原生工程中插入一个新页面（自动创建 Form + 配对程序集 + 默认 .ui.ez 源码）
bool insert_new_mobile_page(IdeProjectDoc& doc,
                            std::string& out_page_name,
                            size_t& out_form_idx,
                            size_t& out_asm_idx);

// 将设计器活体窗体（位置、尺寸、锁定态、新增组件、ITF_GET_ALL_PROPERTY_DATA 属性流）同步回 eobjparse::Project
bool sync_form_units_to_project(IdeProjectDoc& doc,
                                size_t form_index,
                                const std::vector<FormUnitSnapshot>& units,
                                std::string& out_error);

// 写出原始字节流（不修改 doc.path_utf8 / doc.dirty，供构建快照与另存为共用）
bool write_project_snapshot(const IdeProjectDoc& doc,
                            const std::string& out_path_utf8,
                            std::string& out_error);

// 原子保存工程到磁盘（写临时文件 -> 可选回读自校验 -> 可选生成 .bak -> 原子替换，更新 doc.path_utf8 / file_sha256 / dirty=false）
bool save_project_to_file(IdeProjectDoc& doc,
                          const std::string& path_utf8,
                          std::string& out_error,
                          const SaveProjectOptions& options = {},
                          SaveProjectStats* out_stats = nullptr);

// 解析 easy_migrate 的 JSON/文本输出为面向用户的可读诊断摘要
struct MigrationDiagnosticIssue {
    std::string severity;
    std::string message;
    std::string handler;
    uint32_t    offset = 0;
    bool        has_offset = false;
    std::string display_line;
};

struct MigrationDiagnosticSummary {
    bool                                  parsed_json = false;
    std::string                           status;
    uint64_t                              restored = 0;
    uint64_t                              pending = 0;
    std::string                           top_error;
    std::vector<MigrationDiagnosticIssue> issues;
    std::vector<std::string>              plain_lines;
    std::string                           summary_line;
};

MigrationDiagnosticSummary parse_migration_diagnostic(std::string_view raw_output_utf8);

// 仅在用户确认后调用。备份原件，重建受影响子程序的索引并保留语句及编码。
bool repair_and_save_source_statement_indices(IdeProjectDoc& doc,
                                              std::string& out_error,
                                              SaveProjectStats& out_stats);

// ---- VS 风格跨页/跨程序集导航历史栈（Alt+← 后退 / Alt+→ 前进） -------------
struct IdeNavLocation {
    std::string tab_key;       // 如 "code:main" / "code:asm:1" / "code:globals" / "form:0"
    int32_t     asm_index = -1;
    int32_t     form_index = -1;
    uint32_t    unit_id = 0;
    int32_t     row = -1;
    int32_t     col = 0;

    bool valid() const noexcept { return !tab_key.empty() || form_index >= 0; }
    bool same_spot(const IdeNavLocation& o) const noexcept {
        return tab_key == o.tab_key && asm_index == o.asm_index &&
               form_index == o.form_index && unit_id == o.unit_id && row == o.row;
    }
};

class IdeNavHistory {
public:
    static constexpr size_t kMaxEntries = 64u;

    void clear() { back_.clear(); forward_.clear(); }
    bool can_go_back() const noexcept { return !back_.empty(); }
    bool can_go_forward() const noexcept { return !forward_.empty(); }
    size_t back_size() const noexcept { return back_.size(); }
    size_t forward_size() const noexcept { return forward_.size(); }

    void push_before_jump(const IdeNavLocation& loc) {
        if (!loc.valid()) return;
        if (!back_.empty() && back_.back().same_spot(loc)) {
            forward_.clear();
            return;
        }
        back_.push_back(loc);
        if (back_.size() > kMaxEntries) back_.erase(back_.begin());
        forward_.clear();
    }

    bool go_back(const IdeNavLocation& current, IdeNavLocation& out_target) {
        const IdeNavLocation cur_copy = current;
        while (!back_.empty() && cur_copy.valid() && back_.back().same_spot(cur_copy)) {
            back_.pop_back();
        }
        if (back_.empty()) return false;
        out_target = std::move(back_.back());
        back_.pop_back();
        if (cur_copy.valid() && (forward_.empty() || !forward_.back().same_spot(cur_copy))) {
            forward_.push_back(cur_copy);
            if (forward_.size() > kMaxEntries) forward_.erase(forward_.begin());
        }
        return true;
    }

    bool go_forward(const IdeNavLocation& current, IdeNavLocation& out_target) {
        const IdeNavLocation cur_copy = current;
        while (!forward_.empty() && cur_copy.valid() && forward_.back().same_spot(cur_copy)) {
            forward_.pop_back();
        }
        if (forward_.empty()) return false;
        out_target = std::move(forward_.back());
        forward_.pop_back();
        if (cur_copy.valid() && (back_.empty() || !back_.back().same_spot(cur_copy))) {
            back_.push_back(cur_copy);
            if (back_.size() > kMaxEntries) back_.erase(back_.begin());
        }
        return true;
    }

private:
    std::vector<IdeNavLocation> back_;
    std::vector<IdeNavLocation> forward_;
};

// 计算每个程序集/类模块在左侧「程序」树中的可见性：
// 隐藏由 moduleRecords 覆盖的易模块声明桩（ID 区间命中或程序集表连续区间命中）、
// __HIDDEN_TEMP_MOD__ 及隐藏类壳 (classFlags & 2)，保留全部非模块用户类模块（无论是否指定基类）。
inline std::vector<uint8_t> compute_program_tree_assembly_visibility(const eobjparse::Project& raw) {
    const auto& assemblies = raw.program.assemblies;
    std::vector<uint8_t> visible(assemblies.size(), 1u);
    for (const auto& module : raw.moduleRecords.modules) {
        for (const auto& range : module.ranges) {
            auto first = std::find_if(assemblies.begin(), assemblies.end(),
                                      [&](const auto& a) { return a.id == range.id; });
            if (first != assemblies.end() &&
                range.count <= static_cast<size_t>(assemblies.end() - first)) {
                const size_t base = static_cast<size_t>(first - assemblies.begin());
                for (uint32_t i = 0; i < range.count; ++i) {
                    visible[base + i] = 0u;
                }
            }
        }
    }
    for (size_t i = 0; i < assemblies.size(); ++i) {
        if (!visible[i]) continue;
        const auto& a = assemblies[i];
        if (a.name == "__HIDDEN_TEMP_MOD__" ||
            (a.IsClass() && (a.classFlags & 2u) != 0u) ||
            eobjparse::sections::ModuleCoversId(raw.moduleRecords, a.id)) {
            visible[i] = 0u;
        }
    }
    return visible;
}

} // namespace easycore_ide::core
