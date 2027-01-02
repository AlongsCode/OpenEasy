// ============================================================================
// AlGUI 面向对象的 Skia 高级自绘运行时、重放引擎与全局工具命令（槽位 17..21）
//
// 4 个原生 EDK RAII 封装对象（固定索引 0..3，永不随反射控件扩容漂移）：
//   - 类型 0: 画布       (Canvas)      —— 成员实现见 canvas_draw.cpp（槽位 22..70）
//   - 类型 1: 矢量路径   (CanvasPath)  —— 成员实现见 canvas_objects.cpp（槽位 71..84）
//   - 类型 2: 阻尼弹簧   (Spring)      —— 成员实现见 canvas_objects.cpp（槽位 85..96）
//   - 类型 3: 画布图像   (CanvasImage) —— 成员实现见 canvas_objects.cpp（槽位 97..106）
// ============================================================================

#include "canvas_internal.hpp"
#include "desktop_ext.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace algui_lib::detail {

CanvasRuntime::CanvasRuntime() = default;
CanvasRuntime::~CanvasRuntime() = default;

thread_local ReplayState* tl_immediate_replay = nullptr;
thread_local std::string  tl_immediate_box_name;

namespace {
std::mutex g_canvas_rt_mtx;
std::shared_ptr<CanvasRuntime> g_canvas_rt;
} // namespace

std::shared_ptr<CanvasRuntime> acquire_canvas_rt() {
    std::lock_guard<std::mutex> lk(g_canvas_rt_mtx);
    return g_canvas_rt;
}

// ----------------------------------------------------------------------------
// 重放引擎（带变换/图层/裁剪栈自动配平，绝不损坏 Skia 状态）
// ----------------------------------------------------------------------------

