#pragma once

#include "edk_fne_host.hpp"
#include "icons.h"
#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_completion.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_workspace.h"

#include <algui/algui.hpp>
#include <algui/algui_decl.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};

struct IdeApp;
struct AiSubsystem;
struct AiSubsystemDeleter {
    void operator()(AiSubsystem* ptr) const noexcept;
};
struct DebugSubsystem;
struct DebugSubsystemDeleter {
    void operator()(DebugSubsystem* ptr) const noexcept;
};
struct IdeGitPanelState;

enum class TreeNodeKind : uint8_t {
    Generic = 0,
    Form,
    Assembly,
    PicResource,
    SoundResource,
    ModuleRef,
    Folder,
    ModuleSymbol,
    DataType,
    Subroutine,
    DllCommand,
};

struct TreeNode {
    int32_t      parent = -1;
    std::string  label;
    CompIcon     icon = CompIcon::Folder;
    int32_t      doc_tab = -1; // 0 = _启动窗口:1, 1 = 窗口程序集_启动窗口
    std::string  doc_key;      // 动态文档键: code:globals / code:datatypes / code:dll / code:constants / code:resources / code:asm:<N>
    int32_t      asm_index = -1;
    std::string  detail_text;  // 支持库节点详情（原版/MFC「提示」页完整多行文档）
    std::string  insert_text;  // 双击或右键复制/插入时的代码符号文本
    std::vector<int32_t> kids;
    TreeNodeKind node_kind = TreeNodeKind::Generic;
    int32_t      form_index = -1;
    uint32_t     res_id = 0;
    int32_t      mod_index = -1;
    bool         dim = false;
    uint32_t     folder_index = 0;    // EditFilter FolderGroup::index（1-based；仅 Folder 节点有效）
    bool         initial_expanded = true;
    std::string  lib_path;            // 支持库 .fne / 易模块 .ec 磁盘路径（供 EasyLibView 查看）
    // 结构化提示来源（表格显示时按真实元数据重建，不靠文本解析）
    int32_t      hint_kind = 0;       // 0 无；1 支持库根；2 命令；3 方法；4 数据类型；5 属性；6 子成员；7 事件；8 常量
    int32_t      hint_slot = 0;       // 支持库槽
    uint32_t     hint_id = 0;         // 命令编号 / 数据类型编号
    std::string  hint_name;           // 属性 / 事件 / 常量名
    std::string  hint_owner;          // 方法所属数据类型名
    int32_t      data_type_index = -1; // 自定义数据类型在 raw.program.dataTypes 中的下标
    uint32_t     handler_id = 0;       // 子程序/类方法在 raw.program.handlers 中的 ID
    int32_t      dll_cmd_index = -1;   // 动态库命令在 raw.program.dllCommands 中的下标
};

struct TreeModelData {
    std::vector<TreeNode> nodes;
    std::string           filter;

    int32_t add(int32_t parent, const char* text, CompIcon icon, int32_t tab = -1,
                const char* key = "", int32_t asm_idx = -1, const char* detail = "",
                const char* insert_txt = "", TreeNodeKind kind = TreeNodeKind::Generic,
                int32_t form_idx = -1, uint32_t res_id = 0, int32_t mod_idx = -1,
                uint32_t folder_idx = 0, bool init_expanded = true) {
        const int32_t id = static_cast<int32_t>(nodes.size());
        nodes.push_back(TreeNode{parent, text, icon, tab, key ? key : "", asm_idx,
                                 detail ? detail : "", insert_txt ? insert_txt : "", {},
                                 kind, form_idx, res_id, mod_idx, false, folder_idx, init_expanded});
        if (parent >= 0 && parent < id) nodes[static_cast<size_t>(parent)].kids.push_back(id);
        return id;
    }
};

