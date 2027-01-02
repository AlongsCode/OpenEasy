#pragma once

#include "edk_fne_host.hpp"
#include "icons.h"
#include "ide_core/ide_designer_ops.hpp"
#include "platform/ec_platform.h"

#include <algui/algui.hpp>
#include <algui/algui_decl.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide {

struct IdeApp;

// ---- Built-in component catalog & toolbox entries ----

struct CompDef {
    const char* name;
    CompIcon    icon;
    int32_t     group; // 0 = 基本组件, 1 = 扩展组件
};

constexpr CompDef kComponents[] = {
    {"指针",       CompIcon::Pointer,     0},
    {"编辑框",     CompIcon::EditBox,     0},
    {"图片框",     CompIcon::PictureBox,  0},
    {"外形框",     CompIcon::Shape,       0},
    {"画板",       CompIcon::Canvas,      0},
    {"分组框",     CompIcon::GroupBox,    0},
    {"标签",       CompIcon::Label,       0},
    {"按钮",       CompIcon::Button,      0},
    {"选择框",     CompIcon::CheckBox,    0},
    {"单选框",     CompIcon::Radio,       0},
    {"组合框",     CompIcon::ComboBox,    0},
    {"列表框",     CompIcon::ListBox,     0},
    {"选择列表框", CompIcon::CheckList,   0},
    {"横向滚动条", CompIcon::HScroll,     0},
    {"纵向滚动条", CompIcon::VScroll,     0},
    {"进度条",     CompIcon::Progress,    0},
    {"滑块条",     CompIcon::Slider,      0},
    {"选择夹",     CompIcon::Tab,         0},
    {"影像框",     CompIcon::Video,       0},
    {"日期框",     CompIcon::DatePicker,  0},
    {"月历",       CompIcon::Calendar,    1},
    {"驱动器框",   CompIcon::DriveBox,    1},
    {"目录框",     CompIcon::DirBox,      1},
    {"文件框",     CompIcon::FileBox,     1},
    {"颜色选择器", CompIcon::ColorPicker, 1},
};

struct ToolboxItemDef {
    std::string name;
    std::string lib_name;
    uint32_t    data_type = 0; // 0 = 从核心库按名查找；非 0 = 显式 EDK data_type ((slot+1)<<16 | type_idx)
    CompIcon    icon = CompIcon::Tab;
    int32_t     group = 0;     // 0 = 基本组件, 1 = 扩展组件
};

// ---- 设计器画布（Skia 离屏帧缓冲 / 32位桥接 + 原版 e.exe 7×7 控点 + 虚线拖拉预览） ----

constexpr uint32_t kDesignerMagic = 0x45434453u; // 'ECDS'

struct DesignerCanvasState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
    // 3/4/5 = 主窗体 E/SE/S 有效控点, 100 = 拖动选中的子组件组, 110..117 = 子组件 8 控点缩放,
    // 200 = 虚线框选多选, 300 = 组件箱虚线拖放放置(m_placing)
    int32_t  drag_handle = -1;
    bool     drag_active = false;
    bool     drag_additive = false;
    bool     drag_marquee_in_form = false;
    size_t   drag_unit_idx = 0;
    size_t   clicked_unit_idx = 0;
    bool     clicked_in_multi = false;
    float    drag_x0 = 0.0f, drag_y0 = 0.0f;
    float    cur_x = 0.0f, cur_y = 0.0f;
    int32_t  start_x = 0, start_y = 0, start_w = 0, start_h = 0;
    int32_t  preview_form_w = 0, preview_form_h = 0;
    alg_widget hbar = 0;
    alg_widget vbar = 0;
    float    scroll_x = 0.0f;
    float    scroll_y = 0.0f;
    float    max_scroll_x = 0.0f;
    float    max_scroll_y = 0.0f;
    float    view_w = 0.0f;
    float    view_h = 0.0f;
    float    tray_h = 0.0f;
    size_t   tray_hover_unit = 0;
    bool     tray_hover_toggle = false;
    bool     scroll_syncing = false;
    bool     theme_applied = false;
    bool     theme_light = false;
    std::vector<std::pair<size_t, core::DesignerRect>> drag_group_start;
    std::vector<std::pair<size_t, core::DesignerRect>> drag_preview_rects;
    // 不可视组件托盘布局缓存，避免悬停/移动/光标查询重复遍历全部组件并测量文本
    bool        tray_cache_valid = false;
    alg_rect    tray_cache_bounds{};
    uint32_t    tray_cache_form_id = 0;
    uint64_t    tray_cache_rev = 0;
    size_t      tray_cache_unit_count = 0;
    bool        tray_cache_enabled = false;
    bool        tray_cache_armed_nv = false;
    bool        tray_cache_visible = false;
    size_t      tray_cache_total = 0;
    size_t      tray_cache_overflow = 0;
    alg_rect    tray_cache_band{};
    alg_rect    tray_cache_header{};
    alg_rect    tray_cache_toggle{};
    struct CachedTrayChip {
        size_t      unit_idx = 0;
        alg_rect    rect{};
        std::string label;
        std::string type_tag;
    };
    std::vector<CachedTrayChip> tray_cache_chips;
};

