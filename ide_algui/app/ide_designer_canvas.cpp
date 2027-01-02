#include "ide_designer_provider.hpp"
#include "ide_designer_internal.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

static void apply_designer_scrollbar_theme(const IdeApp& app, DesignerCanvasState* st) {
    if (!st) return;
    const alg_color track_c = app.light_theme ? alg_color{226, 228, 234, 255}
                                              : alg_color{34, 34, 36, 255};
    const alg_color thumb_c = app.light_theme ? alg_color{166, 174, 186, 230}
                                              : alg_color{96, 102, 114, 230};
    const alg_color thumb_h = app.light_theme ? alg_color{130, 140, 156, 255}
                                              : alg_color{134, 142, 158, 255};
    const alg_color arrow_c = app.light_theme ? alg_color{90, 98, 112, 255}
                                              : alg_color{180, 186, 198, 255};
    const alg_widget bars[2] = {st->hbar, st->vbar};
    for (alg_widget bar : bars) {
        if (!bar) continue;
        alg_widget_set_style_number(bar, ALGUI_STYLE_SCROLLBAR_RADIUS, 2.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_TRACK_COLOR, track_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_h, ALG_STATE_HOVER);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_h, ALG_STATE_PRESSED);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_ARROW_COLOR, arrow_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_ARROW_BACKGROUND, track_c, ALG_STYLE_ANY_STATE);
    }
    st->theme_applied = true;
    st->theme_light = app.light_theme;
}

static void on_designer_scrollbar_changed(alg_widget bar, float value, void* u) {
    auto* st = static_cast<DesignerCanvasState*>(u);
    if (!st || st->magic != kDesignerMagic || st->scroll_syncing || !st->app) return;
    if (bar == st->hbar) {
        st->scroll_x = std::clamp(value, 0.0f, st->max_scroll_x);
    } else if (bar == st->vbar) {
        st->scroll_y = std::clamp(value, 0.0f, st->max_scroll_y);
    }
    IdeApp& app = *st->app;
    const alg_widget owner = alg_widget_parent(bar);
    if (owner && owner == app.universal.overlay) {
        universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
        alg_widget_invalidate(owner);
        return;
    }
    if (active_designer(app).kind() != DesignerKind::Universal && app.native_host &&
        !app.fne_host.is_bridged() && !is_project_windowless(app) && owner) {
        const alg_rect cb = alg_widget_get_bounds(owner);
        const alg_rect host_r{cb.x + static_cast<float>(app.form_x) - st->scroll_x,
                              cb.y + static_cast<float>(app.form_y) - st->scroll_y,
                              static_cast<float>(app.form_w),
                              static_cast<float>(app.form_h)};
        alg_widget_set_bounds(app.native_host, &host_r);
        if (app.window) alg_window_sync_native_hosts(app.window);
    }
    if (owner) alg_widget_invalidate(owner);
}

static void ensure_designer_scrollbars(alg_widget canvas, IdeApp& app, DesignerCanvasState* st) {
    if (!canvas || !st ||
        (active_designer(app).kind() == DesignerKind::Universal && canvas != app.universal.overlay)) return;
    if (st->hbar && st->vbar) return;
    const alg_rect zero{0.0f, 0.0f, 0.0f, 0.0f};
    if (!st->hbar) {
        st->hbar = alg_widget_create_ex(canvas, ALGUI_CLASS_SCROLLBAR, &zero);
        if (st->hbar) {
            algui_scrollbar_set_vertical(st->hbar, 0);
            alg_widget_set_focusable(st->hbar, 0);
            alg_widget_set_visible(st->hbar, 0);
            algui_scrollbar_on_change(st->hbar, &on_designer_scrollbar_changed, st);
        }
    }
    if (!st->vbar) {
        st->vbar = alg_widget_create_ex(canvas, ALGUI_CLASS_SCROLLBAR, &zero);
        if (st->vbar) {
            algui_scrollbar_set_vertical(st->vbar, 1);
            alg_widget_set_focusable(st->vbar, 0);
            alg_widget_set_visible(st->vbar, 0);
            algui_scrollbar_on_change(st->vbar, &on_designer_scrollbar_changed, st);
        }
    }
    apply_designer_scrollbar_theme(app, st);
}

