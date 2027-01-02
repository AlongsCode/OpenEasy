#pragma once
#include "ec_core/ec_formatter.h"
#include "edk_fne_host.hpp"
#include "../fne_bridge/fne_prop_codec.hpp"
#include "icons.h"
#include "ide_app_types.hpp"
#include "ide_hint_table.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_lib_hint.hpp"
#include "ide_core/ide_lib_trust.hpp"
#include "ide_core/ide_libmeta_adapter.hpp"
#include "ide_core/ide_plugin_contributes.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_productivity.hpp"
#include "ide_workspace.h"
#include "panels_decl.h"
#include "platform/ec_platform.h"
#include "platform/ec_platform_cpp.h"
#include "theme.h"
#include "title_theme.h"
#include "toolbar_icons.h"
#include "dialog_host.h"
#include "ide_designer_subsystem.hpp"

#include <algui/algui.hpp>
#include <algui/algui_decl.hpp>
#include <algui/algui_dock.h>
#include <algui/algui_extras.hpp>
#include <eobjparse/crypto/wtle.hpp>
#include <eobjparse/text.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <string>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

struct IdeApp {
    using MigrationResult = IdeMigrationResult;
    using ModuleMigrationItemResult = IdeModuleMigrationItemResult;
    using ModuleMigrationBatchResult = IdeModuleMigrationBatchResult;
    using EcStatusCacheEntry = IdeEcStatusCacheEntry;
    using WindowContextMenu = IdeWindowContextMenu;
    using ViewMenuCheckIds = IdeViewMenuCheckIds;
    using BackdropGifFrame = IdeBackdropGifFrame;
    using AndroidSigningSession = IdeAndroidSigningSession;
    using FneAsyncProbeItem = IdeFneAsyncProbeItem;
    using FneAsyncProbeJob = IdeFneAsyncProbeJob;

    UniversalDesign universal;
    alg_engine engine =  0;
    alg_window window =  0;
    alg_widget root_col =  0;
    alg_widget dock =  0;
    alg_widget menu_bar =  0;
    alg_widget module_quick_btn = 0;
    std::shared_ptr<void> module_quick_state;
    std::shared_ptr<void> res_preview_state;
    alg_widget theme_switch =  0;
    alg_widget theme_worm =  0;
    std::string last_builtin_dark_scheme;
    alg_widget statusbar =  0;

    // Dock 槽
    alg_widget slot_std_tb =  0;
    alg_widget slot_build_tb =  0;
    alg_widget slot_align_tb =  0;
    alg_widget std_toolbar =  0;
    alg_widget align_toolbar =  0;
    alg_widget build_cfg_cb =  0;
    alg_widget build_arch_cb =  0;
    alg_widget build_run_btn =  0;
    alg_widget build_compile_btn =  0;
    alg_image  build_run_icon_dark =  0;
    alg_image  build_run_icon_light =  0;
    alg_image  build_comp_icon_dark =  0;
    alg_image  build_comp_icon_light =  0;
    std::vector<std::string> build_cfg_labels;
    std::vector<std::string> build_arch_labels;
    core::BuildMode          build_toolbar_mode = core::BuildMode::Debug;
    eobjparse::sections::CompileConditions preview_conditions;
    bool                     build_bar_syncing = false;
    alg_widget locate_obj_cb =  0;
    alg_widget locate_sub_cb =  0;
    std::vector<std::string> locate_obj_labels;
    std::vector<std::string> locate_obj_keys;
    std::vector<int32_t>     locate_obj_asm_idx;
    std::vector<std::string> locate_sub_labels;
    std::vector<int32_t>     locate_sub_rows;
    bool                     locate_sub_is_events = false;
    size_t                   locate_sub_unit_idx = 0;
    std::vector<core::UnitEventOption> locate_sub_events;
    bool locate_syncing = false;
    alg_widget slot_docs =  0;
    alg_widget slot_lib =  0;
    alg_widget slot_prog =  0;
    alg_widget slot_prop =  0;
    alg_widget slot_toolbox =  0;
    alg_widget slot_hint =  0;
    alg_widget slot_errors =  0;
    alg_widget slot_output =  0;
    alg_widget slot_sym =  0;
    std::vector<std::function<void()>> deferred_ui_tasks;
    std::future<MigrationResult> migration;
    std::shared_ptr<core::IdeProjectDoc> migration_fallback_doc;
    std::future<ModuleMigrationBatchResult> module_migration;
    std::function<void()> module_migration_on_done;
    std::unordered_map<std::string, EcStatusCacheEntry> ec_status_cache;

    // 核心工作区控件
    alg_widget docs_host =  0;
    alg_widget doc_tabs =  0;
    alg_widget welcome_panel =  0;
    alg_widget no_doc_panel =  0;
    alg_widget welcome_recent_list =  0;
    alg_widget welcome_path = 0;
    alg_widget welcome_path_warn = 0;
    alg_widget welcome_tpl = 0;
    alg_widget welcome_cat_tree = 0;
    alg_widget welcome_tpl_desc = 0;
    TreeModelData welcome_cats;
    std::vector<int32_t> welcome_tpl_visible;
    std::vector<std::string> welcome_recent_paths;
    alg_widget form_page =  0;
    alg_widget designer_canvas =  0;
    alg_widget native_host =  0;
    alg_widget code_editor =  0;
    alg_widget out_auto_clear = 0;

    // 面板控件句柄
    alg_widget prog_tree =  0;
    alg_widget prog_search =  0;
    alg_widget lib_tree =  0;
    alg_widget lib_search =  0;
    alg_widget prop_target =  0;
    alg_widget prop_grid =  0;
    alg_widget tb_list =  0;
    alg_widget hint_memo =  0;
    alg_widget hint_table_view = 0;
    alg_widget hint_table_overlay = 0;
    std::string hint_raw_text; // 最近一次提示文本（UTF-8），表格模式数据源
    core::HintTableDoc hint_doc; // 最近一次提示的真实结构表格文档（空则回退文本解析）
    alg_widget err_list =  0;
    alg_widget err_search =  0;
    alg_widget err_scope_cb =  0;
    alg_widget err_btn_e =  0;
    alg_widget err_btn_w =  0;
    alg_widget err_btn_m =  0;
    alg_widget out_console =  0;
    alg_widget sym_list =  0;
    alg_widget sym_summary_lbl =  0;
    alg_widget grid_cell_tip =  0;
    float      err_file_natural_w = 168.0f;
    float      err_msg_natural_w = 200.0f;
    bool       err_col_metrics_dirty = true;

