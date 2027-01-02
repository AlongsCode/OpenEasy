// ============================================================================
// AlGUI 画布（Canvas）对象成员方法实现与 EDK 槽位注册（槽位 22..70）
// ============================================================================

#include "canvas_internal.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <utility>

namespace algui_lib::detail {

namespace {

// ============================================================================
// 对象 0：画布（Canvas）成员方法实现（槽位 22..70）
// ============================================================================

void canvas_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void canvas_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    if (src->ptr) {
        auto* p = reinterpret_cast<CanvasObj*>(src->ptr);
        p->retain();
        dst->ptr = src->ptr;
    } else {
        dst->ptr = 0;
    }
}

void canvas_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    auto* p = reinterpret_cast<CanvasObj*>(s->ptr);
    s->ptr = 0;
    p->release();
}

void canvas_bind(Value* out, int count, Value* args) {
    bool ok = false;
    CanvasObj* obj = ensure_canvas_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* name = arg_cstr(ua, uc, 0);
    if (obj && name && *name) {
        obj->target_name = name;
        auto rt = acquire_canvas_rt();
        if (rt && rt->alive.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lk(rt->mtx);
            ok = bind_canvas_locked(*rt, *obj);
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void canvas_begin(Value* out, int count, Value* args) {
    bool ok = false;
    CanvasObj* obj = ensure_canvas_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (const char* override_name = arg_cstr(ua, uc, 0); obj && override_name && *override_name) {
        obj->target_name = override_name;
    }
    if (obj) {
        if (!obj->target_name.empty()) {
            auto rt = acquire_canvas_rt();
            if (rt && rt->alive.load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lk(rt->mtx);
                if (bind_canvas_locked(*rt, *obj)) {
                    obj->recording = true;
                    obj->cmds.clear();
                    ok = true;
                }
            }
        } else if (tl_immediate_replay) {
            obj->recording = false;
            ok = true;
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void canvas_submit(Value* out, int count, Value* args) {
    bool ok = false;
    CanvasObj* obj = ensure_canvas_obj(args, count);
    if (obj && obj->recording) {
        auto rt = acquire_canvas_rt();
        alg_widget widget_to_inv = 0;
        if (rt && rt->alive.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lk(rt->mtx);
            if (PaintBoxSlot* slot = find_paint_box_locked(*rt, obj->target_name.c_str())) {
                slot->front_cmds.swap(obj->cmds);
                widget_to_inv = slot->widget;
                ok = true;
            }
        }
        obj->recording = false;
        obj->cmds.clear();
        if (ok && widget_to_inv != 0 && rt) {
            post_on_ui_async(rt, [widget_to_inv]() { alg_widget_invalidate(widget_to_inv); });
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void canvas_invalidate(Value* out, int count, Value* args) {
    bool ok = false;
    CanvasObj* obj = ensure_canvas_obj(args, count);
    alg_widget w = 0;
    float bw = 0.0f, bh = 0.0f;
    auto rt = acquire_canvas_rt();
    if (rt && query_canvas_obj_slot(obj, w, bw, bh)) {
        ok = post_on_ui_async(rt, [w]() { alg_widget_invalidate(w); });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void canvas_await_next_frame(Value* out, int count, Value* args) {
    const auto* avt = edk::host::async_vtable();
    if (!avt) {
        if (out) { out->m_int64 = 0; out->m_dtDataType = abi::sdt_int64; }
        return;
    }
    const int64_t tid = avt->create_task();
    CanvasObj* obj = ensure_canvas_obj(args, count);
    auto rt = acquire_canvas_rt();
    alg_widget widget = 0;
    bool armed = false;

    if (obj && !obj->target_name.empty() && rt && rt->alive.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(rt->mtx);
        if (rt->alive.load(std::memory_order_acquire)) {
            if (PaintBoxSlot* slot = find_paint_box_locked(*rt, obj->target_name.c_str())) {
                avt->retain_task(tid);
                slot->frame_waiters.push_back(tid);
                widget = slot->widget;
                armed = true;
            }
        }
    }

    if (armed && widget != 0 && rt) {
        if (!post_on_ui_async(rt, [widget]() { alg_widget_request_frame(widget, 16.0f); })) {
            bool removed = false;
            {
                std::lock_guard<std::mutex> lk(rt->mtx);
                if (auto it = rt->by_widget.find(widget); it != rt->by_widget.end() && it->second) {
                    auto& fw = it->second->frame_waiters;
                    auto fit = std::find(fw.begin(), fw.end(), tid);
                    if (fit != fw.end()) {
                        fw.erase(fit);
                        removed = true;
                    }
                }
            }
            if (removed) complete_task_double(avt, tid, 0.0);
        }
    } else {
        abi::mdata_inf zero{};
        zero.m_double = 0.0;
        zero.m_dtDataType = abi::sdt_double;
        avt->complete_mdata(tid, &zero);
    }

    if (out) {
        out->m_int64 = tid;
        out->m_dtDataType = abi::sdt_int64;
    }
}

void canvas_await_pointer(Value* out, int count, Value* args) {
    const auto* avt = edk::host::async_vtable();
    if (!avt) {
        if (out) { out->m_int64 = 0; out->m_dtDataType = abi::sdt_int64; }
        return;
    }
    const int64_t tid = avt->create_task();
    CanvasObj* obj = ensure_canvas_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t kind = arg_int(ua, uc, 0, 0);
    auto rt = acquire_canvas_rt();
    bool armed = false;

    if (obj && !obj->target_name.empty() && rt && rt->alive.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lk(rt->mtx);
        if (rt->alive.load(std::memory_order_acquire)) {
            if (PaintBoxSlot* slot = find_paint_box_locked(*rt, obj->target_name.c_str())) {
                avt->retain_task(tid);
                slot->pointer_waiters.push_back({tid, kind});
                armed = true;
            }
        }
    }

    if (!armed) {
        abi::mdata_inf f{};
        f.m_bool = 0;
        f.m_dtDataType = abi::sdt_bool;
        avt->complete_mdata(tid, &f);
    }

    if (out) {
        out->m_int64 = tid;
        out->m_dtDataType = abi::sdt_int64;
    }
}

void canvas_width(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    if (out) out->m_double = query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) ? static_cast<double>(bw) : 0.0;
}

void canvas_height(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    if (out) out->m_double = query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) ? static_cast<double>(bh) : 0.0;
}

void canvas_ptr_x(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    algui_paint_box_pointer_state ps{};
    if (out) out->m_double = (query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) &&
                              algui_paint_box_pointer_state_get(w, &ps)) ? static_cast<double>(ps.x) : 0.0;
}

void canvas_ptr_y(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    algui_paint_box_pointer_state ps{};
    if (out) out->m_double = (query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) &&
                              algui_paint_box_pointer_state_get(w, &ps)) ? static_cast<double>(ps.y) : 0.0;
}

void canvas_ptr_pressed(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    algui_paint_box_pointer_state ps{};
    if (out) out->m_bool = (query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) &&
                            algui_paint_box_pointer_state_get(w, &ps) && ps.pressed != 0) ? 1 : 0;
}

void canvas_ptr_hovered(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    algui_paint_box_pointer_state ps{};
    if (out) out->m_bool = (query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) &&
                            algui_paint_box_pointer_state_get(w, &ps) && ps.hovered != 0) ? 1 : 0;
}

void canvas_wheel_delta(Value* out, int count, Value* args) {
    alg_widget w = 0; float bw = 0.0f, bh = 0.0f;
    algui_paint_box_pointer_state ps{};
    if (out) out->m_double = (query_canvas_obj_slot(ensure_canvas_obj(args, count), w, bw, bh) &&
                              algui_paint_box_pointer_state_get(w, &ps)) ? static_cast<double>(ps.wheel_delta) : 0.0;
}

#define ALGUI_MEMBER_ARGS \
    CanvasObj* self = ensure_canvas_obj(args, count); \
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr; \
    const int uc = (count > 1) ? (count - 1) : 0;

void canvas_clear(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::Clear; c.c0 = decode_easy_color(arg_int(ua, uc, 0, 0));
    canvas_emit(self, std::move(c));
}

void canvas_fill_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.c0 = decode_easy_color(arg_int(ua, uc, 4, 0));
    canvas_emit(self, std::move(c));
}

void canvas_stroke_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::StrokeRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.c0 = decode_easy_color(arg_int(ua, uc, 4, 0));
    c.f0 = arg_float(ua, uc, 5, 1.0f);
    canvas_emit(self, std::move(c));
}

void canvas_fill_round_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillRoundRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 5, 0));
    canvas_emit(self, std::move(c));
}