void sync_designer_scrollbars(alg_widget canvas) {
    if (!canvas) return;
    auto* raw = alg_widget_user_data(canvas);
    auto* st = static_cast<DesignerCanvasState*>(raw);
    if (!st || st->magic != kDesignerMagic || !st->app) return;
    IdeApp& app = *st->app;
    const alg_rect b = alg_widget_get_bounds(canvas);
    const bool is_uni = (active_designer(app).kind() == DesignerKind::Universal);
    const bool is_uni_overlay = (canvas == app.universal.overlay && canvas != 0);
    if (is_uni && !is_uni_overlay) {
        st->scroll_x = 0.0f;
        st->scroll_y = 0.0f;
        st->max_scroll_x = 0.0f;
        st->max_scroll_y = 0.0f;
        st->view_w = b.w;
        st->view_h = b.h;
        return;
    }
    ensure_designer_scrollbars(canvas, app, st);
    if (!st->theme_applied || st->theme_light != app.light_theme) {
        apply_designer_scrollbar_theme(app, st);
    }

    const DesignerTrayLayout tray = compute_designer_tray_layout_cached(canvas, app, st, b, is_uni_overlay);
    const float tray_h = (!is_uni_overlay && tray.visible) ? tray.band.h : 0.0f;
    const float avail_h = std::max(1.0f, b.h - tray_h);
    st->tray_h = tray_h;

    const float cw = is_project_windowless(app)
                         ? 0.0f
                         : std::max(0.0f, static_cast<float>(app.form_x + app.form_w) + 28.0f);
    const float ch = is_project_windowless(app)
                         ? 0.0f
                         : std::max(0.0f, static_cast<float>(app.form_y + app.form_h) + 28.0f);

    bool need_h = (b.w > 1.0f) && (cw > b.w + 0.5f);
    bool need_v = (avail_h > 1.0f) && (ch > avail_h + 0.5f);
    for (int pass = 0; pass < 2; ++pass) {
        const float vw_p = std::max(1.0f, b.w - (need_v ? kDesignerScrollBarThick : 0.0f));
        const float vh_p = std::max(1.0f, avail_h - (need_h ? kDesignerScrollBarThick : 0.0f));
        need_h = (b.w > 1.0f) && (cw > vw_p + 0.5f);
        need_v = (avail_h > 1.0f) && (ch > vh_p + 0.5f);
    }
    const float vw = std::max(1.0f, b.w - (need_v ? kDesignerScrollBarThick : 0.0f));
    const float vh = std::max(1.0f, avail_h - (need_h ? kDesignerScrollBarThick : 0.0f));
    const float max_sx = need_h ? std::max(0.0f, cw - vw) : 0.0f;
    const float max_sy = need_v ? std::max(0.0f, ch - vh) : 0.0f;

    st->view_w = vw;
    st->view_h = vh;
    st->max_scroll_x = max_sx;
    st->max_scroll_y = max_sy;
    st->scroll_x = std::clamp(st->scroll_x, 0.0f, max_sx);
    st->scroll_y = std::clamp(st->scroll_y, 0.0f, max_sy);

    st->scroll_syncing = true;
    if (st->vbar) {
        if (need_v && b.w > kDesignerScrollBarThick && vh > 2.0f) {
            const alg_rect vr{b.x + vw, b.y, kDesignerScrollBarThick, vh};
            alg_widget_set_visible(st->vbar, 1);
            alg_widget_set_bounds(st->vbar, &vr);
            algui_scrollbar_set_range(st->vbar, max_sy, vh, 40.0f);
            algui_scrollbar_set_value(st->vbar, st->scroll_y);
        } else {
            alg_widget_set_visible(st->vbar, 0);
        }
    }
    if (st->hbar) {
        if (need_h && avail_h > kDesignerScrollBarThick && vw > 2.0f) {
            const alg_rect hr{b.x, b.y + vh, vw, kDesignerScrollBarThick};
            alg_widget_set_visible(st->hbar, 1);
            alg_widget_set_bounds(st->hbar, &hr);
            algui_scrollbar_set_range(st->hbar, max_sx, vw, 40.0f);
            algui_scrollbar_set_value(st->hbar, st->scroll_x);
        } else {
            alg_widget_set_visible(st->hbar, 0);
        }
    }
    st->scroll_syncing = false;
    if (is_uni_overlay && !app.universal.preview) {
        universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
    }
}