struct DocTabInfo {
    enum class Kind { Form, Code, Diff };
    Kind        kind = Kind::Code;
    std::string key;
    std::string title;
    alg_widget  page =  0;
    alg_widget  editor =  0;
    int32_t     asm_index = -1;
    bool        dirty = false;
    int32_t     form_index = -1;
    uint32_t    form_id = 0;
    alg_widget  canvas =  0;
    bool        unsaved = false;
    alg_widget  nav_host =  0;
    alg_widget  nav_bottom_line =  0;
    alg_widget  nav_obj_cb =  0;
    alg_widget  nav_sub_cb =  0;
    std::shared_ptr<algui::DeclDoc> nav_doc;
    int32_t condition_row_count = -1;
    struct InactiveRange { int32_t first, last; std::string reason; };
    std::vector<InactiveRange> inactive_ranges;
    std::vector<uint32_t> design_selection; // 当前设计页中被选中的组件 ID
    enum class TargetVisibility { Normal, Hidden, WasActive };
    TargetVisibility target_visibility = TargetVisibility::Normal;
};

struct SearchHit {
    std::string tab_key;
    int32_t     asm_index = -1;
    int32_t     form_index = -1;
    uint32_t    unit_id = 0;
    int32_t     row = -1;
    int32_t     col = 0;
    std::string location;
    std::string line_text;
    std::string kind;
};

struct CodeSearchMatch {
    int32_t row = -1;
    int32_t col = 0;
    int32_t byte_start = 0;
    int32_t byte_len = 0;
};

struct IdeFindBarState {
    alg_widget host = 0;
    alg_widget toggle_btn = 0;
    alg_widget find_edit = 0;
    alg_widget replace_edit = 0;
    alg_widget count_lbl = 0;
    alg_widget btn_case = 0;
    alg_widget btn_word = 0;
    alg_widget btn_prev = 0;
    alg_widget btn_next = 0;
    alg_widget btn_close = 0;
    alg_widget btn_replace = 0;
    alg_widget btn_replace_all = 0;
    bool       visible = false;
    bool       replace_mode = false;
    bool       match_case = false;
    bool       whole_word = false;
    bool       syncing_text = false;
    bool       styled_light = false;
    bool       has_styled = false;
    bool       zero_hits = false;
    alg_widget bound_editor = 0;
    std::vector<CodeSearchMatch> matches;
    int32_t         cur_index = -1;
    CodeSearchMatch cur_match{};
    alg_spring      slide_spring{};
    alg_rect        last_anchor{};
    std::string     count_text;
};

struct IdeMigrationResult {
    std::string output;
    std::string report;
    std::string diagnostic;
    int32_t code = -1;
};

struct IdeModuleMigrationItemResult {
    size_t      mod_index = 0;
    std::string source_path;
    std::string output_path;
    std::string report_path;
    std::string diagnostic;
    int32_t     code = -1;
    bool        reused_existing = false;
};

struct IdeModuleMigrationBatchResult {
    std::vector<IdeModuleMigrationItemResult> items;
};

struct IdeEcStatusCacheEntry {
    uint64_t            file_size = 0;
    int64_t             mtime_ns = 0;
    bool                has_password = false;
    bool                loaded = false;
    bool                was_encrypted = false;
    bool                needs_password = false;
    bool                wrong_password = false;
    bool                protected_module = false;
    bool                has_pending_statements = false;
    core::EcRuntimeKind runtime_kind = core::EcRuntimeKind::Unknown;
};

struct IdeWindowContextMenu {
    alg_widget menu = 0;
    std::unordered_map<int32_t, std::function<void()>> actions;
};

struct IdeViewMenuCheckIds {
    int32_t std_tb = -1;
    int32_t build_tb = -1;
    int32_t align_tb = -1;
    int32_t statusbar = -1;
    int32_t work_dock = -1;
    int32_t status_dock = -1;
    int32_t work_and_status = -1;
    int32_t toolbox = -1;
    int32_t ai = -1;
    int32_t git = -1;
};

struct IdeBackdropGifFrame {
    alg_image image = 0;
    uint32_t  delay_ms = 100;
};

struct IdeAndroidSigningSession {
    std::string project, settings_hash, input;
};

struct IdeFneAsyncProbeItem {
    std::string     path_utf8;
    std::string     file_name;
    FneProbeOutcome outcome;
};