void execute_draw_cmd(ReplayState& st, const DrawCmd& cmd) {
    alg_canvas* cv = st.cv;
    if (!cv) return;
    switch (cmd.op) {
    case DrawOp::Clear: {
        const alg_rect full{0.0f, 0.0f, st.w, st.h};
        alg_canvas_fill_rect(cv, &full, cmd.c0);
        break;
    }
    case DrawOp::FillRect:
        alg_canvas_fill_rect(cv, &cmd.rect, cmd.c0);
        break;
    case DrawOp::StrokeRect:
        alg_canvas_stroke_rect(cv, &cmd.rect, cmd.c0, cmd.f0);
        break;
    case DrawOp::FillRoundRect:
        alg_canvas_fill_round_rect(cv, &cmd.rect, cmd.f0, cmd.c0);
        break;
    case DrawOp::StrokeRoundRect:
        alg_canvas_stroke_round_rect(cv, &cmd.rect, cmd.f0, cmd.c0, cmd.f1);
        break;
    case DrawOp::FillGradientRect:
        alg_canvas_fill_round_rect_gradient(cv, &cmd.rect, cmd.f0, cmd.c0, cmd.c1, cmd.i0);
        break;
    case DrawOp::StrokeSweepBorder: {
        alg_color stops[4]{cmd.c0, cmd.c1, cmd.c2, cmd.c0};
        const int32_t n = (cmd.i0 != 0) ? 4 : 3;
        if (n == 3) stops[2] = cmd.c0;
        alg_canvas_stroke_round_rect_sweep(cv, &cmd.rect, cmd.f0, cmd.f1,
                                           nullptr, stops, n, cmd.f2, cmd.f3);
        break;
    }
    case DrawOp::DrawRoundRectShadow:
        alg_canvas_draw_round_rect_shadow(cv, &cmd.rect, cmd.f0, cmd.f1, cmd.f2,
                                          cmd.f3, cmd.f4, cmd.c0);
        break;
    case DrawOp::FillEllipse:
        alg_canvas_fill_ellipse(cv, &cmd.rect, cmd.c0);
        break;
    case DrawOp::FillGradientEllipse:
        alg_canvas_fill_ellipse_gradient(cv, &cmd.rect, cmd.c0, cmd.c1);
        break;
    case DrawOp::FillRingSector:
        alg_canvas_fill_ring_sector(cv, &cmd.rect, cmd.f0, cmd.f1, cmd.f2, cmd.c0);
        break;
    case DrawOp::DrawLine: {
        const alg_path_cmd seg[2]{
            {ALG_PATH_MOVE_TO, cmd.f0, cmd.f1, 0, 0, 0, 0},
            {ALG_PATH_LINE_TO, cmd.f2, cmd.f3, 0, 0, 0, 0},
        };
        alg_path_stroke_desc d{};
        d.struct_size = sizeof(d);
        d.width = cmd.f4 > 0.0f ? cmd.f4 : 1.0f;
        d.cap = ALG_CAP_ROUND;
        d.join = ALG_JOIN_ROUND;
        d.glow_sigma = std::max(0.0f, cmd.f5);
        alg_canvas_stroke_path(cv, seg, 2, cmd.c0, &d);
        break;
    }
    case DrawOp::FillPath:
        if (!cmd.path.empty()) {
            alg_canvas_fill_path(cv, cmd.path.data(), static_cast<int32_t>(cmd.path.size()),
                                 cmd.c0, cmd.i0 ? ALG_FILL_EVEN_ODD : ALG_FILL_WINDING);
        }
        break;
    case DrawOp::StrokePath:
        if (!cmd.path.empty()) {
            alg_path_stroke_desc d{};
            d.struct_size = sizeof(d);
            d.width = cmd.f0 > 0.0f ? cmd.f0 : 1.0f;
            d.cap = ALG_CAP_ROUND;
            d.join = ALG_JOIN_ROUND;
            d.trim_enable = cmd.i0;
            d.trim_start = cmd.f1;
            d.trim_end = cmd.f2;
            d.glow_sigma = std::max(0.0f, cmd.f3);
            const float dash[2]{cmd.f4, cmd.f5};
            if (cmd.f4 > 0.0f && cmd.f5 > 0.0f) {
                d.dash_intervals = dash;
                d.dash_count = 2;
                d.dash_phase = cmd.f6;
            }
            alg_canvas_stroke_path(cv, cmd.path.data(), static_cast<int32_t>(cmd.path.size()),
                                   cmd.c0, &d);
        }
        break;
    case DrawOp::PushClipPath:
        if (!cmd.path.empty()) {
            alg_canvas_push_clip_path(cv, cmd.path.data(), static_cast<int32_t>(cmd.path.size()),
                                      cmd.i0 ? ALG_FILL_EVEN_ODD : ALG_FILL_WINDING);
            ++st.clips;
        }
        break;
    case DrawOp::PushClipRect:
        alg_canvas_push_clip_rect(cv, &cmd.rect);
        ++st.clips;
        break;
    case DrawOp::PushClipRoundRect:
        alg_canvas_push_clip_round_rect(cv, &cmd.rect, cmd.f0);
        ++st.clips;
        break;
    case DrawOp::PopClip:
        if (st.clips > 0) {
            alg_canvas_pop_clip(cv);
            --st.clips;
        }
        break;
    case DrawOp::PushTranslate:
        alg_canvas_push_translation(cv, cmd.f0, cmd.f1);
        st.xforms.push_back(XformKind::Translate);
        break;
    case DrawOp::PushRotate:
        alg_canvas_push_rotation(cv, cmd.f0, cmd.f1, cmd.f2);
        st.xforms.push_back(XformKind::Rotate);
        break;
    case DrawOp::PushScale:
        alg_canvas_push_scale(cv, cmd.f0, cmd.f1, cmd.f2, cmd.f3);
        st.xforms.push_back(XformKind::Scale);
        break;
    case DrawOp::PushSkew:
        alg_canvas_push_skew(cv, cmd.f0, cmd.f1, cmd.f2, cmd.f3);
        st.xforms.push_back(XformKind::Skew);
        break;
    case DrawOp::PushPerspective3D: {
        alg_transform_3d t{};
        t.struct_size = sizeof(t);
        t.cx = cmd.f0;
        t.cy = cmd.f1;
        t.perspective = cmd.f2;
        t.rotate_x_deg = cmd.f3;
        t.rotate_y_deg = cmd.f4;
        t.rotate_z_deg = cmd.f5;
        t.translate_x = cmd.f6;
        t.translate_y = cmd.f7;
        t.translate_z = static_cast<float>(cmd.i0) * 0.01f;
        alg_canvas_push_perspective_3d(cv, &t);
        st.xforms.push_back(XformKind::Perspective);
        break;
    }
    case DrawOp::PopTransform:
        st.pop_one_xform();
        break;
    case DrawOp::PushOpacityLayer: {
        const alg_rect* bp = (cmd.i0 != 0) ? &cmd.rect : nullptr;
        alg_canvas_push_opacity(cv, std::clamp(cmd.f0, 0.0f, 1.0f), bp);
        st.layers.push_back({false});
        break;
    }
    case DrawOp::PushBlurLayer: {
        alg_layer_filter_desc d{};
        d.struct_size = sizeof(d);
        d.flags = ALG_FILTER_BLUR;
        d.blur_sigma_x = std::max(0.0f, cmd.f0);
        d.blur_sigma_y = d.blur_sigma_x;
        const alg_rect* bp = (cmd.i0 != 0) ? &cmd.rect : nullptr;
        alg_canvas_push_filter_layer(cv, bp, &d);
        st.layers.push_back({false});
        break;
    }
    case DrawOp::PushGlassLayer: {
        if (cmd.f1 > 0.5f) {
            alg_canvas_push_clip_round_rect(cv, &cmd.rect, cmd.f1);
        } else {
            alg_canvas_push_clip_rect(cv, &cmd.rect);
        }
        alg_layer_filter_desc d{};
        d.struct_size = sizeof(d);
        d.flags = ALG_FILTER_BLUR | ALG_FILTER_BACKDROP;
        d.blur_sigma_x = std::max(0.0f, cmd.f0);
        d.blur_sigma_y = d.blur_sigma_x;
        alg_canvas_push_filter_layer(cv, &cmd.rect, &d);
        st.layers.push_back({true});
        break;
    }
    case DrawOp::PushGooeyLayer: {
        alg_layer_filter_desc d{};
        d.struct_size = sizeof(d);
        d.flags = ALG_FILTER_BLUR | ALG_FILTER_COLOR_MATRIX;
        d.blur_sigma_x = std::max(0.0f, cmd.f0);
        d.blur_sigma_y = d.blur_sigma_x;
        d.color_matrix[0]  = 1.0f;
        d.color_matrix[6]  = 1.0f;
        d.color_matrix[12] = 1.0f;
        d.color_matrix[18] = cmd.f1;
        d.color_matrix[19] = cmd.f2;
        const alg_rect* bp = (cmd.i0 != 0) ? &cmd.rect : nullptr;
        alg_canvas_push_filter_layer(cv, bp, &d);
        st.layers.push_back({false});
        break;
    }
    case DrawOp::PushShadowLayer: {
        alg_layer_filter_desc d{};
        d.struct_size = sizeof(d);
        d.flags = cmd.i0 ? ALG_FILTER_DROP_SHADOW_ONLY : ALG_FILTER_DROP_SHADOW;
        d.shadow_dx = cmd.f0;
        d.shadow_dy = cmd.f1;
        d.shadow_sigma_x = std::max(0.0f, cmd.f2);
        d.shadow_sigma_y = d.shadow_sigma_x;
        d.shadow_color = cmd.c0;
        alg_canvas_push_filter_layer(cv, nullptr, &d);
        st.layers.push_back({false});
        break;
    }
    case DrawOp::PopLayer:
        st.pop_one_layer();
        break;
    case DrawOp::DrawText: {
        const auto h = static_cast<alg_halign>(std::clamp(cmd.i0, 0, 2));
        const auto v = static_cast<alg_valign>(std::clamp(cmd.i1, 0, 2));
        if (cmd.i2 > 0) {
            alg_text_effect_desc fx{};
            fx.kind = ALG_TEXT_FX_PLAIN;
            fx.size_pt = cmd.f0;
            fx.weight = cmd.i2;
            fx.fill = cmd.c0;
            alg_canvas_draw_text_effect(cv, st.owner, cmd.text.c_str(), &cmd.rect, h, v, &fx);
        } else if (cmd.f0 > 0.0f) {
            alg_canvas_draw_text_sized(cv, st.owner, cmd.text.c_str(), &cmd.rect, cmd.c0, h, v, cmd.f0);
        } else {
            alg_canvas_draw_text(cv, st.owner, cmd.text.c_str(), &cmd.rect, cmd.c0, h, v);
        }
        break;
    }
    case DrawOp::DrawTextEffect: {
        alg_text_effect_desc fx{};
        fx.kind = std::clamp(cmd.i0, 0, 6);
        fx.size_pt = cmd.f0;
        fx.weight = cmd.i1 > 0 ? cmd.i1 : 700;
        fx.fill = cmd.c0;
        fx.fill_end = cmd.c1;
        fx.stroke = cmd.c2;
        fx.stroke_width = (cmd.c2.a > 0) ? 1.8f : 0.0f;
        fx.shadow = cmd.c3;
        fx.shadow_dx = 2.0f;
        fx.shadow_dy = 2.0f;
        fx.extrude_steps = 5;
        fx.gradient_angle_deg = 90.0f;
        alg_canvas_draw_text_effect(cv, st.owner, cmd.text.c_str(), &cmd.rect,
                                    ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, &fx);
        break;
    }
    case DrawOp::DrawImage:
        if (cmd.image_ref && cmd.image_ref->handle != 0) {
            const uint8_t alpha = static_cast<uint8_t>(std::clamp(cmd.i0, 0, 255));
            alg_canvas_draw_image(cv, cmd.image_ref->handle, &cmd.rect, alpha);
        }
        break;
    }
}