void reset_designer_scroll(alg_widget canvas) {
    if (!canvas) return;
    auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas));
    if (!st || st->magic != kDesignerMagic) return;
    st->scroll_x = 0.0f;
    st->scroll_y = 0.0f;
    sync_designer_scrollbars(canvas);
}

void designer_scroll_offset(alg_widget canvas, float& out_x, float& out_y) {
    out_x = 0.0f;
    out_y = 0.0f;
    if (!canvas) return;
    auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas));
    if (!st || st->magic != kDesignerMagic) return;
    out_x = st->scroll_x;
    out_y = st->scroll_y;
}

void designer_handle_rects(const alg_rect& canvas_b, const IdeApp& app, alg_rect out[8],
                           float scroll_x, float scroll_y) {
    const alg_rect fr{canvas_b.x + static_cast<float>(app.form_x) - scroll_x,
                      canvas_b.y + static_cast<float>(app.form_y) - scroll_y,
                      static_cast<float>(app.form_w),
                      static_cast<float>(app.form_h)};
    tracker_handle_rects(fr, out);
}

static int32_t handle_designer_paint(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info) {
    if (!info->canvas) return 0;
    IdeApp& app = ctx.app;
    DesignerCanvasState* st = ctx.st;
    const alg_rect& b = ctx.b;
    const DesignerTrayLayout& tray = ctx.tray;

    const alg_color canvas_bg = app.light_theme ? alg_color{236, 236, 242, 255}
                                                : alg_color{40, 40, 41, 255};
    if (!ctx.overlay) alg_canvas_fill_rect(info->canvas, &b, canvas_bg);
    if ((!ctx.portable || ctx.overlay) && st->hbar && st->vbar &&
        (!st->theme_applied || st->theme_light != app.light_theme)) {
        apply_designer_scrollbar_theme(app, st);
    }
    if ((!ctx.portable || ctx.overlay) && st->hbar && st->vbar &&
        alg_widget_is_visible(st->hbar) && alg_widget_is_visible(st->vbar)) {
        const alg_color corner_bg = app.light_theme ? alg_color{226, 228, 234, 255}
                                                    : alg_color{34, 34, 36, 255};
        const alg_rect corner{b.x + st->view_w, b.y + st->view_h,
                              std::max(0.0f, b.w - st->view_w),
                              std::max(0.0f, (tray.visible ? (tray.band.y - b.y) : b.h) - st->view_h)};
        alg_canvas_fill_rect(info->canvas, &corner, corner_bg);
    }
    if (ctx.portable && !ctx.overlay) return 1;
    if (is_project_windowless(app)) return 1;

    struct CanvasClipGuard {
        alg_canvas* canvas = nullptr;
        ~CanvasClipGuard() {
            if (canvas) alg_canvas_pop_clip(canvas);
        }
    } vp_clip;
    if (!ctx.portable || ctx.overlay) {
        const float vw = (st->view_w > 0.0f) ? st->view_w : b.w;
        const float vh = (st->view_h > 0.0f) ? st->view_h : b.h;
        const alg_rect vp_rect{b.x, b.y, vw, vh};
        alg_canvas_push_clip_rect(info->canvas, &vp_rect);
        vp_clip.canvas = info->canvas;
    }

    const alg_rect& dst = ctx.form_dst;
    const alg_rect& form_client = ctx.form_client;
    const auto sel_list = designer_active_sel_list(ctx);

    // 64 位 Skia 桥接模式：直接从 32 位沙盒共享内存生成的 alg_image 绘制窗体画面（零 HWND 接触）
    if (ctx.overlay || (ctx.canvas_editable && app.designer_frame_img != 0)) {
        if (!ctx.overlay) {
            alg_canvas_draw_round_rect_shadow(
                info->canvas, &dst, 4.0f, 0.0f, 6.0f, 16.0f, 0.0f,
                app.light_theme ? alg_color{15, 23, 42, 42} : alg_color{0, 0, 0, 128});
            alg_canvas_draw_round_rect_shadow(
                info->canvas, &dst, 4.0f, 0.0f, 1.5f, 4.0f, 0.0f,
                app.light_theme ? alg_color{15, 23, 42, 24} : alg_color{0, 0, 0, 72});
            alg_canvas_draw_image(info->canvas, app.designer_frame_img, &dst, 255);
        }
        const auto& units = ctx.designer.units(app);
        std::unordered_map<uint32_t, size_t> paint_id_to_idx;
        const bool use_fast_map = (!units.empty() &&
                                   (sel_list.size() > 1u || st->drag_preview_rects.size() > 1u));
        if (use_fast_map) {
            paint_id_to_idx.reserve(units.size());
            for (size_t k = 1; k < units.size(); ++k) {
                if (units[k].id != 0u) paint_id_to_idx.try_emplace(units[k].id, k);
            }
        }
        const uint32_t paint_root_id = units.empty() ? 0u : units.front().id;
        auto paint_unit_origin = [&](size_t uidx, float& ox, float& oy) {
            if (!use_fast_map) {
                unit_origin_in_form_client(units, uidx, ox, oy);
                return;
            }
            ox = 0.0f;
            oy = 0.0f;
            uint32_t pid = units[uidx].parent_id;
            for (int hop = 0; hop < 16 && pid != 0u && pid != paint_root_id; ++hop) {
                auto it = paint_id_to_idx.find(pid);
                if (it == paint_id_to_idx.end() || it->second == uidx) break;
                const auto& pu = units[it->second];
                ox += static_cast<float>(pu.left);
                oy += static_cast<float>(pu.top);
                pid = pu.parent_id;
            }
        };
        auto paint_unit_rect = [&](size_t uidx) -> alg_rect {
            float ox = 0.0f, oy = 0.0f;
            paint_unit_origin(uidx, ox, oy);
            const auto& u = units[uidx];
            return {form_client.x + ox + static_cast<float>(u.left),
                    form_client.y + oy + static_cast<float>(u.top),
                    static_cast<float>(u.width),
                    static_cast<float>(u.height)};
        };
        auto paint_parent_clip = [&](size_t uidx) -> alg_rect {
            if (!use_fast_map) return unit_parent_clip_in_canvas(units, uidx, form_client);
            const uint32_t pid = units[uidx].parent_id;
            if (pid == 0u || pid == paint_root_id) return form_client;
            auto it = paint_id_to_idx.find(pid);
            if (it != paint_id_to_idx.end() && it->second != uidx) {
                return intersect_rects(form_client, paint_unit_rect(it->second));
            }
            return form_client;
        };

        if (!sel_list.empty()) {
            for (size_t si = 0; si < sel_list.size(); ++si) {
                const size_t uidx = sel_list[si];
                if (uidx >= units.size() || designer_is_hosted_in_tray(ctx, units[uidx]) ||
                    !units[uidx].design_visible) {
                    continue;
                }
                const bool primary = (si == 0);
                const bool locked = is_designer_unit_locked(app, uidx);
                const alg_rect clip = paint_parent_clip(uidx);
                if (clip.w <= 0.0f || clip.h <= 0.0f) continue;
                const alg_rect ur = paint_unit_rect(uidx);
                alg_rect uh[8];
                unit_handle_rects(ur, uh);
                alg_canvas_push_clip_rect(info->canvas, &clip);
                // 锁定组件画空心框手柄（直观标示不可拖）；未锁定主选深蓝实心、次选白芯蓝框
                draw_classic_tracker_handles(info->canvas, uh, locked ? 0u : 0xFFu,
                                             primary, /*light_canvas=*/true);
                alg_canvas_pop_clip(info->canvas);
            }
        }

        // 原版虚线拖拉预览：组件移动(100) / 组件8手柄缩放(110..117)，逐项按父容器客户区严格裁剪(0x51BF4C)
        if (st->drag_active && (st->drag_handle == 100 || (st->drag_handle >= 110 && st->drag_handle <= 117)) &&
            !st->drag_preview_rects.empty()) {
            std::vector<alg_rect> root_clipped_rects;
            root_clipped_rects.reserve(st->drag_preview_rects.size());
            for (const auto& [uidx, pr] : st->drag_preview_rects) {
                if (uidx >= units.size()) continue;
                const uint32_t pid = units[uidx].parent_id;
                const bool is_root_child = (pid == 0u || pid == paint_root_id);
                float ox = 0.0f, oy = 0.0f;
                if (!is_root_child) paint_unit_origin(uidx, ox, oy);
                const alg_rect dr{form_client.x + ox + static_cast<float>(pr.left),
                                  form_client.y + oy + static_cast<float>(pr.top),
                                  static_cast<float>(pr.width),
                                  static_cast<float>(pr.height)};
                if (is_root_child) {
                    root_clipped_rects.push_back(dr);
                } else {
                    const alg_rect clip = paint_parent_clip(uidx);
                    if (clip.w <= 0.0f || clip.h <= 0.0f) continue;
                    alg_canvas_push_clip_rect(info->canvas, &clip);
                    draw_dotted_drag_rect(info->canvas, dr);
                    alg_canvas_pop_clip(info->canvas);
                }
            }
            if (!root_clipped_rects.empty() && form_client.w > 0.0f && form_client.h > 0.0f) {
                alg_canvas_push_clip_rect(info->canvas, &form_client);
                draw_dotted_drag_rects_batched(info->canvas, root_clipped_rects);
                alg_canvas_pop_clip(info->canvas);
            }
        }

        // 原版虚线框选(200) & 组件箱虚线拖放放置(300)：
        // 窗体内起拖/组件箱放置裁剪在 form_client 内，画布外起拖不裁剪
        if ((st->drag_handle == 200 || st->drag_handle == 300) && st->drag_active) {
            const float rx0 = b.x + std::min(st->drag_x0, st->cur_x);
            const float ry0 = b.y + std::min(st->drag_y0, st->cur_y);
            const float rw  = std::fabs(st->cur_x - st->drag_x0);
            const float rh  = std::fabs(st->cur_y - st->drag_y0);
            if (rw >= 2.0f || rh >= 2.0f) {
                const alg_rect mr{rx0, ry0, rw, rh};
                const bool clip_to_client = (st->drag_handle == 300 || st->drag_marquee_in_form);
                if (clip_to_client) alg_canvas_push_clip_rect(info->canvas, &form_client);
                draw_dotted_drag_rect(info->canvas, mr, /*with_translucent_fill=*/true);
                if (clip_to_client) alg_canvas_pop_clip(info->canvas);
            }
        }
    }

    // 仅当选中基底窗体自己（无子组件选中）时画主窗体 8 手柄（右/下/右下 3 实心深蓝 + 其余 5 空心白框，原版 0x64 掩码）
    if (sel_list.empty()) {
        alg_rect handles[8];
        designer_handle_rects(b, app, handles, ctx.sx, ctx.sy);
        draw_classic_tracker_handles(info->canvas, handles, is_debug_readonly(app) ? 0u : kDesignerFormHandleMask,
                                     /*primary_solid=*/true, app.light_theme);
    }

    // 拖拽主窗体 E/SE/S 手柄时的 1px 虚线预览框（画布级不裁剪，支持向画布外拉大窗体）
    if (st->drag_active && st->drag_handle >= 0 && st->drag_handle < 8 &&
        st->preview_form_w > 0 && st->preview_form_h > 0) {
        const alg_rect fpr{dst.x, dst.y,
                           static_cast<float>(st->preview_form_w),
                           static_cast<float>(st->preview_form_h)};
        draw_dotted_drag_rect(info->canvas, fpr);
    }
    if (vp_clip.canvas) {
        alg_canvas_pop_clip(vp_clip.canvas);
        vp_clip.canvas = nullptr;
    }
    if (tray.visible) {
        paint_designer_tray(ctx.self, app, st, info->canvas, tray, sel_list);
    }
    return 1;
}

