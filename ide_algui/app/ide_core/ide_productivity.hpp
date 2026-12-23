#pragma once

#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_project_store.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

//  1) 类成员一键生成访问方法（取XXX / 置XXX）

struct ClassAccessorGenResult {
    bool                     ok = false;
    int32_t                  getters_added = 0;
    int32_t                  setters_added = 0;
    int32_t                  skipped_existing = 0;
    std::vector<std::string> created_methods;
    std::string              error;
};

// 为指定类模块程序集中的一个（member_name 非空）或全部（member_name 为空）成员变量生成公开 取/置 访问方法，
// 自动跳过已存在同名方法，保留原始字段类型与数组标记，经 commit_assembly_source 原子写回工程。
bool generate_class_accessors(eobjparse::Project& proj,
                              size_t asm_index,
                              const SdkMetadataIndex& sdk,
                              std::string_view member_name_utf8,
                              bool gen_getter,
                              bool gen_setter,
                              ClassAccessorGenResult& out_result);

//  2) 批量导入资源（支持多文件与文件夹自动分类：图片 / 声音 / 文本常量 / 字节集常量）

enum class BatchResourceKind : uint8_t {
    Picture = 0,
    Sound = 1,
    TextConstant = 2,
    BinaryConstant = 3,
};

struct BatchResourcePlanItem {
    std::string       source_path_utf8;
    std::string       resource_name;
    BatchResourceKind kind = BatchResourceKind::BinaryConstant;
    uint64_t          size_bytes = 0;
    bool              selected = true;
};

struct BatchResourceImportSummary {
    int32_t                  pictures_added = 0;
    int32_t                  sounds_added = 0;
    int32_t                  constants_added = 0;
    int32_t                  failed = 0;
    std::vector<std::string> imported_names;
    std::vector<std::string> errors;
};

// 将若干文件路径或目录展开为待导入资源清单（自动按扩展名分类、规范化易语言标识符名称并避开工程重名）
std::vector<BatchResourcePlanItem> plan_batch_resource_import(
    const eobjparse::Project& proj,
    const std::vector<std::string>& paths_or_dirs_utf8,
    std::string_view name_prefix_utf8 = {},
    bool recursive = false);

// 执行批量导入并将结果写入工程资源段（图片/声音调用 upsert_binary_resource，常量直接追加 ResourceConstant）
bool execute_batch_resource_import(
    eobjparse::Project& proj,
    const std::vector<BatchResourcePlanItem>& plan,
    BatchResourceImportSummary& out_summary);

//  3) 整体搜索替换（跨全部程序集预览与批量勾选替换）

struct GlobalReplaceQuery {
    std::string find_text;
    std::string replace_text;
    bool        match_case = false;
    bool        whole_word = false;
    int32_t     scope = 0; // 0 = 全部程序集, 1 = 仅窗口程序集, 2 = 仅普通/类程序集
    bool operator==(const GlobalReplaceQuery&) const = default;
};

struct GlobalReplaceHit {
    size_t      asm_index = 0;
    std::string asm_name;
    int32_t     line_number = 0; // 1-based line in formatted assembly source
    int32_t     match_count = 0;
    std::string before_line;
    std::string after_line;
    bool        checked = true;
};

struct GlobalReplaceApplyResult {
    int32_t                  assemblies_modified = 0;
    int32_t                  lines_modified = 0;
    int32_t                  occurrences_replaced = 0;
    std::vector<size_t>      modified_asm_indices;
    std::vector<std::string> errors;
};

std::vector<GlobalReplaceHit> collect_global_replace_hits(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const GlobalReplaceQuery& query);

bool apply_global_replace_hits(
    eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const GlobalReplaceQuery& query,
    const std::vector<GlobalReplaceHit>& hits,
    GlobalReplaceApplyResult& out_result);

//  4) 自动滚动历史备份（定时/编译前/手动快照 + 滚动裁剪 + 列表枚举）