    std::vector<algui::DeclDoc> decl_docs;
    std::vector<alg_widget>    popup_menus;
    alg_widget                 ctx_menu = 0;
    std::unordered_map<int32_t, std::function<void()>> ctx_actions;
    std::unordered_map<alg_window, WindowContextMenu> win_ctx_menus;
    std::vector<std::string>   recent_files;
    alg_widget                 recent_menu = 0;
    alg_widget                 view_menu = 0;
    int32_t                    view_menu_grid_id = -1;
    int32_t                    view_menu_tray_id = -1;
    ViewMenuCheckIds           view_menu_checks;
    std::string                default_dock_layout_json;
    alg_widget                 run_menu = 0;
    int32_t                    run_menu_start_id = -1;
    alg_widget                 insert_menu = 0;
    int32_t                    insert_form_id = -1;
    int32_t                    insert_page_id = -1;
    alg_widget                 build_menu = 0;
    int32_t                    build_menu_epk_id = -1;
    int32_t                    build_menu_android_id = -1;
    alg_widget                 tools_menu = 0;
    std::unordered_map<int32_t, std::function<void()>> prog_menu_actions;
    std::unordered_map<alg_widget, std::unordered_map<int32_t, std::function<void()>>> top_menu_actions;
    std::vector<std::pair<alg_widget, int32_t>> edit_menu_items;
    bool                       suppress_mru_persist = false;
    std::vector<alg_image>     icons;
    std::vector<alg_image>     icons_light;
    alg_image                  toolbar_atlas =  0;
    alg_image                  code_backdrop = 0;
    std::string                code_backdrop_path;
    std::vector<BackdropGifFrame> code_backdrop_frames;
    size_t                        code_backdrop_frame_idx = 0;
    alg_timer                     code_backdrop_timer = 0;
    std::vector<std::pair<int32_t, int32_t>> std_tb_icon_slots;
    std::vector<std::pair<int32_t, int32_t>> align_tb_icon_slots;
    TreeModelData               prog_model;
    TreeModelData               lib_model;
    bool                        prog_tree_binding = false;
    // 仅本次会话有效的程序树展开状态（不写入工程文件；每次打开工程清空，默认全收缩）
    std::unordered_set<std::string> prog_tree_expanded;
    // 恢复上次工作区页签期间禁止回写，避免半恢复状态覆盖 workspace.json
    bool                        restoring_workspace_tabs = false;

    // 实时联动状态
    bool light_theme = false;
    core::IdeEditorSettings editor_settings;
    core::IdeGeneralSettings general_settings;
    core::IdeSupportLibSettings support_lib_settings;
    std::unordered_map<std::string, core::IdeLibCacheEntry> lib_meta_cache;
    core::OfficialLibManifest official_lib_manifest;
    int32_t form_x = 20, form_y = 18, form_w = 360, form_h = 236;
    std::string form_title = "_启动窗口";
    bool show_grid = true;
    bool toolbox_visible_pref = true;
    bool enc_gb18030 = false;
    bool eol_crlf = false;
    bool filter_err = true, filter_warn = true, filter_msg = true;
    int32_t err_scope_mode = 0; // 0=整个解决方案, 1=当前文档
    bool suppress_err_select_jump = false;
    bool decl_zero_diag = true;

    EdkFneHost      fne_host;
    alg_image       designer_frame_img = 0;
    int32_t         active_form_index = 0;
    std::string     fne_init_error;
    size_t          selected_live_unit = 0;
    std::vector<size_t>          selected_live_units;
    std::unordered_set<uint32_t> locked_unit_ids;
    std::unordered_map<uint32_t, core::DesignerUndoStack> designer_undo;
    std::string                  armed_tool_name;
    uint32_t                     armed_tool_data_type = 0;
    std::vector<FnePropertyItem> live_props;
    bool                         prop_grid_multi_mode = false;
    std::vector<std::string>     prop_target_labels;
    bool                         prop_target_syncing = false;
    std::vector<ToolboxItemDef>  toolbox_items;
    std::vector<int32_t>         visible_toolbox_indices;
    int32_t                      toolbox_drop_seq = 0;

    // 文档、工程模型、元数据与构建/调试会话
    std::vector<DocTabInfo>           doc_list;
    core::IdeProjectDoc               project_doc;
    core::SdkMetadataIndex            sdk_meta;
    easy_libmeta::LibraryMetaCatalog  meta_catalog;
    bool                              has_loaded_project = false;
    bool                              safe_view_only = false;
    bool                              empty_workspace = false;
    std::vector<core::BuildDiagnostic> build_diagnostics;
    std::vector<size_t>               visible_diag_indices;
    std::vector<SearchHit>            global_search_hits;
    core::IdeRunSession               run_session;
    core::AndroidBuildSession         android_build;
    AndroidSigningSession             android_signing;
    alg_timer                         auto_save_timer = 0;
    int32_t                           auto_save_timer_minutes = 0;

    // 后台沙盒异步探测 .fne 元数据
    uint64_t                                       fne_probe_gen = 0;
    alg_timer                                      fne_probe_timer = 0;
    std::shared_ptr<FneAsyncProbeJob>              fne_probe_job;
    std::vector<std::shared_ptr<FneAsyncProbeJob>> fne_probe_retiring;
    int32_t                                        fne_probe_ok = 0;
    int32_t                                        fne_probe_fail = 0;
    bool                                           fne_probe_cache_dirty = false;
    std::function<void()>                          lib_config_refresh_cb;

    // 后台异步 easycl 语义实时检查（防抖 + 令牌取消，不阻塞 UI 线程）
    struct LiveCheckWorker;
    std::shared_ptr<LiveCheckWorker>               live_check_worker;

    // 后台异步桌面编译（避免大型工程编译阻塞 UI 线程）
    struct DesktopBuildWorker;
    std::shared_ptr<DesktopBuildWorker>            desktop_build_worker;

    // 后台支持库 Tier-2 插件工具异步执行宿主生命周期守卫
    struct PluginToolHostState;
    std::shared_ptr<PluginToolHostState>           plugin_tool_host;

    // 鼠标手势跟踪状态（右键拖拽 >=36px 执行导航/标签/切换动作，不影响普通右键菜单）
    alg_timer                                      gesture_timer = 0;
    core::MouseGestureRecognizer                   gesture_recognizer;
    bool                                           gesture_tracking = false;
    bool                                           gesture_rbtn_was_down = false;
    ec::core::TrustRegistry           trust_registry;
    IntelliSenseOverlay               intellisense;
    SignatureHelpOverlay              sig_help;
    HoverTipOverlay                   hover_tip;
    std::string                       last_find_query;
    std::string                       last_replace_text;
    uint32_t                          last_find_flags = ALG_FR_DOWN;
    std::vector<std::string>          recent_search_queries;
    IdeFindBarState                   find_bar;
    bool                              dock_work_visible = true;
    bool                              dock_status_visible = true;
    int32_t                           last_code_tab_index = 1;
    int32_t                           last_caret_row = -1;
    int32_t                           last_caret_col = -1;
    int32_t                           last_caret_param_idx = -1;
    bool                              last_caret_param_label = false;
    std::string                       last_caret_param_callee;
    bool                              skip_next_caret_overlay = false;
    core::IdeNavHistory               nav_history;
    alg_spring                        err_search_w{};
    bool                              err_search_focused = false;
    alg_spring                        err_badge_pulse{};
    size_t                            last_err_count = 0;
    std::unique_ptr<AiSubsystem, AiSubsystemDeleter>             ai;
    std::unique_ptr<DebugSubsystem, DebugSubsystemDeleter>       dbg;
    std::unique_ptr<DesignerSubsystem, DesignerSubsystemDeleter> designer;
    std::shared_ptr<IdeGitPanelState>                            git_panel;