void canvas_stroke_round_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::StrokeRoundRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 5, 0));
    c.f1 = arg_float(ua, uc, 6, 1.0f);
    canvas_emit(self, std::move(c));
}

void canvas_fill_gradient_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillGradientRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 5, 0));
    c.c1 = decode_easy_color(arg_int(ua, uc, 6, 0));
    c.i0 = arg_bool(ua, uc, 7, false) ? 1 : 0;
    canvas_emit(self, std::move(c));
}

void canvas_stroke_sweep_border(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::StrokeSweepBorder;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.f1 = arg_float(ua, uc, 5, 2.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 6, 0));
    c.c1 = decode_easy_color(arg_int(ua, uc, 7, 0));
    if (arg_present(ua, uc, 8)) {
        c.c2 = decode_easy_color(arg_int(ua, uc, 8, 0));
        c.i0 = 1;
    }
    c.f2 = arg_float(ua, uc, 9, 0.0f);
    c.f3 = arg_float(ua, uc, 10, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_draw_round_rect_shadow(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::DrawRoundRectShadow;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.f1 = arg_float(ua, uc, 5, 0.0f);
    c.f2 = arg_float(ua, uc, 6, 4.0f);
    c.f3 = arg_float(ua, uc, 7, 8.0f);
    c.f4 = arg_float(ua, uc, 8, 0.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 9, 0));
    canvas_emit(self, std::move(c));
}