void canvas_emit(CanvasObj* obj, DrawCmd&& cmd) {
    if (obj && obj->recording) {
        obj->cmds.push_back(std::move(cmd));
    } else if (tl_immediate_replay) {
        execute_draw_cmd(*tl_immediate_replay, cmd);
    }
}

void complete_task_double(const abi::async_vtable* avt, int64_t tid, double val) {
    if (!avt || tid <= 0) return;
    abi::mdata_inf mv{};
    mv.m_double = val;
    mv.m_dtDataType = abi::sdt_double;
    avt->complete_mdata(tid, &mv);
    avt->release_task(tid);
}

void complete_task_bool(const abi::async_vtable* avt, int64_t tid, bool val) {
    if (!avt || tid <= 0) return;
    abi::mdata_inf mv{};
    mv.m_bool = val ? 1 : 0;
    mv.m_dtDataType = abi::sdt_bool;
    avt->complete_mdata(tid, &mv);
    avt->release_task(tid);
}

// ----------------------------------------------------------------------------
// PaintBox 宿主回调与 CanvasRuntime 生命周期
// ----------------------------------------------------------------------------

namespace {

void ALG_CALL paint_box_host_paint(alg_widget widget, alg_canvas* canvas,
                                   float width, float height, void* user) {
    auto* rt = static_cast<CanvasRuntime*>(user);
    if (!rt || !canvas) return;

    Handler user_cb = nullptr;
    std::vector<DrawCmd> cmds_snapshot;
    std::string box_name;
    {
        std::lock_guard<std::mutex> lk(rt->mtx);
        auto it = rt->by_widget.find(widget);
        if (it == rt->by_widget.end() || !it->second) return;
        PaintBoxSlot* slot = it->second.get();
        slot->width = width;
        slot->height = height;
        user_cb = slot->user_paint_handler;
        box_name = slot->name;
        cmds_snapshot = slot->front_cmds;
    }

    ReplayState st{};
    st.cv = canvas;
    st.owner = widget;
    st.w = width;
    st.h = height;

    if (user_cb) {
        ReplayState* prev = tl_immediate_replay;
        std::string prev_name = std::move(tl_immediate_box_name);
        tl_immediate_replay = &st;
        tl_immediate_box_name = box_name;
        user_cb();
        tl_immediate_replay = prev;
        tl_immediate_box_name = std::move(prev_name);
        st.unwind();
    }

    if (!cmds_snapshot.empty()) {
        for (const auto& cmd : cmds_snapshot) {
            execute_draw_cmd(st, cmd);
        }
        st.unwind();
    }
}

int32_t ALG_CALL paint_box_host_tick(alg_widget widget, float dt_ms, void* user) {
    auto* rt = static_cast<CanvasRuntime*>(user);
    if (!rt) return 0;

    std::vector<int64_t> ready;
    {
        std::lock_guard<std::mutex> lk(rt->mtx);
        auto it = rt->by_widget.find(widget);
        if (it == rt->by_widget.end() || !it->second) return 0;
        ready.swap(it->second->frame_waiters);
    }

    if (const auto* avt = edk::host::async_vtable(); avt && !ready.empty()) {
        const double safe_dt = (dt_ms > 0.1f && std::isfinite(dt_ms)) ? static_cast<double>(dt_ms) : 16.0;
        for (int64_t tid : ready) {
            complete_task_double(avt, tid, safe_dt);
        }
    }
    return 0;
}

void ALG_CALL paint_box_host_pointer(alg_widget widget, int32_t event_kind,
                                     float, float, uint32_t, float, void* user) {
    auto* rt = static_cast<CanvasRuntime*>(user);
    if (!rt) return;

    std::vector<int64_t> matched;
    {
        std::lock_guard<std::mutex> lk(rt->mtx);
        auto it = rt->by_widget.find(widget);
        if (it == rt->by_widget.end() || !it->second) return;
        auto& waiters = it->second->pointer_waiters;
        std::vector<PointerWaiter> remain;
        remain.reserve(waiters.size());
        for (const auto& w : waiters) {
            if (w.filter_kind == 0 || w.filter_kind == event_kind) {
                matched.push_back(w.task_id);
            } else {
                remain.push_back(w);
            }
        }
        waiters.swap(remain);
    }

    if (const auto* avt = edk::host::async_vtable(); avt && !matched.empty()) {
        for (int64_t tid : matched) {
            complete_task_bool(avt, tid, true);
        }
    }
}

std::shared_ptr<PaintBoxSlot> register_paint_box_locked(CanvasRuntime& rt, const std::string& name, alg_widget w) {
    if (!w || name.empty()) return nullptr;
    if (auto it = rt.by_widget.find(w); it != rt.by_widget.end() && it->second) {
        rt.boxes.try_emplace(name, it->second);
        return it->second;
    }
    if (auto it = rt.boxes.find(name); it != rt.boxes.end() && it->second) return it->second;

    auto slot = std::make_shared<PaintBoxSlot>();
    slot->name = name;
    slot->widget = w;
    const alg_rect b = alg_widget_get_bounds(w);
    slot->width = b.w;
    slot->height = b.h;
    rt.boxes.emplace(name, slot);
    rt.by_widget.emplace(w, slot);

    algui_paint_box_set_paint_cb(w, &paint_box_host_paint, &rt);
    algui_paint_box_set_tick_cb(w, &paint_box_host_tick, &rt);
    algui_paint_box_set_pointer_cb(w, &paint_box_host_pointer, &rt);
    return slot;
}

void register_all_paint_boxes_from_json(CanvasRuntime& rt, yyjson_val* children, int depth = 0) {
    if (!children || !yyjson_is_arr(children) || depth > 64) return;
    size_t idx = 0, max = 0;
    yyjson_val* node = nullptr;
    yyjson_arr_foreach(children, idx, max, node) {
        const char* type = yyjson_get_str(yyjson_obj_get(node, "type"));
        const char* id   = yyjson_get_str(yyjson_obj_get(node, "id"));
        const char* name = yyjson_get_str(yyjson_obj_get(node, "name"));
        const char* key  = (id && *id) ? id : ((name && *name) ? name : nullptr);
        if (key && type && (std::strcmp(type, "paint_box") == 0 || std::strcmp(type, ALGUI_CLASS_PAINT_BOX) == 0)) {
            if (const alg_widget w = alg_decl_find(rt.document, key)) {
                std::lock_guard<std::mutex> lk(rt.mtx);
                auto slot = register_paint_box_locked(rt, key, w);
                if (slot && name && *name && std::strcmp(name, key) != 0) {
                    rt.boxes.try_emplace(name, slot);
                }
            }
        }
        register_all_paint_boxes_from_json(rt, yyjson_obj_get(node, "children"), depth + 1);
    }
}

// Qualified names can be reused when a page is replaced. Index retained
// drawing commands by the actual widget, including its handle generation.
std::string canvas_widget_key(alg_widget widget) {
    return "@" + std::to_string(widget);
}

} // namespace