    alg_widget active_code_editor() const {
        if (empty_workspace || !doc_tabs) return 0;
        const int32_t sel = algui_tab_selected(doc_tabs);
        if (sel < 0 || sel >= algui_tab_count(doc_tabs) ||
            (algui_tab_page_flags(doc_tabs, sel) & ALGUI_TAB_ITEM_HIDDEN) != 0u) {
            return 0;
        }
        if (static_cast<size_t>(sel) < doc_list.size() &&
            doc_list[static_cast<size_t>(sel)].editor != 0) {
            return doc_list[static_cast<size_t>(sel)].editor;
        }
        return code_editor;
    }

    const eobjparse::sections::Assembly* active_assembly() const {
        if (empty_workspace || !has_loaded_project) return nullptr;
        const auto& asms = project_doc.raw.program.assemblies;
        const int32_t sel = doc_tabs ? algui_tab_selected(doc_tabs) : -1;
        if (sel >= 0 && static_cast<size_t>(sel) < doc_list.size()) {
            const int32_t asm_idx = doc_list[static_cast<size_t>(sel)].asm_index;
            if (asm_idx >= 0 && static_cast<size_t>(asm_idx) < asms.size())
                return &asms[static_cast<size_t>(asm_idx)];
        }
        return asms.empty() ? nullptr : &asms.front();
    }

    alg_image icon(CompIcon k) const {
        const size_t i = static_cast<size_t>(k);
        const auto& tbl = (light_theme && i < icons_light.size()) ? icons_light : icons;
        return i < tbl.size() ? tbl[i] : 0;
    }
};

// ---- Cross-module IDE function declarations ----
void log_out(IdeApp& app, int32_t lvl, const std::string& msg);
bool is_project_windowless(const IdeApp& app);
bool win32_design_inactive(const IdeApp& app) noexcept;
void sync_target_designer_visibility(IdeApp& app);
bool is_doc_tab_hidden(const IdeApp& app, int32_t idx);
void set_doc_tab_hidden(IdeApp& app, int32_t idx, bool hidden);
int32_t count_visible_doc_tabs(const IdeApp& app);
void set_form0_tab_visible(IdeApp& app, bool show_form);
void sync_docs_empty_view(IdeApp& app);
bool is_ide_project_dirty(const IdeApp& app);
void sync_doc_tab_dirty_ui(IdeApp& app, size_t idx);
void sync_all_doc_tabs_dirty_ui(IdeApp& app);
void mark_doc_tab_unsaved(IdeApp& app, size_t idx);
void mark_code_editor_unsaved(IdeApp& app, alg_widget ed);
void mark_active_form_tab_unsaved(IdeApp& app);
void clear_all_doc_tabs_unsaved(IdeApp& app);
std::string format_statusbar_context_info(const IdeApp& app, bool is_form);
void sync_statusbar_context_only(IdeApp& app, const char* override_text = nullptr);
void sync_statusbar_drag_preview(IdeApp& app, const char* msg, const char* ctx);
core::BuildArch active_build_arch(const IdeApp& app) noexcept;
core::BuildArch effective_build_arch(const IdeApp& app) noexcept;
void sync_condition_preview(IdeApp& app);
void sync_defined_macro_words(const IdeApp& app, alg_widget target = 0);
void update_condition_rows(IdeApp& app, alg_widget editor, int32_t changed_row = -1);
std::string_view inactive_condition(const IdeApp& app, alg_widget editor, int32_t row);
const char* format_build_arch_statusbar(core::BuildArch arch) noexcept;
void sync_build_toolbar(IdeApp& app);
void sync_status_and_title(IdeApp& app, const char* msg = nullptr, const char* ctx_override = nullptr);
void set_default_build_arch(IdeApp& app, core::BuildArch arch);
void toggle_default_build_arch(IdeApp& app);
void save_ide_ui_state(IdeApp& app);
int32_t ALG_CALL tm_rows(void* u);
int32_t ALG_CALL tm_text(void* u, int32_t id, int32_t, char* out, int32_t cap);
int32_t ALG_CALL tm_child_count(void* u, int32_t parent);
int32_t ALG_CALL tm_child_at(void* u, int32_t parent, int32_t idx);
void defer_ui_task(IdeApp& app, std::function<void()> fn);
void bind_tree_model(alg_widget tree_w, TreeModelData& data, const IdeApp& app, bool expand_all = true);
std::string prog_tree_node_state_key(const TreeNode& node);
void persist_ide_workspace_state(IdeApp& app);
void restore_ide_workspace_tabs(IdeApp& app, const easy_lang::EzWorkspaceState& ws);
bool diag_file_matches_doc_title(const std::string& diag_file, const std::string& doc_title);
void sync_diag_message_editor_line(std::string& message, int32_t editor_line);
int32_t error_diag_display_line(const IdeApp& app, const core::BuildDiagnostic& diag);
bool parse_diag_statement_ordinal(std::string_view text, int32_t& ordinal);
int32_t resolve_statement_ordinal_editor_row(const IdeApp& app, const DocTabInfo& tab,
                                             const eobjparse::sections::Handler& h, int32_t ordinal,
                                             bool exclude_masked_in_ordinal = true,
                                             uint32_t* out_stmt_offset = nullptr);
int32_t resolve_diagnostic_editor_row(const IdeApp& app, const DocTabInfo& tab, const core::BuildDiagnostic& diag);
void remap_build_diagnostics_to_editor_lines(IdeApp& app, std::vector<core::BuildDiagnostic>& diags);
void apply_live_easycl_lines_to_tab(IdeApp& app, const DocTabInfo& tab,
                                    const core::IdeProjectDoc& tdoc,
                                    const std::string& project_path,
                                    const std::vector<std::string>& raw_lines);
