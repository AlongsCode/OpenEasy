#include "ide_designer_subsystem.hpp"
#include "ide_app.hpp"

#include <algorithm>
#include <cmath>

namespace easycore_ide {

void DesignerSubsystemDeleter::operator()(DesignerSubsystem* ptr) const noexcept {
    delete ptr;
}

DesignerSubsystem& ensure_designer_subsystem(IdeApp& app) {
    if (!app.designer) {
        app.designer.reset(new DesignerSubsystem{});
    }
    return *app.designer;
}

DesignerSubsystem* find_designer_subsystem(IdeApp& app) noexcept {
    return app.designer.get();
}

const DesignerSubsystem* find_designer_subsystem(const IdeApp& app) noexcept {
    return app.designer.get();
}

void destroy_designer_native_form(IdeApp& app) noexcept {
    if (auto* ds = find_designer_subsystem(app); ds && ds->design_form) {
        ec_design_form_destroy(ds->design_form);
        ds->design_form = nullptr;
    }
}

void tracker_handle_rects(const alg_rect& r, alg_rect out[8]) {
    const float x = std::floor(r.x);
    const float y = std::floor(r.y);
    const float w = std::floor(r.w);
    const float h = std::floor(r.h);
    constexpr float s = kDesignerHandleSize;
    // 原版 CRectTracker::GetHandleRect (0x5D7A85)：手柄内沿紧贴控件/窗体外侧，不遮挡边框
    const float hx[3] = {x - s, x + std::floor((w - s) * 0.5f), x + w};
    const float hy[3] = {y - s, y + std::floor((h - s) * 0.5f), y + h};
    out[0] = {hx[0], hy[0], s, s}; // NW
    out[1] = {hx[1], hy[0], s, s}; // N
    out[2] = {hx[2], hy[0], s, s}; // NE
    out[3] = {hx[2], hy[1], s, s}; // E
    out[4] = {hx[2], hy[2], s, s}; // SE
    out[5] = {hx[1], hy[2], s, s}; // S
    out[6] = {hx[0], hy[2], s, s}; // SW
    out[7] = {hx[0], hy[1], s, s}; // W
}

void unit_handle_rects(const alg_rect& ur, alg_rect out[8]) {
    tracker_handle_rects(ur, out);
}

// 绘制 1px 像素精确外框（无抗锯齿半像素发虚）
void fill_pixel_frame_1px(alg_canvas* canvas, const alg_rect& r, alg_color c) {
    if (!canvas || r.w < 1.0f || r.h < 1.0f) return;
    const float x = std::floor(r.x);
    const float y = std::floor(r.y);
    const float w = std::floor(r.w);
    const float h = std::floor(r.h);
    const alg_rect top{x, y, w, 1.0f};
    const alg_rect bot{x, y + h - 1.0f, w, 1.0f};
    alg_canvas_fill_rect(canvas, &top, c);
    if (h > 1.0f) alg_canvas_fill_rect(canvas, &bot, c);
    if (h > 2.0f) {
        const alg_rect left{x, y + 1.0f, 1.0f, h - 2.0f};
        const alg_rect right{x + w - 1.0f, y + 1.0f, 1.0f, h - 2.0f};
        alg_canvas_fill_rect(canvas, &left, c);
        if (w > 1.0f) alg_canvas_fill_rect(canvas, &right, c);
    }
}

// 原版 e.exe PaintHandles (sub_4FA250)：只画 8 个 7×7 手柄，无难看的彩色外描边线。
//   primary_solid=true  -> 实心手柄 1px 白框 + 5×5 深蓝 RGB(0,0,128)，空心手柄 1px 白框透明内芯
//   primary_solid=false -> 多选次选组件 1px 深蓝框 + 5×5 纯白内芯（一眼分清对齐主基准）
void draw_classic_tracker_handles(alg_canvas* canvas, const alg_rect handles[8],
                                  uint32_t solid_mask, bool primary_solid, bool light_canvas) {
    if (!canvas) return;
    const alg_color navy{0, 0, 128, 255};
    const alg_color white{255, 255, 255, 255};
    const alg_color hollow_border = light_canvas ? alg_color{96, 98, 112, 255}
                                                 : alg_color{235, 235, 240, 255};
    for (int i = 0; i < 8; ++i) {
        const alg_rect hr{std::floor(handles[i].x), std::floor(handles[i].y),
                          kDesignerHandleSize, kDesignerHandleSize};
        const alg_rect inner{hr.x + 1.0f, hr.y + 1.0f,
                             kDesignerHandleSize - 2.0f, kDesignerHandleSize - 2.0f};
        if ((solid_mask & (1u << i)) != 0u) {
            if (primary_solid) {
                alg_canvas_fill_rect(canvas, &hr, white);
                alg_canvas_fill_rect(canvas, &inner, navy);
            } else {
                alg_canvas_fill_rect(canvas, &hr, navy);
                alg_canvas_fill_rect(canvas, &inner, white);
            }
        } else {
            fill_pixel_frame_1px(canvas, hr, hollow_border);
        }
    }
}

// 矢量双色虚线拖拉预览框（单条 PathBuilder + 双相 Dash，替代逐像素 fill_rect 循环；
// 框选/组件箱放置可选叠加 6% 淡紫半透明选区底色，在深/浅画布与白底窗体上均锐利清晰）。
void draw_dotted_drag_rect(alg_canvas* canvas, const alg_rect& r_in, bool with_translucent_fill) {
    if (!canvas) return;
    const float x0 = std::floor(r_in.x);
    const float y0 = std::floor(r_in.y);
    const float w  = std::floor(r_in.w);
    const float h  = std::floor(r_in.h);
    if (w < 2.0f && h < 2.0f) return;

    if (with_translucent_fill && w >= 2.0f && h >= 2.0f) {
        const alg_rect fill_r{x0, y0, w, h};
        alg_canvas_fill_rect(canvas, &fill_r, alg_color{145, 132, 238, 16});
    }

    const float px0 = x0 + 0.5f;
    const float py0 = y0 + 0.5f;
    const float px1 = x0 + std::max(1.0f, w) - 0.5f;
    const float py1 = y0 + std::max(1.0f, h) - 0.5f;

    algui::PathBuilder pb;
    pb.move_to(px0, py0)
      .line_to(px1, py0)
      .line_to(px1, py1)
      .line_to(px0, py1)
      .close();

    static constexpr float kDash[2] = {4.0f, 3.0f};
    alg_path_stroke_desc sd{};
    sd.struct_size = sizeof(sd);
    sd.width = 1.0f;
    sd.cap = ALG_CAP_BUTT;
    sd.join = ALG_JOIN_MITER;
    sd.dash_intervals = kDash;
    sd.dash_count = 2;

    sd.dash_phase = 0.0f;
    pb.stroke(canvas, alg_color{248, 248, 255, 235}, &sd);

    sd.dash_phase = 3.5f;
    pb.stroke(canvas,
              with_translucent_fill ? alg_color{113, 96, 232, 240} : alg_color{24, 24, 30, 240},
              &sd);
}

// 批量绘制多个同裁剪区的双色虚线拖拉框（单次 PathBuilder + 2 次描边，避免多选 70+ 组件每帧建百余条 PathGeometry）
void draw_dotted_drag_rects_batched(alg_canvas* canvas, const std::vector<alg_rect>& rects) {
    if (!canvas || rects.empty()) return;
    algui::PathBuilder pb;
    bool any = false;
    for (const auto& r_in : rects) {
        const float x0 = std::floor(r_in.x);
        const float y0 = std::floor(r_in.y);
        const float w  = std::floor(r_in.w);
        const float h  = std::floor(r_in.h);
        if (w < 2.0f && h < 2.0f) continue;
        const float px0 = x0 + 0.5f;
        const float py0 = y0 + 0.5f;
        const float px1 = x0 + std::max(1.0f, w) - 0.5f;
        const float py1 = y0 + std::max(1.0f, h) - 0.5f;
        pb.move_to(px0, py0)
          .line_to(px1, py0)
          .line_to(px1, py1)
          .line_to(px0, py1)
          .close();
        any = true;
    }
    if (!any) return;
    static constexpr float kDash[2] = {4.0f, 3.0f};
    alg_path_stroke_desc sd{};
    sd.struct_size = sizeof(sd);
    sd.width = 1.0f;
    sd.cap = ALG_CAP_BUTT;
    sd.join = ALG_JOIN_MITER;
    sd.dash_intervals = kDash;
    sd.dash_count = 2;
    sd.dash_phase = 0.0f;
    pb.stroke(canvas, alg_color{248, 248, 255, 235}, &sd);
    sd.dash_phase = 3.5f;
    pb.stroke(canvas, alg_color{24, 24, 30, 240}, &sd);
}

int32_t snap_designer_grid(int32_t v, int32_t grid) {
    if (grid <= 1) return v;
    return static_cast<int32_t>(std::round(static_cast<double>(v) / static_cast<double>(grid))) * grid;
}

int32_t designer_handle_cursor(int handle_idx) {
#ifdef _WIN32
    constexpr int32_t kNWSE = ALG_CURSOR_SIZE_NWSE;
    constexpr int32_t kNESW = ALG_CURSOR_SIZE_NESW;
#else
    constexpr int32_t kNWSE = ALG_CURSOR_SIZE_ALL;
    constexpr int32_t kNESW = ALG_CURSOR_SIZE_ALL;
#endif
    switch (handle_idx) {
        case 0: case 4: return kNWSE;
        case 2: case 6: return kNESW;
        case 1: case 5: return ALG_CURSOR_SIZE_NS;
        case 3: case 7: return ALG_CURSOR_SIZE_WE;
        default:        return ALG_CURSOR_ARROW;
    }
}

int32_t designer_cross_cursor() {
#ifdef _WIN32
    return ALG_CURSOR_CROSS;
#else
    return ALG_CURSOR_SIZE_ALL;
#endif
}

alg_rect intersect_rects(const alg_rect& a, const alg_rect& b) {
    const float x0 = std::max(a.x, b.x);
    const float y0 = std::max(a.y, b.y);
    const float x1 = std::min(a.x + a.w, b.x + b.w);
    const float y1 = std::min(a.y + a.h, b.y + b.h);
    return {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
}

int unit_ancestor_depth(const std::vector<FneLiveUnit>& units, size_t idx) {
    if (idx == 0 || idx >= units.size() || units.empty()) return 0;
    const uint32_t root_id = units.front().id;
    uint32_t pid = units[idx].parent_id;
    int depth = 0;
    for (; depth < 16 && pid != 0 && pid != root_id; ++depth) {
        size_t found = 0;
        for (size_t k = 1; k < units.size(); ++k) {
            if (units[k].id == pid) { found = k; break; }
        }
        if (found == 0) break;
        pid = units[found].parent_id;
    }
    return depth;
}

bool unit_has_ancestor_in_selection(const std::vector<FneLiveUnit>& units, size_t idx,
                                    const std::vector<size_t>& sel) {
    if (idx == 0 || idx >= units.size() || units.empty()) return false;
    const uint32_t root_id = units.front().id;
    uint32_t pid = units[idx].parent_id;
    for (int depth = 0; depth < 16 && pid != 0 && pid != root_id; ++depth) {
        size_t found = 0;
        for (size_t k = 1; k < units.size(); ++k) {
            if (units[k].id == pid) { found = k; break; }
        }
        if (found == 0) break;
        if (std::find(sel.begin(), sel.end(), found) != sel.end()) return true;
        pid = units[found].parent_id;
    }
    return false;
}

// 递归累加父容器坐标（支持分组框 / 画板 / 选择夹等嵌套容器内的子组件精确命中、手柄与裁剪）
void unit_origin_in_form_client(const std::vector<FneLiveUnit>& units, size_t idx,
                                float& out_ox, float& out_oy) {
    out_ox = 0.0f;
    out_oy = 0.0f;
    if (idx == 0 || idx >= units.size() || units.empty()) return;
    const uint32_t root_id = units.front().id;
    uint32_t pid = units[idx].parent_id;
    for (int depth = 0; depth < 16 && pid != 0 && pid != root_id; ++depth) {
        size_t found = 0;
        for (size_t k = 1; k < units.size(); ++k) {
            if (units[k].id == pid) { found = k; break; }
        }
        if (found == 0) break;
        out_ox += static_cast<float>(units[found].left);
        out_oy += static_cast<float>(units[found].top);
        pid = units[found].parent_id;
    }
}

alg_rect unit_rect_in_canvas_coord(const std::vector<FneLiveUnit>& units, size_t idx,
                                   const alg_rect& form_client) {
    if (idx == 0 || idx >= units.size()) return {0, 0, 0, 0};
    float ox = 0.0f, oy = 0.0f;
    unit_origin_in_form_client(units, idx, ox, oy);
    const auto& u = units[idx];
    return {form_client.x + ox + static_cast<float>(u.left),
            form_client.y + oy + static_cast<float>(u.top),
            static_cast<float>(u.width),
            static_cast<float>(u.height)};
}

// 原版 0x51BF4C SetOutlineClip / 0x519AF0 DrawSelection：子组件手柄与虚线裁剪在父客户区内
alg_rect unit_parent_clip_in_canvas(const std::vector<FneLiveUnit>& units, size_t idx,
                                    const alg_rect& form_client) {
    if (idx == 0 || idx >= units.size() || units.empty()) return form_client;
    const uint32_t root_id = units.front().id;
    const uint32_t pid = units[idx].parent_id;
    if (pid == 0 || pid == root_id) return form_client;
    for (size_t k = 1; k < units.size(); ++k) {
        if (units[k].id == pid) {
            return intersect_rects(form_client, unit_rect_in_canvas_coord(units, k, form_client));
        }
    }
    return form_client;
}

} // namespace easycore_ide