void init_canvas_runtime(Session& session, const char* layout_json) {
    auto rt = std::make_shared<CanvasRuntime>();
    rt->engine = session.engine;
    rt->window = session.window;
    rt->document = session.document;
    rt->session = &session;
    if (layout_json && *layout_json) {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
            yyjson_read(layout_json, std::strlen(layout_json), 0), yyjson_doc_free);
        if (auto* root = parsed ? yyjson_doc_get_root(parsed.get()) : nullptr) {
            if (auto* win_node = yyjson_obj_get(root, "window")) {
                register_all_paint_boxes_from_json(*rt, yyjson_obj_get(win_node, "children"));
            }
        }
    }
    session.canvas_rt = rt;
    std::lock_guard<std::mutex> lk(g_canvas_rt_mtx);
    g_canvas_rt = std::move(rt);
}

bool bind_paint_box_paint_event(CanvasRuntime& rt, const std::string& id, Handler handler) {
    if (!rt.document || id.empty() || !handler) return false;
    const alg_widget w = alg_decl_find(rt.document, id.c_str());
    if (!w) return false;
    const char* cls = alg_widget_class_name_of(w);
    if (!cls || std::strcmp(cls, ALGUI_CLASS_PAINT_BOX) != 0) return false;
    std::lock_guard<std::mutex> lk(rt.mtx);
    if (auto slot = register_paint_box_locked(rt, id, w)) {
        slot->user_paint_handler = handler;
        return true;
    }
    return false;
}