void apply_build_diagnostics_to_editor(const IdeApp& app, const DocTabInfo& tab);
void apply_build_diagnostics_to_all_editors(const IdeApp& app);
void rebuild_error_list(IdeApp& app);
void update_error_list_column_widths(IdeApp& app);
void sync_toolbar_state(IdeApp& app);
bool toolbar_command_enabled(alg_widget bar, int command);
void execute_standard_toolbar_command(IdeApp& app, int cmd);
std::unique_ptr<DialogSession> preview_current_form(IdeApp& app, bool show);
const DocTabInfo* current_editor_tab(const IdeApp& app);
void commit_active_input(IdeApp& app);
void set_debug_readonly(IdeApp& app, bool locked);
bool is_debug_readonly(const IdeApp& app) noexcept;
bool is_debug_session_active(const IdeApp& app) noexcept;
bool is_debug_session_paused(const IdeApp& app) noexcept;
bool can_debug_step(const IdeApp& app) noexcept;
bool debug_session_has_pending_events(const IdeApp& app) noexcept;
bool stop_debug_session(IdeApp& app);
bool has_debug_exec_location(const IdeApp& app) noexcept;
void get_debug_last_error_location(const IdeApp& app, uint32_t& out_handler, uint32_t& out_source) noexcept;
void set_debug_last_error_location(IdeApp& app, uint32_t handler, uint32_t source);
void clear_all_debug_breakpoint_conditions(IdeApp& app);
bool debug_step_over_cmd(IdeApp& app);
bool debug_step_into_cmd(IdeApp& app);
bool debug_step_out_cmd(IdeApp& app);
bool goto_debug_exec_location_cmd(IdeApp& app);
void register_debug_widget_classes(alg_engine engine);
void mount_debug_ticker(IdeApp& app);
alg_widget debug_ticker_widget(const IdeApp& app) noexcept;
void request_debug_ticker_frame(IdeApp& app, float delay_ms);
void clear_debug_ticker_armed(IdeApp& app) noexcept;
void set_debug_dock_slots(IdeApp& app, alg_widget stk, alg_widget var, alg_widget wat, alg_widget telemetry);
DebugDockSlots debug_dock_slots(const IdeApp& app) noexcept;
void attach_debug_list_cell_tips(IdeApp& app, alg_widget cell_tip);
void invalidate_debug_telemetry_view(IdeApp& app);
bool try_debug_panel_context_menu(IdeApp& app, alg_widget focused_widget);
bool try_debug_panel_copy(IdeApp& app, alg_widget focused_widget);
bool has_paused_debug_variables(const IdeApp& app) noexcept;
bool evaluate_paused_debug_hover(const IdeApp& app, std::string_view expr_utf8,
                                 std::string& out_type, std::string& out_value,
                                 std::string& out_frame_label);
void sync_context_for_active_tab(IdeApp& app, int32_t tab_idx);
void select_doc_tab(IdeApp& app, int32_t tab_idx);
void reveal_and_select_doc_tab(IdeApp& app, int32_t tab_idx);
void apply_ide_theme(IdeApp& app);
void toggle_ide_theme(IdeApp& app);
void rebuild_ide_icon_tables(IdeApp& app);
int32_t ALG_CALL theme_worm_proc(alg_widget self, int32_t event, const alg_widget_event_info* info, void*);
void activate_ide_theme_choice(IdeApp& app, const std::string& choice_id, bool persist = true);
void sync_title_theme_switcher(IdeApp& app);
void open_title_theme_menu(IdeApp& app, alg_widget anchor);
void refresh_welcome_winform_desc(IdeApp& app);
void apply_code_editor_appearance(IdeApp& app, alg_widget ce);
void apply_code_editor_settings_to_widget(IdeApp& app, alg_widget ce);
void apply_doc_tab_placement(IdeApp& app);
void apply_code_editor_settings(IdeApp& app);
void sync_auto_save_timer(IdeApp& app);
void collect_live_extra_sources(const IdeApp& app, alg_widget active_editor, std::vector<std::string>& storage, std::vector<std::string_view>& views);
void refresh_editor_overlays(IdeApp& app, alg_widget ed, int32_t row, int32_t col, std::string_view draft, int32_t caret_byte, bool manual_trigger, bool update_intellisense, bool force_anchor_fallback = false, bool show_all_on_cell_entry = false);
bool show_code_editor_hover_tip(IdeApp& app, alg_widget ed, const algui_code_hover_info& info);
const DocTabInfo* find_doc_tab_for_editor(const IdeApp& app, alg_widget ed) noexcept;
const char* read_editor_live_cell_text(const IdeApp& app, alg_widget ed, int32_t row, int32_t col, bool require_child_focus = false);
const eobjparse::sections::Assembly* resolve_editor_assembly(IdeApp& app, alg_widget ed);
bool prepare_live_completion_scope(IdeApp& app, alg_widget ed, int32_t row, int32_t col, LiveCompletionScope& out, bool require_loaded_project = false, bool abort_if_suppressed = false, bool require_statement_role = false, bool force_statement_role = false);
std::string format_sdk_default_call_parens(const core::CompletionRequest& req, std::string_view callee_expr);
std::string build_bare_callable_parens(const IdeApp& app, const core::CompletionRequest& req, std::string_view prefix, std::string_view callee_name);
bool compute_exact_auto_expand_for_editor(IdeApp& app, alg_widget ed, int32_t row, int32_t col, std::string_view draft, int32_t caret_byte, ExactExpandTrigger trigger, std::string& out_next, int32_t& out_caret, bool& out_consume_space, bool& out_open_sig_help);
bool try_auto_expand_exact_in_editor(IdeApp& app, alg_widget ed, ExactExpandTrigger trigger);
bool normalize_statement_draft_for_editor(IdeApp& app, alg_widget ed, int32_t row, int32_t col, std::string_view draft, std::string& out_next, bool pad_missing_trailing_slots = true);
bool try_normalize_statement_calls_in_editor(IdeApp& app, alg_widget ed);
bool is_assembly_code_tab(const IdeApp& app, alg_widget ce) noexcept;
std::string find_enclosing_sub_name(alg_widget ce, int32_t stmt_row);
bool is_smart_var_busy() noexcept;
void sync_global_word_list(IdeApp& app, alg_widget target = 0);
std::string validate_editor_statement_row(IdeApp& app, alg_widget ed, int32_t row, bool allow_rebuild_list = true);
std::vector<int32_t> statement_editor_lines(alg_widget editor, std::string_view source);
bool refresh_code_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab);
void stop_async_live_check(IdeApp& app);
std::string revalidate_code_tab(IdeApp& app, const DocTabInfo& tab);
void revalidate_all_code_tabs(IdeApp& app);
void configure_code_editor(IdeApp& app, alg_widget ce);
alg_widget open_or_focus_code_tab(IdeApp& app, const std::string& key, const std::string& title, CompIcon icon, const std::string& source_utf8, int32_t asm_index = -1);
void open_or_focus_form_tab(IdeApp& app, size_t form_idx);
int32_t sync_code_main_tab_from_project(IdeApp& app);
void open_doc_by_key(IdeApp& app, const std::string& key, int32_t asm_index = -1);
alg_item_model make_string_vec_model(std::vector<std::string>* vec);
void refresh_locate_toolbar(IdeApp& app);
std::string lib_stem_lower(std::string_view file_or_stem);
void refresh_official_lib_manifest(IdeApp& app);
core::LibTrustStatus library_trust_status(const IdeApp& app, const FneLibrarySummary& entry, std::string* out_sha256 = nullptr);
std::vector<core::UntrustedLibCandidate> collect_untrusted_project_libraries(IdeApp& app, const eobjparse::Project& raw, const std::string& project_path_utf8);
std::vector<core::UntrustedLibCandidate> collect_untrusted_selected_libraries(IdeApp& app, const std::vector<std::string>& selected_stems);
void grant_libraries_trust(IdeApp& app, const std::vector<core::UntrustedLibCandidate>& items, bool persist = true);
void trust_installed_package_libraries(IdeApp& app, std::string_view pkg_name);
void ensure_libraries_trusted(IdeApp& app, const std::string& context_title, std::vector<core::UntrustedLibCandidate> untrusted, bool allow_safe_view, std::function<void(int)> on_decision, alg_window owner_win = 0);
core::IdeLibCacheEntry make_lib_cache_entry(const FneLibrarySummary& s, bool trusted);
void enrich_scanned_from_cache(IdeApp& app);
edk::abi::OsFlag active_project_target_os(const IdeApp& app) noexcept;
void refresh_all_code_editor_syntax_words(IdeApp& app);
void on_project_target_changed(IdeApp& app, eobjparse::sections::CompileTarget prev_target);
bool probe_scanned_library_and_cache(IdeApp& app, size_t scanned_idx, std::string& out_error, bool persist_cache = true);
bool start_async_probe_unprobed_libraries(IdeApp& app, bool include_failed = false);
void stop_async_probe_libraries(IdeApp& app);
bool is_async_probe_running(const IdeApp& app, int32_t* out_done = nullptr, int32_t* out_total = nullptr) noexcept;
bool change_support_lib_directory(IdeApp& app, const std::string& new_dir_utf8, std::string& out_msg);
void rescan_support_library_directory(IdeApp& app, const std::string& dir_utf8);
void refresh_offline_meta_catalog(IdeApp& app);
void rebuild_insert_menu(IdeApp& app);
void rebuild_tools_menu(IdeApp& app);
void run_plugin_tool_cmd(IdeApp& app, const core::IdePluginToolEntry& entry);
void stop_plugin_tool_host(IdeApp& app);
bool sync_project_library_directory(IdeApp& app, const std::string& project_path_utf8, bool force_rescan = true);
bool ensure_project_ui_provider(IdeApp& app, std::string_view provider, std::string& error);
bool apply_support_library_selection(IdeApp& app, const std::vector<std::string>& selected_stems, bool persist_settings, bool sync_project, std::string* out_summary = nullptr, bool persist_cache = true);
void load_project_libraries_for_raw(IdeApp& app, const eobjparse::Project& raw, bool trusted, std::vector<MissingLibIssue>* out_missing = nullptr);
void load_trusted_project_libraries(IdeApp& app, bool trusted, std::vector<MissingLibIssue>* out_missing = nullptr);
void load_startup_trusted_default_libraries(IdeApp& app);
void show_ide_hint(IdeApp& app, const std::string& hint_utf8, bool activate_tab = true, bool update_status = true);
// 带真实结构表格文档的提示显示（doc 为空则等同 show_ide_hint）
void show_ide_hint_doc(IdeApp& app, const std::string& hint_utf8, core::HintTableDoc doc,
                       bool activate_tab = true, bool update_status = true);