static int32_t handle_designer_wheel(const DesignerCanvasCtx& ctx, const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    DesignerCanvasState* st = ctx.st;
    if ((ctx.portable && !ctx.overlay) || is_project_windowless(app) || !info || info->delta == 0.0f) {
        return 0;
    }
    sync_designer_scrollbars(ctx.self);
    const bool want_horiz = (info->shift != 0) ||
                            (st->max_scroll_y <= 0.5f && st->max_scroll_x > 0.5f);
    const float step_px = (info->alt != 0) ? 180.0f : 48.0f;
    bool changed = false;
    if (want_horiz && st->max_scroll_x > 0.5f) {
        const float next_x = std::clamp(st->scroll_x - info->delta * step_px, 0.0f, st->max_scroll_x);
        if (std::fabs(next_x - st->scroll_x) > 0.05f) {
            st->scroll_x = next_x;
            changed = true;
        }
    } else if (!want_horiz && st->max_scroll_y > 0.5f) {
        const float next_y = std::clamp(st->scroll_y - info->delta * step_px, 0.0f, st->max_scroll_y);
        if (std::fabs(next_y - st->scroll_y) > 0.05f) {
            st->scroll_y = next_y;
            changed = true;
        }
    } else {
        return 0;
    }
    if (changed) {
        st->scroll_syncing = true;
        if (st->hbar) algui_scrollbar_set_value(st->hbar, st->scroll_x);
        if (st->vbar) algui_scrollbar_set_value(st->vbar, st->scroll_y);
        st->scroll_syncing = false;
        if (ctx.overlay) {
            universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
        } else if (app.native_host && !app.fne_host.is_bridged()) {
            const alg_rect host_r{ctx.b.x + static_cast<float>(app.form_x) - st->scroll_x,
                                  ctx.b.y + static_cast<float>(app.form_y) - st->scroll_y,
                                  static_cast<float>(app.form_w),
                                  static_cast<float>(app.form_h)};
            alg_widget_set_bounds(app.native_host, &host_r);
            if (app.window) alg_window_sync_native_hosts(app.window);
        }
        alg_widget_invalidate(ctx.self);
    }
    return 1;
}