bool bind_paint_box_widget_paint_event(CanvasRuntime& rt, alg_widget w, Handler handler) {
    if (!w || !handler) return false;
    std::lock_guard<std::mutex> lk(rt.mtx);
    if (auto slot = register_paint_box_locked(rt, canvas_widget_key(w), w)) {
        slot->user_paint_handler = handler;
        return true;
    }
    return false;
}

bool dispatch_ui_text_set(const std::shared_ptr<CanvasRuntime>& rt,
                          const std::string& id, const std::string& text) {
    return post_on_ui_async(rt, [rt, id, text]() {
        if (rt->document) {
            if (const alg_widget w = session_widget(rt->session, id.c_str())) {
                alg_widget_set_text(w, text.c_str());
                alg_widget_invalidate(w);
            }
        }
    });
}

bool dispatch_ui_prop_set(const std::shared_ptr<CanvasRuntime>& rt,
                          const std::string& id, const std::string& key, const std::string& val) {
    return post_on_ui_async(rt, [rt, id, key, val]() {
        if (rt->document) {
            if (const alg_widget w = session_widget(rt->session, id.c_str())) {
                alg_widget_set_prop(w, key.c_str(), val.c_str());
            }
        }
    });
}

void dispatch_ui_quit(const std::shared_ptr<CanvasRuntime>& rt) {
    (void)post_on_ui_async(rt, [rt]() {
        if (rt->session) rt->session->quit_requested = true;
        if (rt->engine) alg_quit(rt->engine);
    });
}