// 按支持库树节点的真实元数据重建提示表格文档（节点未带结构化来源时返回 false）
bool build_lib_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out);
// 按程序树易模块节点（模块根 / 公开子程序 / 类 / 数据类型 / 成员 / 全局 / DLL / 常量）重建提示表格文档
bool build_prog_module_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out);
void show_unit_type_hint(IdeApp& app, uint32_t data_type, std::string_view fallback_name);
bool locate_data_type_in_lib_tree(IdeApp& app, uint32_t data_type, std::string_view fallback_name);
bool launch_toolchain_manager(IdeApp& app, const char* select_arg = nullptr);
std::string format_lib_cmd_tree_detail(const core::SdkCommandMeta& cmd, const core::SdkMetadataIndex& sdk, const std::string& lib_disp, const std::string& cat_disp);
void populate_library_tree(IdeApp& app);
void populate_program_tree(IdeApp& app);
core::CoreLibraryMeta current_core_meta(const IdeApp& app);
std::string export_code_editor_utf8(alg_widget ce);
void clear_code_editor_error_marks(alg_widget ce);
bool sync_code_tab_to_doc(IdeApp& app, size_t tab_idx, CodeSync mode, bool retry_pending = false);
bool sync_all_code_editors_to_doc(IdeApp& app, CodeSync mode = CodeSync::Changes, bool defer_closed_ez = false);
void insert_subprogram_cmd(IdeApp& app);
void insert_assembly_cmd(IdeApp& app, bool is_class);
void insert_new_form_cmd(IdeApp& app, bool page = false);
bool apply_rename_form(IdeApp& app, size_t form_idx, const std::string& new_name_utf8, std::string* out_err = nullptr);
std::string synchronize_renamed_form_unit(IdeApp& app, size_t form_idx, uint32_t unit_id,
                                          const std::string& old_name, const std::string& new_name);