int32_t ALG_CALL designer_canvas_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*) {
    auto raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) DesignerCanvasState();
        st->magic = kDesignerMagic;
        return 1;
    }
    auto* st = static_cast<DesignerCanvasState*>(raw);
    if (event == ALG_WE_DESTROY) { st->~DesignerCanvasState(); return 0; }
    if (st->magic != kDesignerMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    auto& designer = active_designer(app);
    if (designer.kind() == DesignerKind::MobileNative) return 0;
    const bool portable = (designer.kind() == DesignerKind::Universal);
    const bool canvas_editable = designer.supports_preview(app);
    const bool overlay = portable && self == app.universal.overlay;
    if (portable && !overlay && self != app.universal.canvas) return 0;
    if (portable && !overlay && event != ALG_WE_RESIZE && event != ALG_WE_PAINT) return 0;
    const alg_rect b = alg_widget_get_bounds(self);
    DesignerTrayLayout tray = compute_designer_tray_layout_cached(self, app, st, b, portable || overlay);
    if (!portable && !overlay && std::fabs((tray.visible ? tray.band.h : 0.0f) - st->tray_h) > 0.5f) {
        sync_designer_scrollbars(self);
    }
    const float sx = (!portable || overlay) ? st->scroll_x : 0.0f;
    const float sy = (!portable || overlay) ? st->scroll_y : 0.0f;
    const alg_rect form_dst{b.x + static_cast<float>(app.form_x) - sx,
                            b.y + static_cast<float>(app.form_y) - sy,
                            static_cast<float>(app.form_w),
                            static_cast<float>(app.form_h)};
    const DesignerClientSize cli = designer.client_size(app);
    const float cli_off_x = static_cast<float>(cli.offset_x);
    const float cli_off_y = static_cast<float>(cli.offset_y);
    const float cli_w = static_cast<float>(std::max<int32_t>(0, cli.width));
    const float cli_h = static_cast<float>(std::max<int32_t>(0, cli.height));
    const alg_rect form_client{form_dst.x + cli_off_x, form_dst.y + cli_off_y, cli_w, cli_h};

    DesignerCanvasCtx ctx{
        self, app, st, designer, portable, canvas_editable, overlay,
        b, std::move(tray), sx, sy, form_dst, cli_off_x, cli_off_y, form_client
    };

    switch (event) {
        case ALG_WE_PAINT:
            return handle_designer_paint(ctx, info);
        case ALG_WE_RESIZE:
            if (!overlay) {
                const bool is_active_vis =
                    is_active_tab_form(app) &&
                    (self == active_designer_canvas(app) || (portable && self == app.universal.canvas)) &&
                    alg_widget_is_visible(self) != 0;
                if (!is_active_vis) return 1;
                sync_designer_scrollbars(self);
                if (!portable && app.fne_host.is_bridged()) {
                    // Bridged Win32 forms live offscreen at independent geometry (app.form_w/h);
                    // viewport/dock resizes never need SyncForm/RenderForm/DSL IPC unless no frame exists yet.
                    if (!app.designer_frame_img && designer.is_ready(app)) {
                        sync_native_form(app);
                    } else {
                        alg_widget_invalidate(self);
                    }
                } else {
                    sync_native_form(app);
                }
            }
            return 1;
        case ALG_WE_WHEEL:
            return handle_designer_wheel(ctx, info);
        case ALG_WE_CURSOR_QUERY:
            return designer_canvas_handle_cursor_query(ctx, info);
        case ALG_WE_POINTER_DOWN:
            return designer_canvas_handle_pointer_down(ctx, info);
        case ALG_WE_DOUBLE_CLICK:
            return designer_canvas_handle_double_click(ctx, info);
        case ALG_WE_POINTER_MOVE:
            return designer_canvas_handle_pointer_move(ctx, info);
        case ALG_WE_POINTER_UP:
            return designer_canvas_handle_pointer_up(ctx, info);
        case ALG_WE_KEY_DOWN:
            return designer_canvas_handle_key_down(ctx, info);
        case ALG_WE_POINTER_DOWN_RIGHT:
            return designer_canvas_handle_pointer_down_right(ctx, info);
        default:
            return 0;
    }
}