struct BackupSnapshotInfo {
    std::string path_utf8;
    std::string file_name;
    std::string timestamp_label; // "YYYY-MM-DD HH:MM:SS"
    std::string reason;          // "autosave" / "prebuild" / "manual"
    uint64_t    size_bytes = 0;
};

std::string resolve_project_backup_dir(const std::string& project_path_utf8,
                                       const std::string& settings_path_override_utf8 = {});

bool create_rolling_project_backup(const IdeProjectDoc& doc,
                                   int32_t keep_count,
                                   std::string_view reason_tag,
                                   std::string& out_backup_path_utf8,
                                   std::string* out_error = nullptr,
                                   const std::string& settings_path_override_utf8 = {});

std::vector<BackupSnapshotInfo> list_project_backups(
    const std::string& project_path_utf8,
    const std::string& settings_path_override_utf8 = {});

//  5) 组件模板收藏箱（widget_presets.json 持久化）

struct WidgetPresetItem {
    std::string id;
    std::string name;
    std::string category = "常用模板";
    std::string widget_type;   // 如 "button" / "lunar_date_box" / "container"
    int32_t     width = 120;
    int32_t     height = 36;
    std::string json_snippet;  // 节点 JSON 片段（含 style/text/props）
    std::string style_css;     // 可选附加 CSS 规则
};

std::string resolve_widget_presets_path(const std::string& settings_path_override_utf8 = {});
std::vector<WidgetPresetItem> default_widget_presets();
std::vector<WidgetPresetItem> load_widget_presets(const std::string& path_override_utf8 = {});
bool save_widget_presets(const std::vector<WidgetPresetItem>& items,
                         std::string* out_error = nullptr,
                         const std::string& path_override_utf8 = {});

//  6) 常量多行 / JSON 增强格式化与校验（基于 yyjson）

bool format_json_text(std::string_view input_utf8,
                      bool minify,
                      std::string& out_formatted_utf8,
                      std::string& out_error_utf8);

//  7) 函数参数占位自动填充 & Tab 参数槽位跳转

// 根据参数名列表构造形如 " (提示信息, 按钮, 窗口标题)" 的占位调用串，并返回第 1 个参数的选中区间（相对起点偏移）
std::string build_param_placeholder_suffix(const std::vector<std::string>& param_names,
                                           int32_t& out_first_sel_start,
                                           int32_t& out_first_sel_end);

// 在单行易语言语句中定位光标所在的调用括号 (...) / （...），返回下一个（或 Shift+Tab 上一个）参数的字节选区 [sel_start, sel_end]
bool find_next_param_slot(std::string_view line_utf8,
                          int32_t caret_byte,
                          bool backwards,
                          int32_t& out_sel_start,
                          int32_t& out_sel_end);

//  8) 鼠标手势识别器（右键拖拽轨迹 -> 规范化方向序列与动作）

enum class MouseGestureAction : uint8_t {
    None = 0,
    NavigateBack,     // ← 后退导航
    NavigateForward,  // → 前进导航
    ToggleDesignCode, // ↑ 切换设计/代码页
    RunDebug,         // ↓ 调试运行 (F5)
    CloseActiveTab,   // ↓→ 关闭当前标签页
    PrevTab,          // ↑← 切到上一个标签页
    NextTab,          // ↑→ 切到下一个标签页
};

struct MouseGestureResult {
    std::string        pattern;      // 如 "L" / "R" / "DR"
    std::string        display_name; // 如 "← 后退导航"
    MouseGestureAction action = MouseGestureAction::None;
};

class MouseGestureRecognizer {
public:
    void begin(float x, float y) noexcept;
    void add_point(float x, float y);
    bool exceeded_threshold() const noexcept { return total_dist_ >= 36.0f; }
    MouseGestureResult evaluate() const;
    void reset() noexcept;

    const std::vector<std::pair<float, float>>& trail() const noexcept { return points_; }

private:
    std::vector<std::pair<float, float>> points_;
    float                                last_seg_x_ = 0.0f;
    float                                last_seg_y_ = 0.0f;
    float                                total_dist_ = 0.0f;
    std::string                          dirs_;
};

} // namespace easycore_ide::core