std::string dispatch_ui_text_get(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id) {
    std::string result;
    run_on_ui_sync(rt, [&]() {
        if (rt->document) {
            if (const alg_widget w = session_widget(rt->session, id.c_str())) {
                if (const char* t = alg_widget_get_text(w)) result = t;
            }
        }
    });
    return result;
}

std::string dispatch_ui_prop_get(const std::shared_ptr<CanvasRuntime>& rt,
                                 const std::string& id, const std::string& key) {
    std::string result;
    run_on_ui_sync(rt, [&]() {
        if (rt->document) {
            if (const alg_widget w = session_widget(rt->session, id.c_str())) {
                result = read_prop_string(w, key.c_str());
            }
        }
    });
    return result;
}

void forget_canvas_subtree(CanvasRuntime& rt, alg_widget root) {
    std::vector<int64_t> pending_frames;
    std::vector<int64_t> pending_ptrs;
    {
        std::lock_guard<std::mutex> lk(rt.mtx);
        for (auto it = rt.by_widget.begin(); it != rt.by_widget.end();) {
            auto w = it->first;
            if (root) {
                while (w && w != root) w = alg_widget_parent(w);
                if (!w) { ++it; continue; }
            }
            auto slot = it->second;
            it = rt.by_widget.erase(it);
            if (!slot) continue;
            for (int64_t tid : slot->frame_waiters) pending_frames.push_back(tid);
            slot->frame_waiters.clear();
            for (const auto& pw : slot->pointer_waiters) pending_ptrs.push_back(pw.task_id);
            slot->pointer_waiters.clear();
        }
        std::erase_if(rt.boxes, [&](const auto& item) { return !rt.by_widget.contains(item.second->widget); });
    }
    if (const auto* avt = edk::host::async_vtable()) {
        for (int64_t tid : pending_frames) complete_task_double(avt, tid, 0.0);
        for (int64_t tid : pending_ptrs) complete_task_bool(avt, tid, false);
    }
}

void shutdown_canvas_runtime(const std::shared_ptr<CanvasRuntime>& rt) {
    if (!rt || !rt->alive.exchange(false, std::memory_order_acq_rel)) return;
    forget_canvas_subtree(*rt, 0);
    {
        std::lock_guard<std::mutex> lk(g_canvas_rt_mtx);
        if (g_canvas_rt == rt) g_canvas_rt.reset();
    }
}