void attach_native_form(IdeApp& app) {
    if (app.fne_host.is_bridged()) {
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (app.fne_host.core_loaded()) {
            std::string fne_err;
            app.fne_host.set_grid_options(app.show_grid,
                                          std::clamp(app.general_settings.grid_width, 2, 64),
                                          std::clamp(app.general_settings.grid_height, 2, 64));
            if (app.fne_host.create_demo_form(alg_native_handle{}, app.form_w, app.form_h, app.form_title, fne_err)) {
                refresh_designer_frame(app);
                return;
            }
            app.fne_init_error = fne_err;
        }
        return;
    }
    if (!app.native_host) return;
    if (app.fne_host.core_loaded()) {
        std::string fne_err;
        if (app.fne_host.create_demo_form(alg_native_host_handle(app.native_host),
                                          app.form_w, app.form_h, app.form_title, fne_err)) {
            return;
        }
        app.fne_init_error = fne_err;
    }
    auto& ds = ensure_designer_subsystem(app);
    ec_design_form_desc fd{};
    fd.title_utf8 = app.form_title.c_str();
    fd.width = app.form_w;
    fd.height = app.form_h;
    fd.bg_rgb = ds.form_bg_rgb;
    fd.show_grid = app.show_grid ? 1 : 0;
    ds.design_form = ec_design_form_create(alg_native_host_handle(app.native_host), &fd);
}

} // namespace easycore_ide