struct DesignerClipUnit {
    uint32_t             orig_id = 0;
    uint32_t             orig_parent_id = 0;
    uint32_t             data_type = 0;
    std::string          name;
    int32_t              left = 0, top = 0, width = 0, height = 0;
    std::vector<uint8_t> properties;
    std::string          tag;
    bool                 visible = true;
    bool                 disabled = false;
    std::vector<uint8_t> cursor_data;
    int32_t              tab_page = -1;
};

struct PropGridRowBinding {
    FnePropertyItem                         item;
    bool                                    mixed = false;
    std::vector<std::pair<size_t, int32_t>> targets; // (unit_index, prop_index)
};

struct UniversalDesign {
    alg_widget canvas{};
    std::vector<FneLiveUnit> units;
    std::vector<std::string> ids;
    std::vector<std::string> tags;
    std::string json, css, clipboard;
    alg_widget surface{}, view{}, overlay{}, chrome{}, touch_layer{};
    alg_widget tools{}, inspector{}, source{}, heading{}, status_badge{}, dimensions{};
    std::array<alg_widget, 20> actions{};
    alg_timer sync_timer{}, ripple_timer{};
    int page{};
    bool collapsed{}, source_dirty{}, source_syncing{}, last_light{};
    bool auto_sync = true;
    bool touch_sim = false;
    std::string source_base;
    std::string source_error;
    alg_decl_doc* doc{};
    alg_rect bounds{};
    alg_rect device_frame{};
    alg_rect screen_rect{};
    int device{};
    bool preview{}, updating{};
    bool touch_hover{}, touch_down{}, touch_panning{};
    float touch_x{}, touch_y{}, touch_pan_start_y{}, touch_scroll_start{};
    float ripple_x{}, ripple_y{}, ripple_radius{}, ripple_alpha{};
};

struct Win32DslPanel {
    alg_widget  page = 0;
    alg_widget  host = 0;
    alg_widget  header = 0;
    alg_widget  header_sep = 0;
    alg_widget  title_lbl = 0;
    alg_widget  status_lbl = 0;
    alg_widget  btn_apply = 0;
    alg_widget  btn_revert = 0;
    alg_widget  btn_toggle = 0;
    alg_widget  editor = 0;
    alg_timer   sync_timer = 0;
    bool        collapsed = false;
    bool        dirty = false;
    bool        syncing = false;
    bool        has_styled = false;
    bool        styled_light = false;
    std::string last_dsl;
};

struct DesignerNudgeCoalesce {
    uint32_t                              form_id = 0;
    bool                                  resize_mode = false;
    std::vector<uint32_t>                 unit_ids;
    std::chrono::steady_clock::time_point timestamp{};
};

/// Vertical designer subsystem state owned opaquely by `IdeApp` via
/// `std::unique_ptr<DesignerSubsystem, DesignerSubsystemDeleter>` (matching
/// `AiSubsystem` and `DebugSubsystem`). Holds designer-exclusive clipboard,
/// property-grid bindings/event selector state, toolbox controls, Win32 DSL
/// panel state, universal plugin path cache, and fallback native form handle.
struct DesignerSubsystem {
    ec_design_form* design_form = nullptr;
    uint32_t        form_bg_rgb = 0xF0F0F0u;

    std::vector<DesignerClipUnit>      designer_clipboard;
    std::vector<PropGridRowBinding>    live_prop_bindings;
    bool                               prop_target_has_multi_header = false;
    alg_widget                         prop_event = 0;
    std::vector<std::string>           prop_event_labels;
    std::vector<core::UnitEventOption> prop_event_options;
    bool                               prop_event_syncing = false;