PaintBoxSlot* find_paint_box_locked(CanvasRuntime& rt, const char* name) {
    if (!name || !*name) return nullptr;
    auto it = rt.boxes.find(name);
    if (it != rt.boxes.end() && it->second) return it->second.get();
    if (current && current == rt.session && rt.document) {
        if (const alg_widget w = session_widget(rt.session, name)) {
            const char* cls = alg_widget_class_name_of(w);
            if (!cls || std::strcmp(cls, ALGUI_CLASS_PAINT_BOX) != 0) return nullptr;
            return register_paint_box_locked(rt, std::strchr(name, '.') ? canvas_widget_key(w) : name, w).get();
        }
    }
    return nullptr;
}

// Resolve qualified page names while their UI event scope is active. Workers
// retain only the generation-aware widget key, never a page name or raw slot.
bool bind_canvas_locked(CanvasRuntime& rt, CanvasObj& obj) {
    auto* slot = find_paint_box_locked(rt, obj.target_name.c_str());
    if (!slot) return false;
    if (obj.target_name.front() != '@') {
        obj.target_name = canvas_widget_key(slot->widget);
        rt.boxes.try_emplace(obj.target_name, rt.by_widget.at(slot->widget));
    }
    return true;
}

bool query_canvas_obj_slot(CanvasObj* obj, alg_widget& out_w, float& out_bw, float& out_bh) {
    if (obj && !obj->target_name.empty()) {
        auto rt = acquire_canvas_rt();
        if (rt && rt->alive.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lk(rt->mtx);
            if (PaintBoxSlot* slot = find_paint_box_locked(*rt, obj->target_name.c_str())) {
                out_w = slot->widget;
                out_bw = slot->width;
                out_bh = slot->height;
                return out_w != 0;
            }
        }
    }
    if (tl_immediate_replay) {
        out_w = tl_immediate_replay->owner;
        out_bw = tl_immediate_replay->w;
        out_bh = tl_immediate_replay->h;
        return out_w != 0;
    }
    return false;
}

// ============================================================================
// 全局纯工具命令（槽位 17..21）
// ============================================================================

