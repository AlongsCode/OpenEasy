#pragma once

#include "ide_app.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace easycore_ide {

inline constexpr float kDesignerScrollBarThick = 14.0f;

struct DesignerTrayChip {
    size_t      unit_idx = 0;
    alg_rect    rect{};
    std::string label;
    std::string type_tag;
};

struct DesignerTrayLayout {
    bool                          visible = false;
    bool                          armed_nonvisual = false;
    size_t                        total_count = 0;
    size_t                        overflow_count = 0;
    alg_rect                      band{};
    alg_rect                      header{};
    alg_rect                      toggle_btn{};
    std::vector<DesignerTrayChip> chips;
};

struct DesignerCanvasCtx {
    alg_widget           self = 0;
    IdeApp&              app;
    DesignerCanvasState* st = nullptr;
    IDesignerProvider&   designer;
    bool                 portable = false;
    bool                 canvas_editable = false;
    bool                 overlay = false;
    alg_rect             b{};
    DesignerTrayLayout   tray;
    float                sx = 0.0f;
    float                sy = 0.0f;
    alg_rect             form_dst{};
    float                cli_off_x = 0.0f;
    float                cli_off_y = 0.0f;
    alg_rect             form_client{};
};

inline bool designer_pt_in_rect(float px, float py, const alg_rect& r) noexcept {
    return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
}

// Tray layout & rendering (ide_designer_tray.cpp)
bool               is_nonvisual_unit_type(const IdeApp& app, uint32_t data_type);
DesignerTrayLayout compute_designer_tray_layout_cached(alg_widget self, const IdeApp& app,
                                                       DesignerCanvasState* st,
                                                       const alg_rect& b, bool portable);
void               paint_designer_tray(alg_widget self, const IdeApp& app,
                                       const DesignerCanvasState* st, alg_canvas* canvas,
                                       const DesignerTrayLayout& tray,
                                       const std::vector<size_t>& sel_list);

// Hit-testing & drag state helpers (ide_designer_drag.cpp)
size_t              designer_hit_tray_chip(const DesignerCanvasCtx& ctx, float wx, float wy);
bool                designer_is_hosted_in_tray(const DesignerCanvasCtx& ctx, const FneLiveUnit& u);
size_t              designer_hit_child_unit(const DesignerCanvasCtx& ctx, float wx, float wy);
std::vector<size_t> designer_active_sel_list(const DesignerCanvasCtx& ctx);
int                 designer_hit_selected_unit_handle(const DesignerCanvasCtx& ctx,
                                                      const std::vector<size_t>& sel_list,
                                                      float wx, float wy, size_t& out_unit);
void                designer_cancel_active_drag(const DesignerCanvasCtx& ctx);

// Canvas interaction handlers (ide_designer_drag.cpp / ide_designer_selection.cpp)
int32_t designer_canvas_handle_cursor_query(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_pointer_down(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_double_click(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_pointer_move(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_pointer_up(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_pointer_down_right(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);
int32_t designer_canvas_handle_key_down(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info);

} // namespace easycore_ide