struct IdeFneAsyncProbeJob {
    uint64_t                       generation = 0;
    std::atomic<bool>              cancel{false};
    std::atomic<bool>              finished{false};
    std::atomic<int32_t>           total{0};
    std::atomic<int32_t>           done{0};
    std::mutex                     mtx;
    std::vector<IdeFneAsyncProbeItem> pending;
    std::thread                    worker;
};

struct MissingLibIssue {
    size_t      slot = 0;
    std::string name;
    std::string file;
    std::string guid;
    uint32_t    major = 0;
    uint32_t    minor = 0;
    std::string reason;
};

enum class ExactExpandTrigger : uint8_t {
    Space = 0,
    Enter,
    BlurCommit,
};

inline bool nav_location_is_form(const core::IdeNavLocation& loc) noexcept {
    return loc.form_index >= 0 || loc.tab_key.rfind("form:", 0) == 0;
}

enum IdeAccelCmd : uint32_t {
    IDE_CMD_TOGGLE_BP = 1001,
    IDE_CMD_COND_BP,
    IDE_CMD_EVAL_EXPR,
    IDE_CMD_CLEAR_ALL_BP,
    IDE_CMD_TOGGLE_BOOKMARK,
    IDE_CMD_F2_SMART,
    IDE_CMD_NEXT_BOOKMARK,
    IDE_CMD_PREV_BOOKMARK,
    IDE_CMD_FIND_NEXT,
    IDE_CMD_FIND_PREV,
    IDE_CMD_FOCUS_PROP,
    IDE_CMD_RUN_START,
    IDE_CMD_RUN_STOP,
    IDE_CMD_DEBUG_STEP_OVER,
    IDE_CMD_DEBUG_STEP_INTO,
    IDE_CMD_DEBUG_STEP_OUT,
    IDE_CMD_DEBUG_RUN_TO_CURSOR,
    IDE_CMD_BUILD_DYNAMIC,
    IDE_CMD_BUILD_STATIC,
    IDE_CMD_BUILD_STATIC_X64,
    IDE_CMD_BOOKMARK_JUMP_DLG,
    IDE_CMD_GOTO_DEF,
    IDE_CMD_CONTEXT_HELP,
    IDE_CMD_NEXT_ERROR,
    IDE_CMD_PREV_ERROR,
    IDE_CMD_PANEL_CONTEXT_MENU,
    IDE_CMD_PANEL_COPY,
    IDE_CMD_PANEL_SELECT_ALL,
    IDE_CMD_UNDO,
    IDE_CMD_REDO,
    IDE_CMD_NAV_BACK,
    IDE_CMD_NAV_FORWARD,
    IDE_CMD_PREV_SUB,
    IDE_CMD_NEXT_SUB,
    IDE_CMD_COMMENT_LINES,
    IDE_CMD_UNCOMMENT_LINES,
    IDE_CMD_GOTO_EXEC_ROW,
    IDE_CMD_INSERT_GLOBAL,
    IDE_CMD_INSERT_UNIT,
    IDE_CMD_FILE_NEW,
    IDE_CMD_FILE_SAVE,
    IDE_CMD_FILE_SAVE_AS,
    IDE_CMD_FILE_OPEN,
    IDE_CMD_TAB_CLOSE,
    IDE_CMD_TAB_NEXT,
    IDE_CMD_TAB_PREV,
    IDE_CMD_FIND,
    IDE_CMD_REPLACE,
    IDE_CMD_SWITCH_FORM_CODE,
    IDE_CMD_MENU_EDITOR,
    IDE_CMD_BRING_TO_FRONT,
    IDE_CMD_SEND_TO_BACK,
    IDE_CMD_FILE_EXIT,
    IDE_CMD_SEARCH_LIB_MODULE,
    IDE_CMD_SEARCH_GLOBAL,
    IDE_CMD_GLOBAL_REPLACE,
    IDE_CMD_MODULE_QUICK_DROPDOWN,
    IDE_CMD_SCREEN_COLOR_PICK,
    IDE_CMD_TOGGLE_WORK_DOCK,
    IDE_CMD_TOGGLE_STATUS_DOCK,
    IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK,
    IDE_CMD_TOGGLE_PROP_DOCK,
    IDE_CMD_TOGGLE_TOOLBOX_DOCK,
    IDE_CMD_VIEW_AI,
    IDE_CMD_VIEW_GIT,
    IDE_CMD_TOOLS_AI_SETTINGS,
    IDE_CMD_MENU_BAR_0,
    IDE_CMD_MENU_BAR_1,
    IDE_CMD_MENU_BAR_2,
    IDE_CMD_MENU_BAR_3,
    IDE_CMD_MENU_BAR_4,
    IDE_CMD_MENU_BAR_5,
    IDE_CMD_MENU_BAR_6,
    IDE_CMD_MENU_BAR_7,
    IDE_CMD_MENU_BAR_8,
    IDE_CMD_MENU_BAR_9,
};