namespace {

void ui_is_running(Value* out, int, Value*) {
    auto rt = acquire_canvas_rt();
    if (out) out->m_bool = (rt && rt->alive.load(std::memory_order_acquire)) ? 1 : 0;
}

void window_screenshot(Value* out, int count, Value* args) {
    bool ok = false;
    const char* path = arg_cstr(args, count, 0);
    const int32_t w = arg_int(args, count, 1, 0);
    const int32_t h = arg_int(args, count, 2, 0);
    auto rt = acquire_canvas_rt();
    if (path && *path && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string path_copy(path);
        run_on_ui_sync(rt, [&]() {
            if (rt->window) {
                ok = alg_window_render_to_png(rt->window, path_copy.c_str(), w, h) != 0;
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void make_rgba_color(Value* out, int count, Value* args) {
    const int32_t r = arg_int(args, count, 0, 0);
    const int32_t g = arg_int(args, count, 1, 0);
    const int32_t b = arg_int(args, count, 2, 0);
    const int32_t a = arg_int(args, count, 3, 255);
    if (out) out->m_int = encode_easy_rgba(r, g, b, a);
}

void lerp_color(Value* out, int count, Value* args) {
    const alg_color c1 = decode_easy_color(arg_int(args, count, 0, 0));
    const alg_color c2 = decode_easy_color(arg_int(args, count, 1, 0));
    const double t = std::clamp(arg_double(args, count, 2, 0.0), 0.0, 1.0);
    const auto mix = [t](uint8_t a, uint8_t b) {
        return static_cast<int32_t>(std::llround(static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t));
    };
    if (out) out->m_int = encode_easy_rgba(mix(c1.r, c2.r), mix(c1.g, c2.g), mix(c1.b, c2.b), mix(c1.a, c2.a));
}

void eval_easing(Value* out, int count, Value* args) {
    const int32_t curve = arg_int(args, count, 0, ALG_EASE_OUT_CUBIC);
    const float t = arg_float(args, count, 1, 0.0f);
    if (out) out->m_double = static_cast<double>(alg_easing_eval(curve, t));
}

#ifndef __E_STATIC_LIB
constexpr abi::arg_info rgba_args[]{
    arg("红", abi::sdt_int, "红色分量 0..255"),
    arg("绿", abi::sdt_int, "绿色分量 0..255"),
    arg("蓝", abi::sdt_int, "蓝色分量 0..255"),
    arg("透明度", abi::sdt_int, "不透明度 0..255（默认 255 不透明，0 全透明）", kOpt),
};
constexpr abi::arg_info lerp_color_args[]{
    arg("起始颜色", abi::sdt_int, "起始颜色值"),
    arg("目标颜色", abi::sdt_int, "目标颜色值"),
    arg("进度", abi::sdt_double, "插值进度 0.0..1.0"),
};
constexpr abi::arg_info easing_args[]{
    arg("曲线编号", abi::sdt_int, "0..32（0=线性 5=缓出三次 22=回弹 25=弹跳 28=弹性 31=弹簧 32=冲击）"),
    arg("进度", abi::sdt_double, "归一化时间 0.0..1.0"),
};

constexpr std::int32_t kCanvasMethods[]{
    22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38,
    39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
    56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70
};
constexpr std::int32_t kPathMethods[]{71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84};
constexpr std::int32_t kSpringMethods[]{85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96};
constexpr std::int32_t kImageMethods[]{97, 98, 99, 100, 101, 102, 103, 104, 105, 106};
#endif

} // namespace

#ifndef __E_STATIC_LIB
void append_canvas_object_types(std::vector<abi::lib_data_type_info>& out) {
    const auto obj_state = static_cast<abi::DataTypeState>(abi::dt_os(platforms));
    auto push_obj = [&](const char* zh, const char* en, const char* explain,
                        const std::int32_t* cmds, std::size_t cmd_count) {
        abi::lib_data_type_info dt{};
        dt.m_szName = zh;
        dt.m_szEgName = en;
        dt.m_szExplain = explain;
        dt.m_nCmdCount = static_cast<std::int32_t>(cmd_count);
        dt.m_pnCmdsIndex = cmds;
        dt.m_dwState = obj_state;
        dt.m_nElementCount = 1;
        dt.m_pElementBegin = kOpaqueHandleField;
        out.push_back(dt);
    };
    push_obj("画布", "Canvas",
             "跨平台高性能 Skia 自绘画布对象：支持绑定自绘画布、双缓冲绘制、2D/3D 变换、毛玻璃/液态融合滤镜及 @异步 帧/指针等待。",
             kCanvasMethods, sizeof(kCanvasMethods) / sizeof(kCanvasMethods[0]));
    push_obj("矢量路径", "CanvasPath",
             "可复用的跨平台矢量路径对象：支持直线、二/三次贝塞尔曲线、圆弧、圆角矩形与椭圆，可直接交由画布填充、描边或裁剪。",
             kPathMethods, sizeof(kPathMethods) / sizeof(kPathMethods[0]));
    push_obj("阻尼弹簧", "Spring",
             "可打断阻尼弹簧物理对象：帧率无关解析解，支持运动中途平滑改变目标与施加冲量。",
             kSpringMethods, sizeof(kSpringMethods) / sizeof(kSpringMethods[0]));
    push_obj("画布图像", "CanvasImage",
             "RAII 自动释放的跨平台图像对象（支持 PNG/JPEG/BMP/GIF/SVG 矢量图），可直接交由画布绘制。",
             kImageMethods, sizeof(kImageMethods) / sizeof(kImageMethods[0]));
}
#endif

} // namespace algui_lib::detail

using namespace algui_lib::detail;

// ============================================================================
// 全局纯工具命令注册（槽位 17..21）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 17, algui_ui_is_running, ui_is_running,
    command("界面是否运行", "UiIsRunning", "查询主界面事件循环是否仍在运行（线程安全，供 @异步 循环判断退出）。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 18, algui_window_screenshot, window_screenshot,
    command("窗口截图", "WindowScreenshot", "将当前主界面无损离屏渲染保存为 PNG 图片（支持从 @异步 协程直接调用）。", abi::sdt_bool, 3, screenshot_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 19, algui_make_rgba, make_rgba_color,
    command("取RGBA颜色", "MakeRgba", "合成带透明度的颜色值（r/g/b/a 均为 0..255，兼容易语言传统颜色常量）。", abi::sdt_int, 4, rgba_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 20, algui_lerp_color, lerp_color,
    command("颜色插值", "LerpColor", "在两种颜色之间按进度 [0..1] 平滑过渡。", abi::sdt_int, 3, lerp_color_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 21, algui_eval_easing, eval_easing,
    command("缓动计算", "EvalEasing", "计算 AlGUI 内置 33 种专业动效缓动曲线在进度 t∈[0..1] 处的输出值。", abi::sdt_double, 2, easing_args))