bool apply_delete_form(IdeApp& app, size_t form_idx, std::string* out_err = nullptr);
bool apply_rename_assembly(IdeApp& app, size_t asm_idx, const std::string& new_name_utf8, std::string* out_err = nullptr);
bool apply_delete_assembly(IdeApp& app, size_t asm_idx, std::string* out_err = nullptr);
void rename_form_cmd(IdeApp& app, size_t form_idx);
void delete_form_cmd(IdeApp& app, size_t form_idx);
void rename_assembly_cmd(IdeApp& app, size_t asm_idx);
void delete_assembly_cmd(IdeApp& app, size_t asm_idx);
void delete_binary_resource_cmd(IdeApp& app, uint32_t res_id, const std::string& label);
uint32_t folder_index_of_member(const IdeApp& app, uint32_t member_id);
bool apply_create_folder(IdeApp& app, uint32_t parent_folder_index, const std::string& name_utf8, uint32_t* out_folder_index = nullptr, std::string* out_err = nullptr);
bool apply_rename_folder(IdeApp& app, uint32_t folder_index, const std::string& new_name_utf8, std::string* out_err = nullptr);
bool apply_delete_folder(IdeApp& app, uint32_t folder_index, std::string* out_err = nullptr);
bool apply_move_member_to_folder(IdeApp& app, uint32_t member_id, uint32_t target_folder_index, std::string* out_err = nullptr);
void remove_member_from_all_folders(eobjparse::Project& raw, uint32_t member_id);
void create_folder_cmd(IdeApp& app, uint32_t parent_folder_index = 0, uint32_t auto_move_member_id = 0);
void rename_folder_cmd(IdeApp& app, uint32_t folder_index);
void delete_folder_cmd(IdeApp& app, uint32_t folder_index);
bool ensure_project_doc_ready(IdeApp& app);
void install_project_doc(IdeApp& app, core::IdeProjectDoc doc, bool trusted, bool open_designer_if_form);
bool create_new_project_in_workspace(IdeApp& app, core::ProjectTemplateKind kind, const std::string& project_name_utf8 = "新建程序", const std::string& project_dir_utf8 = {});
std::unique_ptr<DialogSession> confirm_project_change(IdeApp& app, const char* action_title, std::function<void()> on_proceed, bool show = true);
void request_exit_ide(IdeApp& app);
void request_new_project_page(IdeApp& app);
bool pick_native_project_file(IdeApp& app, std::string& out_path_utf8);
bool pick_native_folder(IdeApp& app, const char* title, std::string& out_dir_utf8);
void request_open_eproject_dialog_confirmed(IdeApp& app);
void request_open_eproject_dialog(IdeApp& app);
void request_open_ez_project_dir_dialog(IdeApp& app);
void request_export_ez_project_dialog(IdeApp& app);
void request_export_legacy_e_dialog(IdeApp& app);
void install_or_upgrade_project(IdeApp& app, core::IdeProjectDoc doc, bool trusted, bool confirm_upgrade, std::function<void(bool)> on_after_install = {});
void request_open_eproject(IdeApp& app, const std::string& path_utf8, bool prompt_trust, const std::string& password_utf8 = {}, int attempt = 0);
IdeApp::EcStatusCacheEntry probe_ec_module_status_cached(IdeApp& app, const std::string& resolved_path, const std::string& password = {});
void offer_legacy_ec_migration(IdeApp& app, std::vector<size_t> mod_indices, alg_window owner_win = 0, std::function<void()> on_done = {});
std::string lookup_ide_module_password(const IdeApp& app, std::string_view ec_path_utf8, std::string_view mod_name_utf8 = {});
void save_ide_module_password(IdeApp& app, std::string_view ec_path_utf8, std::string_view password_utf8);
void clear_ide_module_password(IdeApp& app, std::string_view ec_path_utf8);
void reference_ec_module_interactive(IdeApp& app, const std::string& ec_path, alg_window owner = 0, std::function<void(bool)> on_done = {}, const std::string& explicit_password = {}, int attempt = 0, bool defer_legacy_migration = false);
void reference_ec_modules_interactive(IdeApp& app, const std::vector<std::string>& ec_paths, alg_window owner = 0, std::function<void(bool)> on_done = {});
void pick_and_reference_ec_modules(IdeApp& app, alg_window owner = 0);
void style_title_module_quick_button(IdeApp& app);
bool module_quick_dropdown_is_open(const IdeApp& app);
void close_module_quick_dropdown(IdeApp& app);
void toggle_module_quick_dropdown(IdeApp& app);
void set_module_quick_dropdown_query_for_test(IdeApp& app, const char* query_utf8);
int32_t module_quick_dropdown_node_count_for_test(const IdeApp& app);
int32_t module_quick_dropdown_find_node_by_key_for_test(const IdeApp& app, const char* doc_key_utf8);
bool module_quick_dropdown_open_context_for_test(IdeApp& app, int32_t node_id);
bool module_quick_dropdown_double_click_node_for_test(IdeApp& app, int32_t node_id);
void handle_ide_dropped_files(IdeApp& app, const char* const* paths_utf8, int32_t count);
bool save_current_project(IdeApp& app, bool save_as, const std::string& explicit_path = {}, std::function<void(bool)> on_finished = nullptr, bool force_utf8_upgrade = false);
void confirm_source_repair_for_build(IdeApp& app, std::function<void()> resume);
bool is_desktop_build_active(const IdeApp& app) noexcept;
void stop_async_desktop_build(IdeApp& app);
core::BuildResult build_current_project(IdeApp& app, core::BuildMode mode, const std::string& explicit_output = {}, int arch_override = -1, std::function<void()> resume_after_repair = {}, const std::string& android_device = {}, std::function<void(const core::BuildResult&)> on_async_finished = {});
void poll_android_build(IdeApp& app);
std::unique_ptr<DialogSession> open_android_settings(IdeApp& app, bool show = true, bool* out_zero_diag = nullptr, alg_window owner = 0);
void prompt_and_build_project(IdeApp& app, core::BuildMode mode, int arch_override = -1);
std::vector<std::string> split_debug_command_args(std::string_view cmd_utf8);
bool is_code_row_nonblank(alg_widget ed, int32_t row);
const eobjparse::sections::Assembly* find_assembly_for_editor(const IdeApp& app, alg_widget ed);
const eobjparse::sections::Handler* find_handler_in_assembly(const eobjparse::Project& proj, const eobjparse::sections::Assembly* a, std::string_view sub_name);
bool resolve_code_row_to_source(const IdeApp& app, alg_widget ed, int32_t row, uint32_t& out_handler_id, uint32_t& out_stmt_offset);
int32_t resolve_source_to_code_row(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset, alg_widget& out_editor, bool open_tab = true);
void clear_all_exec_markers(IdeApp& app);
bool locate_debug_source(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset, bool set_exec_arrow);
bool start_android_source_debug(IdeApp& app, core::BuildRequest& req, std::string& error);
void setup_debug_stack_panel(IdeApp& app, algui::DeclDoc& panel);
void refresh_debug_stack_panel(IdeApp& app);
void select_debug_thread(IdeApp& app, uint32_t tid);
void select_debug_frame(IdeApp& app, uint32_t index);
std::string debug_frame_label(const IdeApp& app);
void setup_debug_variables_panel(IdeApp& app, algui::DeclDoc& panel);
void setup_debug_watches_panel(IdeApp& app, algui::DeclDoc& panel);
void setup_debug_telemetry_panel(IdeApp& app, algui::DeclDoc& panel);
void refresh_debug_watches_panel(IdeApp& app);
void add_debug_watch_expr(IdeApp& app, const std::string& expr_utf8);
std::string suggest_debug_expr_seed(const IdeApp& app);
bool evaluate_live_debug_expr(const IdeApp& app, const std::string& expr_utf8, std::string& out_type, std::string& out_value);
bool query_cond_breakpoint_for_active_row(IdeApp& app, std::string& out_expr, int32_t& out_skip, bool& out_enabled);
void save_cond_breakpoint_for_active_row(IdeApp& app, const std::string& expr_utf8, int32_t skip_count, bool enabled);
void sync_live_breakpoint_for_row(IdeApp& app, alg_widget ed, int32_t row, bool enabled);
void arm_debug_ticker(IdeApp& app);
void poll_debug_session_events(IdeApp& app);
std::string project_working_directory_utf8(const IdeApp& app);
bool start_debug_session_internal(IdeApp& app, bool break_at_entry, uint32_t rtc_handler = 0u, uint32_t rtc_source = 0u);
bool run_current_project(IdeApp& app);
bool run_with_build_toolbar(IdeApp& app);
bool compile_with_build_toolbar(IdeApp& app);
void stop_running_project(IdeApp& app);
bool debug_run_to_cursor_cmd(IdeApp& app);
bool debug_goto_error_location_cmd(IdeApp& app);
bool append_decl_row_in_editor(IdeApp& app, alg_widget ed, const std::string& decl_block_utf8, int32_t focus_decl_kind, bool start_edit_name = true);
std::string next_unique_decl_name(std::string_view src, const char* prefix);
void insert_global_var_cmd(IdeApp& app);
void insert_constant_cmd(IdeApp& app);
void insert_long_text_constant_cmd(IdeApp& app);
void insert_binary_resource_cmd(IdeApp& app, edk::ids::ResourceKind kind, int32_t after_row = -1);
bool focus_resource_row_by_id(IdeApp& app, uint32_t res_id);
void refresh_resource_duplicate_marks(IdeApp& app);
void insert_datatype_cmd(IdeApp& app);
void insert_dll_cmd(IdeApp& app);
void insert_current_unit_cmd(IdeApp& app);
void toggle_breakpoint_cmd(IdeApp& app, alg_widget ed);
void clear_all_breakpoints_cmd(IdeApp& app, alg_widget ed);
void toggle_bookmark_cmd(IdeApp& app, alg_widget ed);
core::IdeNavLocation capture_current_nav_location(const IdeApp& app);
void bind_active_locate_bar(IdeApp& app, int32_t tab_idx = -1);
void mount_doc_nav_bar(IdeApp& app, alg_widget page, DocTabInfo& info);
bool apply_nav_location(IdeApp& app, const core::IdeNavLocation& loc);
bool nav_go_back_cmd(IdeApp& app);
bool nav_go_forward_cmd(IdeApp& app);
bool jump_to_definition_cmd(IdeApp& app);
bool jump_bookmark_cmd(IdeApp& app, alg_widget ed, bool forward);
void clear_all_bookmarks_cmd(IdeApp& app, alg_widget ed);
std::string format_code_editor_row_summary(alg_widget ed, int32_t row);
std::string suggest_find_seed_text(const IdeApp& app);
void open_ide_find_bar(IdeApp& app, bool replace_mode);
void close_ide_find_bar(IdeApp& app, bool return_focus = true);
void layout_ide_find_bar(IdeApp& app);
void style_ide_find_bar(IdeApp& app);
void sync_ide_find_bar_for_active_tab(IdeApp& app);
void update_ide_find_bar_query(IdeApp& app, const std::string& query_utf8, bool jump_to_match = true);
void step_ide_find_bar(IdeApp& app, bool forward);
void replace_current_from_find_bar(IdeApp& app);
void replace_all_from_find_bar(IdeApp& app);
bool find_in_editor_ex(IdeApp& app, alg_widget ed, const std::string& query, uint32_t flags, bool allow_same_cell = false);
bool replace_current_in_editor(IdeApp& app, alg_widget ed, const std::string& query, const std::string& replacement, uint32_t flags);
int32_t replace_all_in_editor(IdeApp& app, alg_widget ed, const std::string& query, const std::string& replacement, uint32_t flags);
bool find_in_active_editor_cmd(IdeApp& app, alg_widget ed, bool forward);
void jump_to_search_hit(IdeApp& app, size_t hit_index);
size_t run_project_global_search(IdeApp& app, const std::string& query, int32_t scope, bool match_case, bool auto_expand, bool to_out2);
void switch_form_and_code_cmd(IdeApp& app);
void finalize_after_doc_tab_close(IdeApp& app, const std::string& status_msg);
bool close_doc_tab_at(IdeApp& app, int32_t idx);
bool close_current_doc_tab_cmd(IdeApp& app);
int32_t close_other_doc_tabs_except(IdeApp& app, int32_t keep_idx);
int32_t close_other_doc_tabs_cmd(IdeApp& app);
int32_t close_doc_tabs_to_right_cmd(IdeApp& app, int32_t pivot_idx);
bool locate_doc_tab_in_prog_tree(IdeApp& app, int32_t tab_idx);
int32_t close_all_closable_doc_tabs_cmd(IdeApp& app);
bool cycle_doc_tab_cmd(IdeApp& app, int32_t delta);
void reset_dock_layout_cmd(IdeApp& app);
void sync_view_menu_checks(IdeApp& app);
std::string format_project_title_tooltip(const IdeApp& app);
void open_project_folder_cmd(IdeApp& app);
void refresh_welcome_recent_list(IdeApp& app);
void exit_empty_workspace(IdeApp& app);
void enter_empty_workspace(IdeApp& app, const char* status_msg = nullptr);
bool focus_datatype_decl(IdeApp& app, int32_t data_type_index);
bool focus_subroutine_decl(IdeApp& app, int32_t asm_index, uint32_t handler_id, const std::string& sub_name);
bool focus_dll_command_decl(IdeApp& app, int32_t dll_cmd_index);
void close_current_project_cmd(IdeApp& app);
bool rename_selected_prog_tree_item_cmd(IdeApp& app);
bool delete_selected_prog_tree_item_cmd(IdeApp& app);
int32_t execute_ide_accel_command(IdeApp& app, uint32_t command_id);
void install_ide_accelerators(IdeApp& app);
void edit_clipboard_copy(IdeApp& app);
void edit_clipboard_cut(IdeApp& app);
bool try_smart_paste_in_editor(IdeApp& app, alg_widget ce);
void edit_clipboard_paste(IdeApp& app);
void edit_select_all(IdeApp& app);
void edit_delete_selection(IdeApp& app);
void style_ide_popup_menu(alg_widget m, bool lt);
alg_widget prepare_context_menu(IdeApp& app);
int32_t ctx_menu_add(IdeApp& app, int32_t parent_id, const char* label, const char* shortcut, int32_t flags, std::function<void()> action);
ExtractedJumpSymbol extract_symbol_context_for_jump(std::string_view line, int32_t byte_pos, bool strict_hit);
std::string extract_symbol_token_for_jump(std::string_view line, int32_t caret_byte);
bool is_type_ref_decl_col(int32_t dk, int32_t col) noexcept;
ResolvedDefTarget resolve_definition_target(const IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t explicit_byte, bool probe_only, bool strict_click = false);
bool probe_definition_at_row(const IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t explicit_byte = -1);
bool jump_to_definition_at_row(IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t explicit_byte = -1, bool strict_click = false);
std::string format_hover_tip_as_hint_doc(const core::HoverTipResult& res);
bool show_context_help_cmd(IdeApp& app);
// 按指定编辑器单元格/偏移显示上下文文档到提示面板（F1 与点击自动提示共用）
bool show_context_help_at_cell(IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t caret_b, bool activate_tab = true);
// 提示停靠页当前是否处于激活（选中）状态
bool ide_hint_pane_active(const IdeApp& app);
bool open_code_tab_by_title_and_line(IdeApp& app, std::string_view title, int32_t one_based_line, bool push_nav = true, bool focus_editor = true);
bool jump_to_error_diag(IdeApp& app, size_t visible_row, bool focus_editor = true);
bool jump_adjacent_error_cmd(IdeApp& app, int32_t delta);
std::string format_error_diag_line(const core::BuildDiagnostic& d);
bool copy_selected_error_diag_cmd(IdeApp& app, bool copy_all = false);
bool copy_error_code_line_cmd(IdeApp& app, bool copy_all = false);
void clear_error_list_cmd(IdeApp& app);
int32_t show_debug_watch_context_menu(IdeApp& app, float wx, float wy);
int32_t show_error_list_context_menu(IdeApp& app, float wx, float wy);
void update_search_results_summary(IdeApp& app);
bool jump_adjacent_search_hit_cmd(IdeApp& app, int32_t delta);
bool copy_selected_search_hit_cmd(IdeApp& app, bool copy_all = false);
void clear_search_results_cmd(IdeApp& app);
int32_t show_search_results_context_menu(IdeApp& app, float wx, float wy);
std::string read_console_line_utf8(alg_widget console, int32_t idx);
bool parse_output_line_location(std::string_view line, std::string& out_title, int32_t& out_line);
bool copy_output_console_cmd(IdeApp& app, bool all_lines);
bool jump_to_output_line_cmd(IdeApp& app, int32_t line_idx);
int32_t show_output_console_context_menu(IdeApp& app, float wx, float wy);
int32_t show_hint_memo_context_menu(IdeApp& app, float wx, float wy);
int32_t show_hint_panel_context_menu(IdeApp& app, float wx, float wy);
int32_t show_code_editor_context_menu(IdeApp& app, alg_widget ce, const algui_code_context_info& info);
int32_t show_prog_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy);
int32_t show_lib_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy);
bool open_in_easy_lib_view(IdeApp& app, const std::string& target_path_utf8, const std::string& display_name);
bool open_module_in_easy_lib_view(IdeApp& app, int32_t mod_index);
void open_module_builtin_dialog(IdeApp& app, int32_t mod_index, bool open_tree_directly);
int32_t show_doc_tab_context_menu(IdeApp& app, int32_t tab_idx, float wx, float wy);
int32_t show_edit_box_context_menu(IdeApp& app, alg_widget edit_box, float wx, float wy);
void attach_edit_box_context_menu(IdeApp& app, alg_widget edit_box);
void attach_edit_box_context_menus_recursive(IdeApp& app, alg_widget root);
alg_widget make_popup_menu(IdeApp& app);
void rebuild_recent_files_menu(IdeApp& app);
void setup_title_menu(IdeApp& app);
alg_widget add_dock_toolbar(IdeApp& app, bool alignment, alg_widget relative = 0, int32_t side = ALGUI_DOCK_TOP);
bool read_binary_file_bytes(const std::string& path_utf8, std::vector<uint8_t>& out, size_t max_bytes = 32u * 1024u * 1024u);
void build_ide(IdeApp& app, bool start_code, bool start_icon_mode, bool start_light = false);
void show_ide_toast(IdeApp& app, const std::string& msg, int32_t kind = 0);
void reset_debug_telemetry(IdeApp& app, uint32_t pid = 0u, bool mark_active = false);
void push_debug_telemetry_sample(IdeApp& app, float cpu_pct, float mem_mb, float dt_s = 0.5f);
void finish_debug_telemetry_session(IdeApp& app);
void poll_debug_telemetry(IdeApp& app, float dt_ms);
void refresh_debug_telemetry_panel(IdeApp& app);
void set_debug_telemetry_hover_sample(IdeApp& app, int32_t card_idx, int32_t sample_idx);