    alg_widget         tb_search = 0;
    alg_widget         tb_mode_btn = 0;
    int32_t            tb_group_basic = -1;
    int32_t            tb_group_extra = -1;
    alg_list_view_mode toolbox_mode = ALG_LIST_VIEW_LIST;

    std::unordered_map<alg_widget, Win32DslPanel> win32_dsl_panels;
    bool                                          win32_dsl_default_collapsed = false;

    // 控件类随引擎存在。切换工程重置 UniversalDesign 时不重复加载同一插件。
    std::unordered_map<std::string, std::string> universal_plugin_paths;

    DesignerNudgeCoalesce nudge_coalesce;
};

struct DesignerSubsystemDeleter {
    void operator()(DesignerSubsystem* ptr) const noexcept;
};

// ---- Subsystem accessors (implemented in ide_designer_subsystem.cpp) ----
DesignerSubsystem&       ensure_designer_subsystem(IdeApp& app);
DesignerSubsystem*       find_designer_subsystem(IdeApp& app) noexcept;
const DesignerSubsystem* find_designer_subsystem(const IdeApp& app) noexcept;
void                     destroy_designer_native_form(IdeApp& app) noexcept;

// ---- 原版 e.exe 7×7 外贴边手柄与虚线拖拉框绘制常量与辅助函数 ----
constexpr float kDesignerHandleSize = 7.0f;

// 主窗体仅右中(3)/右下(4)/下中(5)三个手柄可拖（对齐原版 CRectTracker m_nMask = 0x64）
constexpr uint32_t kDesignerFormHandleMask = (1u << 3) | (1u << 4) | (1u << 5);

void     tracker_handle_rects(const alg_rect& r, alg_rect out[8]);
void     unit_handle_rects(const alg_rect& ur, alg_rect out[8]);
void     fill_pixel_frame_1px(alg_canvas* canvas, const alg_rect& r, alg_color c);
void     draw_classic_tracker_handles(alg_canvas* canvas, const alg_rect handles[8],
                                      uint32_t solid_mask, bool primary_solid, bool light_canvas);
void     draw_dotted_drag_rect(alg_canvas* canvas, const alg_rect& r_in,
                               bool with_translucent_fill = false);
void     draw_dotted_drag_rects_batched(alg_canvas* canvas, const std::vector<alg_rect>& rects);
int32_t  snap_designer_grid(int32_t v, int32_t grid = 8);
int32_t  designer_handle_cursor(int handle_idx);
int32_t  designer_cross_cursor();
alg_rect intersect_rects(const alg_rect& a, const alg_rect& b);
int      unit_ancestor_depth(const std::vector<FneLiveUnit>& units, size_t idx);
bool     unit_has_ancestor_in_selection(const std::vector<FneLiveUnit>& units, size_t idx,
                                        const std::vector<size_t>& sel);
void     unit_origin_in_form_client(const std::vector<FneLiveUnit>& units, size_t idx,
                                    float& out_ox, float& out_oy);
alg_rect unit_rect_in_canvas_coord(const std::vector<FneLiveUnit>& units, size_t idx,
                                   const alg_rect& form_client);
alg_rect unit_parent_clip_in_canvas(const std::vector<FneLiveUnit>& units, size_t idx,
                                    const alg_rect& form_client);

// ---- Designer canvas, scrollbars, native form, property grid & toolbox ----
alg_widget active_designer_canvas(const IdeApp& app);
void refresh_designer_frame(IdeApp& app);
void sync_native_form(IdeApp& app);
void sync_props_from_form(IdeApp& app);
void designer_handle_rects(const alg_rect& canvas_b, const IdeApp& app, alg_rect out[8],
                           float scroll_x = 0.0f, float scroll_y = 0.0f);
void sync_designer_scrollbars(alg_widget canvas);
void reset_designer_scroll(alg_widget canvas);
void designer_scroll_offset(alg_widget canvas, float& out_x, float& out_y);
int32_t ALG_CALL designer_canvas_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*);
void attach_native_form(IdeApp& app);
void populate_fne_property_grid(IdeApp& app, size_t unit_index);
void refresh_fne_property_grid_geometry(IdeApp& app);
CompIcon guess_extra_unit_icon(const std::string& name);
void rebuild_toolbox(IdeApp& app);
void apply_toolbox_mode(IdeApp& app, alg_list_view_mode mode);
void cycle_toolbox_mode(IdeApp& app);
void refresh_prop_target_combo(IdeApp& app, size_t select_idx = 0);
bool sync_active_form_to_doc(IdeApp& app);
bool sync_all_forms_to_doc(IdeApp& app);
void toggle_design_grid_cmd(IdeApp& app);
void toggle_nonvisual_tray_cmd(IdeApp& app);