void canvas_fill_ellipse(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillEllipse;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.c0 = decode_easy_color(arg_int(ua, uc, 4, 0));
    canvas_emit(self, std::move(c));
}

void canvas_fill_gradient_ellipse(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillGradientEllipse;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.c0 = decode_easy_color(arg_int(ua, uc, 4, 0));
    c.c1 = decode_easy_color(arg_int(ua, uc, 5, 0));
    canvas_emit(self, std::move(c));
}

void canvas_fill_ring_sector(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::FillRingSector;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    c.f1 = arg_float(ua, uc, 5, -90.0f);
    c.f2 = arg_float(ua, uc, 6, 360.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 7, 0));
    canvas_emit(self, std::move(c));
}

void canvas_draw_line(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::DrawLine;
    c.f0 = arg_float(ua, uc, 0); c.f1 = arg_float(ua, uc, 1);
    c.f2 = arg_float(ua, uc, 2); c.f3 = arg_float(ua, uc, 3);
    c.c0 = decode_easy_color(arg_int(ua, uc, 4, 0));
    c.f4 = arg_float(ua, uc, 5, 1.5f);
    c.f5 = arg_float(ua, uc, 6, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_draw_text(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const char* txt = arg_cstr(ua, uc, 0);
    if (!txt || !*txt) return;
    DrawCmd c{}; c.op = DrawOp::DrawText; c.text = txt;
    c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
    c.c0 = decode_easy_color(arg_int(ua, uc, 5, 0));
    c.f0 = arg_float(ua, uc, 6, 0.0f);
    c.i0 = arg_int(ua, uc, 7, 0);
    c.i1 = arg_int(ua, uc, 8, 1);
    c.i2 = arg_int(ua, uc, 9, 0);
    canvas_emit(self, std::move(c));
}

void canvas_draw_text_effect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const char* txt = arg_cstr(ua, uc, 0);
    if (!txt || !*txt) return;
    DrawCmd c{}; c.op = DrawOp::DrawTextEffect; c.text = txt;
    c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
    c.i0 = arg_int(ua, uc, 5, 0);
    c.c0 = decode_easy_color(arg_int(ua, uc, 6, 0));
    c.c1 = arg_present(ua, uc, 7) ? decode_easy_color(arg_int(ua, uc, 7, 0)) : c.c0;
    c.c2 = arg_present(ua, uc, 8) ? decode_easy_color(arg_int(ua, uc, 8, 0)) : alg_color{0, 0, 0, 0};
    c.c3 = arg_present(ua, uc, 9) ? decode_easy_color(arg_int(ua, uc, 9, 0)) : alg_color{0, 0, 0, 120};
    c.f0 = arg_float(ua, uc, 10, 22.0f);
    c.i1 = arg_int(ua, uc, 11, 700);
    canvas_emit(self, std::move(c));
}

void canvas_draw_image(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const ImageObj* img = peek_image_obj(ua, uc, 0);
    if (!img || !img->res || img->res->handle == 0) return;
    DrawCmd c{}; c.op = DrawOp::DrawImage;
    c.image_ref = img->res;
    c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
    c.i0 = arg_int(ua, uc, 5, 255);
    canvas_emit(self, std::move(c));
}

void canvas_fill_path(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const PathObj* p = peek_path_obj(ua, uc, 0);
    if (!p || p->cmds.empty()) return;
    DrawCmd c{}; c.op = DrawOp::FillPath;
    c.path = p->cmds;
    c.c0 = decode_easy_color(arg_int(ua, uc, 1, 0));
    c.i0 = arg_bool(ua, uc, 2, false) ? 1 : 0;
    canvas_emit(self, std::move(c));
}

void canvas_stroke_path(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const PathObj* p = peek_path_obj(ua, uc, 0);
    if (!p || p->cmds.empty()) return;
    DrawCmd c{}; c.op = DrawOp::StrokePath;
    c.path = p->cmds;
    c.c0 = decode_easy_color(arg_int(ua, uc, 1, 0));
    c.f0 = arg_float(ua, uc, 2, 2.0f);
    const bool has_trim = arg_present(ua, uc, 3) || arg_present(ua, uc, 4);
    c.i0 = has_trim ? 1 : 0;
    c.f1 = arg_float(ua, uc, 3, 0.0f);
    c.f2 = arg_float(ua, uc, 4, 1.0f);
    c.f3 = arg_float(ua, uc, 5, 0.0f);
    c.f4 = arg_float(ua, uc, 6, 0.0f);
    c.f5 = arg_float(ua, uc, 7, 0.0f);
    c.f6 = arg_float(ua, uc, 8, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_push_clip_path(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    const PathObj* p = peek_path_obj(ua, uc, 0);
    if (!p || p->cmds.empty()) return;
    DrawCmd c{}; c.op = DrawOp::PushClipPath;
    c.path = p->cmds;
    c.i0 = arg_bool(ua, uc, 1, false) ? 1 : 0;
    canvas_emit(self, std::move(c));
}

void canvas_push_clip_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushClipRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    canvas_emit(self, std::move(c));
}

void canvas_push_clip_round_rect(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushClipRoundRect;
    c.rect = {arg_float(ua, uc, 0), arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3)};
    c.f0 = arg_float(ua, uc, 4, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_pop_clip(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    (void)ua; (void)uc;
    DrawCmd c{}; c.op = DrawOp::PopClip;
    canvas_emit(self, std::move(c));
}

void canvas_push_translate(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushTranslate;
    c.f0 = arg_float(ua, uc, 0); c.f1 = arg_float(ua, uc, 1);
    canvas_emit(self, std::move(c));
}

void canvas_push_rotate(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushRotate;
    c.f0 = arg_float(ua, uc, 0); c.f1 = arg_float(ua, uc, 1); c.f2 = arg_float(ua, uc, 2);
    canvas_emit(self, std::move(c));
}

void canvas_push_scale(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushScale;
    c.f0 = arg_float(ua, uc, 0, 1.0f); c.f1 = arg_float(ua, uc, 1, 1.0f);
    c.f2 = arg_float(ua, uc, 2, 0.0f); c.f3 = arg_float(ua, uc, 3, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_push_skew(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushSkew;
    c.f0 = arg_float(ua, uc, 0, 0.0f); c.f1 = arg_float(ua, uc, 1, 0.0f);
    c.f2 = arg_float(ua, uc, 2, 0.0f); c.f3 = arg_float(ua, uc, 3, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_push_perspective_3d(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushPerspective3D;
    c.f0 = arg_float(ua, uc, 0, 0.0f);
    c.f1 = arg_float(ua, uc, 1, 0.0f);
    c.f2 = arg_float(ua, uc, 2, 600.0f);
    c.f3 = arg_float(ua, uc, 3, 0.0f);
    c.f4 = arg_float(ua, uc, 4, 0.0f);
    c.f5 = arg_float(ua, uc, 5, 0.0f);
    c.f6 = arg_float(ua, uc, 6, 0.0f);
    c.f7 = arg_float(ua, uc, 7, 0.0f);
    c.i0 = static_cast<int32_t>(std::llround(arg_double(ua, uc, 8, 0.0) * 100.0));
    canvas_emit(self, std::move(c));
}

void canvas_pop_transform(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    (void)ua; (void)uc;
    DrawCmd c{}; c.op = DrawOp::PopTransform;
    canvas_emit(self, std::move(c));
}

void canvas_push_opacity_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushOpacityLayer;
    c.f0 = arg_float(ua, uc, 0, 1.0f);
    if (arg_present(ua, uc, 1) && arg_present(ua, uc, 2) && arg_present(ua, uc, 3) && arg_present(ua, uc, 4)) {
        c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
        c.i0 = 1;
    }
    canvas_emit(self, std::move(c));
}

void canvas_push_blur_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushBlurLayer;
    c.f0 = arg_float(ua, uc, 0, 4.0f);
    if (arg_present(ua, uc, 1) && arg_present(ua, uc, 2) && arg_present(ua, uc, 3) && arg_present(ua, uc, 4)) {
        c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
        c.i0 = 1;
    }
    canvas_emit(self, std::move(c));
}

void canvas_push_glass_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushGlassLayer;
    c.f0 = arg_float(ua, uc, 0, 8.0f);
    c.rect = {arg_float(ua, uc, 1), arg_float(ua, uc, 2), arg_float(ua, uc, 3), arg_float(ua, uc, 4)};
    c.f1 = arg_float(ua, uc, 5, 0.0f);
    canvas_emit(self, std::move(c));
}

void canvas_push_gooey_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushGooeyLayer;
    c.f0 = arg_float(ua, uc, 0, 8.0f);
    c.f1 = arg_float(ua, uc, 1, 22.0f);
    c.f2 = arg_float(ua, uc, 2, -9.0f);
    if (arg_present(ua, uc, 3) && arg_present(ua, uc, 4) && arg_present(ua, uc, 5) && arg_present(ua, uc, 6)) {
        c.rect = {arg_float(ua, uc, 3), arg_float(ua, uc, 4), arg_float(ua, uc, 5), arg_float(ua, uc, 6)};
        c.i0 = 1;
    }
    canvas_emit(self, std::move(c));
}

void canvas_push_shadow_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    DrawCmd c{}; c.op = DrawOp::PushShadowLayer;
    c.f0 = arg_float(ua, uc, 0, 0.0f);
    c.f1 = arg_float(ua, uc, 1, 4.0f);
    c.f2 = arg_float(ua, uc, 2, 8.0f);
    c.c0 = decode_easy_color(arg_int(ua, uc, 3, 0));
    c.i0 = arg_bool(ua, uc, 4, false) ? 1 : 0;
    canvas_emit(self, std::move(c));
}

void canvas_pop_layer(Value*, int count, Value* args) {
    ALGUI_MEMBER_ARGS
    (void)ua; (void)uc;
    DrawCmd c{}; c.op = DrawOp::PopLayer;
    canvas_emit(self, std::move(c));
}

#undef ALGUI_MEMBER_ARGS

// ============================================================================
// 画布成员参数元数据（静态库构建省略）
// ============================================================================

#ifndef __E_STATIC_LIB
constexpr abi::arg_info copy_canvas_args[]{arg("源画布", kTypeCanvas)};
constexpr abi::arg_info canvas_bind_args[]{arg("画布名称", abi::sdt_text, "JSON 布局中的自绘画布组件名称或 ID")};
constexpr abi::arg_info canvas_begin_args[]{arg("画布名称", abi::sdt_text, "省略时使用已绑定的自绘画布（或当前被重绘画布）", kOpt)};
constexpr abi::arg_info wait_ptr_args[]{arg("事件类型", abi::sdt_int, "0=任意 1=按下 2=抬起 3=移动 4=离开 5=滚轮 6=双击 7=右键", kOpt)};
constexpr abi::arg_info clear_args[]{arg("颜色", abi::sdt_int, "清屏填充色（支持 取RGBA颜色 或颜色常量）")};
constexpr abi::arg_info fill_rect_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("颜色", abi::sdt_int),
};
constexpr abi::arg_info stroke_rect_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("颜色", abi::sdt_int),
    arg("线宽", abi::sdt_double, "默认 1.0", kOpt),
};
constexpr abi::arg_info fill_rrect_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
    arg("颜色", abi::sdt_int),
};
constexpr abi::arg_info stroke_rrect_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
    arg("颜色", abi::sdt_int),
    arg("线宽", abi::sdt_double, "默认 1.0", kOpt),
};
constexpr abi::arg_info grad_rect_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
    arg("起始颜色", abi::sdt_int), arg("结束颜色", abi::sdt_int),
    arg("横向渐变", abi::sdt_bool, "假=从上到下（默认），真=从左到右", kOpt),
};
constexpr abi::arg_info sweep_border_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double), arg("线宽", abi::sdt_double),
    arg("颜色1", abi::sdt_int), arg("颜色2", abi::sdt_int),
    arg("颜色3", abi::sdt_int, "可选第三色标（自动首尾衔接）", kOpt),
    arg("旋转角度", abi::sdt_double, "顺时针角度（度），随帧递增形成流光", kOpt),
    arg("辉光半径", abi::sdt_double, "高斯外辉光半径（px，0 关闭）", kOpt),
};
constexpr abi::arg_info rr_shadow_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
    arg("偏移X", abi::sdt_double), arg("偏移Y", abi::sdt_double),
    arg("模糊半径", abi::sdt_double), arg("扩散", abi::sdt_double),
    arg("颜色", abi::sdt_int),
};
constexpr abi::arg_info grad_ellipse_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("中心颜色", abi::sdt_int), arg("边缘颜色", abi::sdt_int),
};
constexpr abi::arg_info ring_sector_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("内半径", abi::sdt_double, "<=0 为实心扇形"),
    arg("起始角度", abi::sdt_double, "0=3点钟，-90=12点钟"),
    arg("扫过角度", abi::sdt_double, "正值顺时针，>=360 画整圈"),
    arg("颜色", abi::sdt_int),
};
constexpr abi::arg_info line_args[]{
    arg("起点X", abi::sdt_double), arg("起点Y", abi::sdt_double),
    arg("终点X", abi::sdt_double), arg("终点Y", abi::sdt_double),
    arg("颜色", abi::sdt_int),
    arg("线宽", abi::sdt_double, "默认 1.5", kOpt),
    arg("辉光半径", abi::sdt_double, "可选高斯外辉光", kOpt),
};
constexpr abi::arg_info draw_text_args[]{
    arg("文本", abi::sdt_text),
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("颜色", abi::sdt_int),
    arg("字号", abi::sdt_double, "<=0 继承默认字号", kOpt),
    arg("水平对齐", abi::sdt_int, "0=左，1=居中，2=右", kOpt),
    arg("垂直对齐", abi::sdt_int, "0=顶，1=居中，2=底", kOpt),
    arg("字重", abi::sdt_int, "400=常规，600=半粗，700=粗体", kOpt),
};
constexpr abi::arg_info draw_text_fx_args[]{
    arg("文本", abi::sdt_text),
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("特效类型", abi::sdt_int, "0=普通 1=描边空心 2=投影 3=3D立体 4=线性渐变 5=阳文浮雕 6=阴文雕刻"),
    arg("主颜色", abi::sdt_int),
    arg("辅颜色", abi::sdt_int, "渐变终点色", kOpt),
    arg("描边颜色", abi::sdt_int, "描边色（省略不描边）", kOpt),
    arg("阴影颜色", abi::sdt_int, "投影/挤出颜色", kOpt),
    arg("字号", abi::sdt_double, "默认 22", kOpt),
    arg("字重", abi::sdt_int, "默认 700", kOpt),
};
constexpr abi::arg_info draw_img_args[]{
    arg("图像", kTypeCanvasImage, "已加载的 画布图像 对象"),
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("透明度", abi::sdt_int, "0..255，默认 255", kOpt),
};
constexpr abi::arg_info fill_path_args[]{
    arg("路径", kTypeCanvasPath, "矢量路径 对象"),
    arg("颜色", abi::sdt_int),
    arg("奇偶填充", abi::sdt_bool, "假=非零环绕（默认），真=奇偶规则", kOpt),
};
constexpr abi::arg_info stroke_path_args[]{
    arg("路径", kTypeCanvasPath, "矢量路径 对象"),
    arg("颜色", abi::sdt_int),
    arg("线宽", abi::sdt_double, "默认 2.0", kOpt),
    arg("起点截断", abi::sdt_double, "路径生长起点 [0..1]", kOpt),
    arg("终点截断", abi::sdt_double, "路径生长终点 [0..1]", kOpt),
    arg("辉光半径", abi::sdt_double, "高斯外辉光半径（px）", kOpt),
    arg("虚线实长", abi::sdt_double, "虚线实段像素长度", kOpt),
    arg("虚线空长", abi::sdt_double, "虚线空段像素长度", kOpt),
    arg("虚线相位", abi::sdt_double, "虚线流动偏移", kOpt),
};
constexpr abi::arg_info clip_path_args[]{
    arg("路径", kTypeCanvasPath, "矢量路径 对象"),
    arg("奇偶填充", abi::sdt_bool, "假=非零环绕（默认），真=奇偶规则", kOpt),
};
constexpr abi::arg_info rot_args[]{
    arg("旋转角度", abi::sdt_double, "顺时针角度（度）"),
    arg("中心X", abi::sdt_double), arg("中心Y", abi::sdt_double),
};
constexpr abi::arg_info scale_skew_args[]{
    arg("X系数", abi::sdt_double), arg("Y系数", abi::sdt_double),
    arg("中心X", abi::sdt_double, "默认 0", kOpt),
    arg("中心Y", abi::sdt_double, "默认 0", kOpt),
};
constexpr abi::arg_info persp_args[]{
    arg("中心X", abi::sdt_double), arg("中心Y", abi::sdt_double),
    arg("视距", abi::sdt_double, "透视视距（px，如 600）"),
    arg("X轴角度", abi::sdt_double), arg("Y轴角度", abi::sdt_double), arg("Z轴角度", abi::sdt_double),
    arg("平移X", abi::sdt_double, "", kOpt),
    arg("平移Y", abi::sdt_double, "", kOpt),
    arg("平移Z", abi::sdt_double, "正值朝观察者靠近放大", kOpt),
};
constexpr abi::arg_info opacity_layer_args[]{
    arg("透明度", abi::sdt_double, "0.0..1.0"),
    arg("左边", abi::sdt_double, "", kOpt), arg("顶边", abi::sdt_double, "", kOpt),
    arg("宽度", abi::sdt_double, "", kOpt), arg("高度", abi::sdt_double, "", kOpt),
};
constexpr abi::arg_info blur_layer_args[]{
    arg("模糊半径", abi::sdt_double, "高斯标准差（px）"),
    arg("左边", abi::sdt_double, "", kOpt), arg("顶边", abi::sdt_double, "", kOpt),
    arg("宽度", abi::sdt_double, "", kOpt), arg("高度", abi::sdt_double, "", kOpt),
};
constexpr abi::arg_info glass_layer_args[]{
    arg("模糊半径", abi::sdt_double, "背景毛玻璃模糊半径（px，如 10）"),
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double, "毛玻璃卡片圆角（px）", kOpt),
};
constexpr abi::arg_info gooey_layer_args[]{
    arg("模糊半径", abi::sdt_double, "液态融合高斯模糊半径（px，如 8..12）"),
    arg("阈值系数", abi::sdt_double, "Alpha 锐化斜率（默认 22.0）", kOpt),
    arg("阈值偏移", abi::sdt_double, "Alpha 锐化截距（默认 -9.0）", kOpt),
    arg("左边", abi::sdt_double, "", kOpt), arg("顶边", abi::sdt_double, "", kOpt),
    arg("宽度", abi::sdt_double, "", kOpt), arg("高度", abi::sdt_double, "", kOpt),
};
constexpr abi::arg_info shadow_layer_args[]{
    arg("偏移X", abi::sdt_double), arg("偏移Y", abi::sdt_double),
    arg("模糊半径", abi::sdt_double), arg("颜色", abi::sdt_int),
    arg("仅阴影", abi::sdt_bool, "真=仅绘投影不含原内容", kOpt),
};
#endif

} // namespace

} // namespace algui_lib::detail