// 辅助工具命令
void reload_project_module_cmd(IdeApp& app, size_t mod_index, const std::string& password = "", int attempt = 0);
void reload_all_project_modules_cmd(IdeApp& app);
std::string extract_class_member_name_at_row(alg_widget ce, int32_t row);
void generate_class_accessors_cmd(IdeApp& app, size_t asm_index, const std::string& member_name = "",
                                  bool gen_getter = true, bool gen_setter = true);
std::unique_ptr<DialogSession> open_inline_decl_dialog(
    IdeApp& app,
    const char* title,
    int32_t width,
    int32_t height,
    bool resizable,
    const char* layout_json,
    std::function<void(DialogSession&)> on_setup,
    std::function<void(DialogSession&, const char*, const char*)> on_command,
    bool show = true);
std::unique_ptr<DialogSession> open_batch_import_resources_dialog(IdeApp& app, bool show = true);
std::unique_ptr<DialogSession> open_resource_dialog(IdeApp& app, bool show, bool* out_zero_diag, uint32_t edit_res_id, bool start_batch);
std::unique_ptr<DialogSession> open_global_replace_dialog(IdeApp& app, bool show = true);
bool maybe_create_rolling_backup(IdeApp& app, std::string_view reason_tag);
std::unique_ptr<DialogSession> open_backup_history_dialog(IdeApp& app, bool show = true);
std::unique_ptr<DialogSession> open_save_widget_preset_dialog(IdeApp& app, bool show = true);
std::unique_ptr<DialogSession> open_widget_preset_box_dialog(IdeApp& app, bool show = true);
bool try_jump_param_slot_in_editor(IdeApp& app, alg_widget ed, bool backwards);
std::unique_ptr<DialogSession> open_screen_color_picker_dialog(IdeApp& app, bool show = true);
std::unique_ptr<DialogSession> open_enhanced_constant_editor_dialog(IdeApp& app, alg_widget ce, int32_t row, bool show = true);
std::unique_ptr<DialogSession> open_long_text_constant_dialog(IdeApp& app, alg_widget ce, int32_t row, bool show = true);
void sync_mouse_gesture_timer(IdeApp& app);
void stop_mouse_gesture_timer(IdeApp& app);
void execute_mouse_gesture_action(IdeApp& app, const core::MouseGestureResult& res);
void destroy_code_backdrop_resources(IdeApp& app);

} // namespace easycore_ide