struct ExtractedJumpSymbol {
    std::string display;    // 原始带前缀符号（如 "#常量1" / "&子程序1" / "obj.成员"）
    std::string bare;       // 纯标识符名
    std::string qualifier;  // 点号左侧限定名（如 "main"）
    bool is_const_ref = false;
    bool is_addr_of = false;
};

struct ResolvedDefTarget {
    enum class Kind {
        None,
        CurrentEditorRow,
        OpenCodeTabRow,
        ProjectTabKey,
        ProjectForm,
        DemoFormUnit,
        SdkCommand
    };
    Kind kind = Kind::None;
    int32_t tab_index = -1;
    int32_t row = -1;
    std::string tab_key;
    int32_t asm_index = -1;
    std::string target_decl_name;
    std::string parent_decl_name; // 用于自定义数据类型成员 (dt.member) 精准定位
    bool target_const_only = false;
    bool target_sub_only = false;
    size_t form_index = 0;
    uint32_t unit_id = 0;
    std::string unit_name;
    std::string status_label;
};

struct DebugDockSlots {
    alg_widget stk = 0;
    alg_widget var = 0;
    alg_widget wat = 0;
    alg_widget telemetry = 0;
};

struct ThemeWormSlot {
    std::string id;          // "__dark__", "__light__", "custom:<name>", or "__more__"
    std::string label;       // 标题栏紧凑显示文本（如 "暗" / "亮" / 方案短名 / "+2▾"）
    std::string full_name;   // 完整方案名（用于提示与调试）
    alg_color   accent_a{};  // 蠕虫胶囊渐变起色
    alg_color   accent_b{};  // 蠕虫胶囊渐变终色
    alg_color   swatch{};    // 自定义方案特征点色
    bool        is_custom = false;
    bool        is_more = false;
    bool        has_backdrop = false;
    bool        has_gif = false;
};

struct ThemeWormSwitcherState {
    uint32_t                   magic = 0;
    IdeApp*                    app = nullptr;
    std::vector<ThemeWormSlot> slots;
    int32_t                    active_idx = 0;
    int32_t                    hover_idx = -1;
    int32_t                    pressed_idx = -1;
    alg_spring                 lead{};
    alg_spring                 tail{};
    alg_color                  from_a{};
    alg_color                  from_b{};
    alg_color                  to_a{};
    alg_color                  to_b{};
    float                      color_t = 1.0f;
    float                      shimmer_timer = 0.0f;
    float                      shimmer_phase = 0.0f;
    bool                       springs_ready = false;
};

// 预览只更新当前代码页，不改工程、编辑器配置或其他标签页。
class CodeAppearancePreview {
public:
    explicit CodeAppearancePreview(alg_widget page) : page_(page) {}
    void update(IdeApp& app, const core::IdeEditorSettings& draft, bool light, bool colors = true);
    void close(IdeApp& app);

private:
    alg_widget page_;
    alg_image preview_image_ = 0;
    std::string preview_path_;
};

struct LiveCompletionScope {
    const eobjparse::sections::Assembly* assembly = nullptr;
    LiveEditorContext                    ctx;
    std::vector<std::string>             extra_storage;
    std::vector<std::string_view>        extra_views;
    core::CompletionRequest              req;
};

enum class CodeSync { Changes, Save, Build, Close };

} // namespace easycore_ide