using namespace algui_lib::detail;

// ============================================================================
// 对象 0：画布（Canvas）成员命令注册（槽位 22..70）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 22, algui_canvas_ctor, canvas_ctor,
    member_cmd("构造", "Canvas_ctor", "构造画布对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 23, algui_canvas_copy, canvas_copy,
    member_cmd("复制", "Canvas_copy", "共享引用复制画布对象。", abi::sdt_null, 1, copy_canvas_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 24, algui_canvas_dtor, canvas_dtor,
    member_cmd("析构", "Canvas_dtor", "释放画布对象。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 25, algui_canvas_bind, canvas_bind,
    member_cmd("绑定", "Bind", "绑定布局中的自绘画布组件名，后续调用无需重复传入组件名。", abi::sdt_bool, 1, canvas_bind_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 26, algui_canvas_begin, canvas_begin,
    member_cmd("开始", "Begin", "开启一帧双缓冲自绘录制（可在 @异步 协程中无锁调用）。", abi::sdt_bool, 1, canvas_begin_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 27, algui_canvas_submit, canvas_submit,
    member_cmd("提交", "Submit", "原子提交本帧绘制列表并触发界面线程刷新。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 28, algui_canvas_invalidate, canvas_invalidate,
    member_cmd("请求重绘", "Invalidate", "请求重绘当前绑定的自绘画布（线程安全）。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 29, algui_canvas_await_frame, canvas_await_next_frame,
    member_cmd("等待下一帧", "AwaitNextFrame", "在 @异步 子程序中非阻塞挂起至下一渲染帧，返回本帧耗时毫秒数；窗口关闭返回 0。", abi::sdt_double, 0, nullptr, abi::CommandState::Async))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 30, algui_canvas_await_ptr, canvas_await_pointer,
    member_cmd("等待指针", "AwaitPointer", "在 @异步 子程序中挂起等待画布指针交互事件，触发返回真，窗口关闭返回假。", abi::sdt_bool, 1, wait_ptr_args, abi::CommandState::Async))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 31, algui_canvas_width, canvas_width,
    member_cmd("宽", "Width", "取画布当前逻辑宽度（像素，线程安全）。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 32, algui_canvas_height, canvas_height,
    member_cmd("高", "Height", "取画布当前逻辑高度（像素，线程安全）。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 33, algui_canvas_ptr_x, canvas_ptr_x,
    member_cmd("指针X", "PointerX", "取指针在画布内的局部 X 坐标。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 34, algui_canvas_ptr_y, canvas_ptr_y,
    member_cmd("指针Y", "PointerY", "取指针在画布内的局部 Y 坐标。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 35, algui_canvas_ptr_pressed, canvas_ptr_pressed,
    member_cmd("指针按下", "PointerPressed", "查询指针当前是否在画布内按下。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 36, algui_canvas_ptr_hovered, canvas_ptr_hovered,
    member_cmd("指针悬停", "PointerHovered", "查询指针当前是否悬停在画布内。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 37, algui_canvas_wheel, canvas_wheel_delta,
    member_cmd("滚轮增量", "WheelDelta", "取最近一次滚轮事件格数（正值向上）。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 38, algui_canvas_clear, canvas_clear,
    member_cmd("清屏", "Clear", "用指定颜色铺满清屏画布。", abi::sdt_null, 1, clear_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 39, algui_canvas_fill_rect, canvas_fill_rect,
    member_cmd("填充矩形", "FillRect", "填充实心矩形。", abi::sdt_null, 5, fill_rect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 40, algui_canvas_stroke_rect, canvas_stroke_rect,
    member_cmd("描边矩形", "StrokeRect", "绘制矩形边框。", abi::sdt_null, 6, stroke_rect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 41, algui_canvas_fill_rrect, canvas_fill_round_rect,
    member_cmd("填充圆角矩形", "FillRoundRect", "填充抗锯齿圆角矩形。", abi::sdt_null, 6, fill_rrect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 42, algui_canvas_stroke_rrect, canvas_stroke_round_rect,
    member_cmd("描边圆角矩形", "StrokeRoundRect", "描边抗锯齿圆角矩形。", abi::sdt_null, 7, stroke_rrect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 43, algui_canvas_fill_grad_rect, canvas_fill_gradient_rect,
    member_cmd("填充渐变矩形", "FillGradientRect", "填充线性渐变圆角矩形。", abi::sdt_null, 8, grad_rect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 44, algui_canvas_stroke_sweep, canvas_stroke_sweep_border,
    member_cmd("描边流光边框", "StrokeSweepBorder", "绘制可旋转扫描渐变流光圆角边框（支持霓虹外辉光）。", abi::sdt_null, 11, sweep_border_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 45, algui_canvas_rr_shadow, canvas_draw_round_rect_shadow,
    member_cmd("绘制圆角阴影", "DrawRoundRectShadow", "绘制高性能 CSS box-shadow 风格圆角柔和投影。", abi::sdt_null, 10, rr_shadow_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 46, algui_canvas_fill_ellipse, canvas_fill_ellipse,
    member_cmd("填充椭圆", "FillEllipse", "填充实心椭圆或正圆。", abi::sdt_null, 5, fill_rect_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 47, algui_canvas_fill_grad_ellipse, canvas_fill_gradient_ellipse,
    member_cmd("填充渐变椭圆", "FillGradientEllipse", "填充径向渐变椭圆（适合发光光球、水波涟漪与聚光灯）。", abi::sdt_null, 6, grad_ellipse_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 48, algui_canvas_fill_ring_sector, canvas_fill_ring_sector,
    member_cmd("填充圆环扇区", "FillRingSector", "绘制无缝圆弧圆环进度或饼图扇区。", abi::sdt_null, 8, ring_sector_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 49, algui_canvas_draw_line, canvas_draw_line,
    member_cmd("画直线", "DrawLine", "绘制圆头抗锯齿直线（支持可选霓虹外辉光）。", abi::sdt_null, 7, line_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 50, algui_canvas_draw_text, canvas_draw_text,
    member_cmd("绘制文本", "DrawText", "在矩形区域内绘制抗锯齿文本（支持字号/对齐/字重）。", abi::sdt_null, 10, draw_text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 51, algui_canvas_draw_text_fx, canvas_draw_text_effect,
    member_cmd("绘制特效文字", "DrawTextEffect", "绘制描边、投影、3D 立体、渐变或浮雕艺术文字。", abi::sdt_null, 12, draw_text_fx_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 52, algui_canvas_draw_image, canvas_draw_image,
    member_cmd("绘制图像", "DrawImage", "将 画布图像 对象绘制到目标矩形区域。", abi::sdt_null, 6, draw_img_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 53, algui_canvas_fill_path, canvas_fill_path,
    member_cmd("填充路径", "FillPath", "填充指定的 矢量路径 对象。", abi::sdt_null, 3, fill_path_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 54, algui_canvas_stroke_path, canvas_stroke_path,
    member_cmd("描边路径", "StrokePath", "描边指定的 矢量路径 对象（支持路径生长截断 Trim、流光虚线与霓虹外辉光）。", abi::sdt_null, 9, stroke_path_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 55, algui_canvas_clip_path, canvas_push_clip_path,
    member_cmd("压入路径裁剪", "PushClipPath", "将指定的 矢量路径 压入裁剪栈（与 弹出裁剪 配对）。", abi::sdt_null, 2, clip_path_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 56, algui_canvas_clip_rect, canvas_push_clip_rect,
    member_cmd("压入裁剪矩形", "PushClipRect", "压入矩形裁剪区域。", abi::sdt_null, 4, rect4_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 57, algui_canvas_clip_rrect, canvas_push_clip_round_rect,
    member_cmd("压入裁剪圆角", "PushClipRoundRect", "压入圆角矩形裁剪区域。", abi::sdt_null, 5, rrect5_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 58, algui_canvas_pop_clip, canvas_pop_clip,
    member_cmd("弹出裁剪", "PopClip", "弹出最近一次压入的裁剪区域。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 59, algui_canvas_push_translate, canvas_push_translate,
    member_cmd("压入平移", "PushTranslate", "压入 2D 平移变换（与 弹出变换 配对）。", abi::sdt_null, 2, pt_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 60, algui_canvas_push_rotate, canvas_push_rotate,
    member_cmd("压入旋转", "PushRotate", "绕中心点压入 2D 旋转变换（与 弹出变换 配对）。", abi::sdt_null, 3, rot_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 61, algui_canvas_push_scale, canvas_push_scale,
    member_cmd("压入缩放", "PushScale", "绕中心点压入 2D 缩放变换（支持负值镜像与弹性挤压）。", abi::sdt_null, 4, scale_skew_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 62, algui_canvas_push_skew, canvas_push_skew,
    member_cmd("压入斜切", "PushSkew", "绕中心点压入 2D 斜切变换。", abi::sdt_null, 4, scale_skew_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 63, algui_canvas_push_persp3d, canvas_push_perspective_3d,
    member_cmd("压入3D透视", "PushPerspective3D", "压入 Skia 原生 3D 透视矩阵变换（支持卡片翻转、倾斜与 Z 轴景深）。", abi::sdt_null, 9, persp_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 64, algui_canvas_pop_transform, canvas_pop_transform,
    member_cmd("弹出变换", "PopTransform", "弹出最近一次压入的 2D 或 3D 变换。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 65, algui_canvas_push_opacity, canvas_push_opacity_layer,
    member_cmd("压入透明层", "PushOpacityLayer", "压入整体透明度离屏图层（与 弹出图层 配对）。", abi::sdt_null, 5, opacity_layer_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 66, algui_canvas_push_blur, canvas_push_blur_layer,
    member_cmd("压入模糊层", "PushBlurLayer", "压入高斯模糊离屏图层。", abi::sdt_null, 5, blur_layer_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 67, algui_canvas_push_glass, canvas_push_glass_layer,
    member_cmd("压入毛玻璃层", "PushGlassLayer", "压入 Backdrop 实时毛玻璃图层（自动裁剪圆角并对下方画面高斯模糊）。", abi::sdt_null, 6, glass_layer_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 68, algui_canvas_push_gooey, canvas_push_gooey_layer,
    member_cmd("压入液态融合层", "PushGooeyLayer", "压入 Gooey 液态粘连融合滤镜图层（图层内靠近的圆球会自动产生水滴拉丝粘连）。", abi::sdt_null, 7, gooey_layer_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 69, algui_canvas_push_shadow, canvas_push_shadow_layer,
    member_cmd("压入投影层", "PushShadowLayer", "压入统一投影滤镜图层。", abi::sdt_null, 5, shadow_layer_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 70, algui_canvas_pop_layer, canvas_pop_layer,
    member_cmd("弹出图层", "PopLayer", "合成并弹出最近一次压入的离屏滤镜/透明/毛玻璃/液态图层。", abi::sdt_null, 0, nullptr))