// ---- Designer undo, placement, selection, events, layout & context menu ----
void default_size_for_component(const char* comp_name_utf8, int32_t& w, int32_t& h);
void disarm_toolbox_tool(IdeApp& app, bool quiet = false);
bool is_designer_unit_locked(const IdeApp& app, size_t unit_index);
bool is_active_tab_form(const IdeApp& app);
uint32_t active_designer_form_id(const IdeApp& app);
bool capture_current_designer_state(IdeApp& app, const char* label, core::DesignerFormState& out);
void push_captured_designer_undo(IdeApp& app, core::DesignerFormState before);
void push_designer_undo_snapshot(IdeApp& app, const char* action_label);
bool restore_designer_form_state(IdeApp& app, const core::DesignerFormState& st);
bool designer_undo_cmd(IdeApp& app);
bool designer_redo_cmd(IdeApp& app);
size_t find_container_unit_at_form_point(const IdeApp& app, int32_t form_x, int32_t form_y);
void place_component_at_rect(IdeApp& app, const char* comp_name_utf8, uint32_t explicit_data_type,
                             int32_t x, int32_t y, int32_t w, int32_t h, bool use_default_size,
                             uint32_t explicit_parent_id = 0);
void place_component_from_toolbox(IdeApp& app, const char* comp_name_utf8, uint32_t explicit_data_type = 0u);
alg_widget resolve_active_form_code_editor(IdeApp& app, bool activate_tab,
                                           int32_t* out_asm_idx = nullptr,
                                           bool create_if_missing = false);
std::string active_form_assembly_source_utf8(IdeApp& app);
void refresh_prop_event_combo(IdeApp& app);
void select_designer_units(IdeApp& app, std::vector<size_t> units, size_t fallback_primary = 0);
int32_t find_sub_first_body_row(alg_widget ed, int32_t sub_row);
bool focus_or_append_event_handler(IdeApp& app, const std::string& handler_name, const std::string& decl_block);
bool open_or_create_unit_event(IdeApp& app, size_t unit_index, const core::UnitEventOption& ev);
bool open_default_unit_event(IdeApp& app, size_t unit_index);
bool open_or_create_menu_click_event(IdeApp& app, const std::string& menu_name);
std::vector<size_t> current_designer_child_selection(const IdeApp& app);
bool delete_selected_designer_units(IdeApp& app);
bool copy_selected_designer_units(IdeApp& app, bool cut = false);
bool paste_designer_units(IdeApp& app);
void set_selected_units_locked(IdeApp& app, bool lock_state);
bool nudge_selected_designer_units(IdeApp& app, int32_t dx, int32_t dy, bool resize_mode);
bool apply_designer_alignment(IdeApp& app, core::DesignerAlignOp op);
bool reorder_selected_designer_units_zorder(IdeApp& app, bool bring_to_front);
bool handle_design_form_menubar_click(IdeApp& app, float click_x, float bar_left, float bar_bottom,
                                      bool open_editor_direct);
void show_designer_context_menu(IdeApp& app, float wx, float wy);
bool copy_prop_grid_row_value(IdeApp& app, int32_t row);
int32_t show_prop_grid_context_menu(IdeApp& app, int32_t row, float wx, float wy);
bool is_prop_multiline_text_ellipsis(const FnePropertyItem& p);
std::string format_prop_single_line_preview(std::string_view raw, size_t max_bytes = 256u);
std::string normalize_prop_text_newlines(std::string_view text, bool use_crlf);
bool apply_prop_grid_blob_change(IdeApp& app, int32_t row, const std::vector<uint8_t>& blob,
                                 const char* verb_utf8 = nullptr);
bool apply_prop_grid_value_change(IdeApp& app, int32_t row, const std::string& v, uint32_t col);
void invoke_unit_customize_property(IdeApp& app, size_t uidx, int32_t prop_index, const std::string& prop_name);
void handle_prop_grid_action(IdeApp& app, int32_t row);
void mount_win32_dsl_panel(IdeApp& app, alg_widget page, alg_widget parent_row);
void sync_win32_dsl_panel(IdeApp& app, bool force = false);
void refresh_win32_dsl_panel_theme(IdeApp& app);

} // namespace easycore_ide
