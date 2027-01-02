#pragma once

#include "canvas_api.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace algui_lib::detail {

inline constexpr abi::data_type_t kTypeCanvas      = abi::local_type(0);
inline constexpr abi::data_type_t kTypeCanvasPath  = abi::local_type(1);
inline constexpr abi::data_type_t kTypeSpring      = abi::local_type(2);
inline constexpr abi::data_type_t kTypeCanvasImage = abi::local_type(3);

// ----------------------------------------------------------------------------
// 颜色解码辅助（兼容易语言 COLORREF 0x00BBGGRR + RGBA 透明度）
// ----------------------------------------------------------------------------

inline alg_color decode_easy_color(int32_t raw) noexcept {
    const uint32_t u = static_cast<uint32_t>(raw);
    const uint8_t r = static_cast<uint8_t>(u & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((u >> 8) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((u >> 16) & 0xFFu);
    const uint8_t raw_a = static_cast<uint8_t>((u >> 24) & 0xFFu);
    const uint8_t a = (raw_a == 0u) ? 255u : (raw_a == 1u ? 0u : raw_a);
    return alg_color{r, g, b, a};
}

inline int32_t encode_easy_rgba(int32_t r, int32_t g, int32_t b, int32_t a) noexcept {
    const uint32_t ur = static_cast<uint32_t>(std::clamp(r, 0, 255));
    const uint32_t ug = static_cast<uint32_t>(std::clamp(g, 0, 255));
    const uint32_t ub = static_cast<uint32_t>(std::clamp(b, 0, 255));
    const int32_t ca = std::clamp(a, 0, 255);
    const uint32_t ua = (ca == 0) ? 1u : (ca == 1 ? 2u : static_cast<uint32_t>(ca));
    return static_cast<int32_t>(ur | (ug << 8) | (ub << 16) | (ua << 24));
}

// ----------------------------------------------------------------------------
// 双缓冲 DisplayList 指令集与图像 RAII 资源封装
// ----------------------------------------------------------------------------

enum class DrawOp : uint8_t {
    Clear,
    FillRect,
    StrokeRect,
    FillRoundRect,
    StrokeRoundRect,
    FillGradientRect,
    StrokeSweepBorder,
    DrawRoundRectShadow,
    FillEllipse,
    FillGradientEllipse,
    FillRingSector,
    DrawLine,
    FillPath,
    StrokePath,
    PushClipPath,
    PushClipRect,
    PushClipRoundRect,
    PopClip,
    PushTranslate,
    PushRotate,
    PushScale,
    PushSkew,
    PushPerspective3D,
    PopTransform,
    PushOpacityLayer,
    PushBlurLayer,
    PushGlassLayer,
    PushGooeyLayer,
    PushShadowLayer,
    PopLayer,
    DrawText,
    DrawTextEffect,
    DrawImage,
};

struct ImageResource {
    std::weak_ptr<CanvasRuntime> owner_rt;
    alg_image handle = 0;
    float width = 0.0f;
    float height = 0.0f;

    ~ImageResource() {
        const alg_image h = handle;
        handle = 0;
        if (h == 0) return;
        if (auto rt = owner_rt.lock(); rt && rt->alive.load(std::memory_order_acquire)) {
            post_on_ui_async(rt, [h]() { alg_image_destroy(h); });
        }
    }
};

struct DrawCmd {
    DrawOp op = DrawOp::Clear;
    alg_rect rect{};
    float f0 = 0.0f, f1 = 0.0f, f2 = 0.0f, f3 = 0.0f, f4 = 0.0f, f5 = 0.0f, f6 = 0.0f, f7 = 0.0f;
    int32_t i0 = 0, i1 = 0, i2 = 0;
    alg_color c0{}, c1{}, c2{}, c3{};
    std::shared_ptr<ImageResource> image_ref; // 延长图像生命周期直到该帧完成重放
    std::string text;
    std::vector<alg_path_cmd> path;
};

struct PointerWaiter {
    int64_t task_id = 0;
    int32_t filter_kind = 0;
};

struct PaintBoxSlot {
    std::string name;
    alg_widget  widget = 0;
    float       width  = 0.0f;
    float       height = 0.0f;
    Handler     user_paint_handler = nullptr;
    std::vector<DrawCmd> front_cmds;
    std::vector<int64_t> frame_waiters;
    std::vector<PointerWaiter> pointer_waiters;
};

// ----------------------------------------------------------------------------
// 重放引擎状态（带变换/图层/裁剪栈自动配平）
// ----------------------------------------------------------------------------

enum class XformKind : uint8_t { Translate, Rotate, Scale, Skew, Perspective };
struct LayerStackItem { bool has_clip = false; };

struct ReplayState {
    alg_canvas* cv = nullptr;
    alg_widget  owner = 0;
    float       w = 0.0f;
    float       h = 0.0f;
    std::vector<XformKind>      xforms;
    std::vector<LayerStackItem> layers;
    int32_t                     clips = 0;

    void pop_one_xform() {
        if (xforms.empty()) return;
        const XformKind k = xforms.back();
        xforms.pop_back();
        switch (k) {
        case XformKind::Translate:   alg_canvas_pop_translation(cv); break;
        case XformKind::Rotate:      alg_canvas_pop_rotation(cv); break;
        case XformKind::Scale:       alg_canvas_pop_scale(cv); break;
        case XformKind::Skew:        alg_canvas_pop_skew(cv); break;
        case XformKind::Perspective: alg_canvas_pop_transform(cv); break;
        }
    }

    void pop_one_layer() {
        if (layers.empty()) return;
        const LayerStackItem item = layers.back();
        layers.pop_back();
        alg_canvas_pop_layer(cv);
        if (item.has_clip) alg_canvas_pop_clip(cv);
    }

    void unwind() {
        while (!xforms.empty()) pop_one_xform();
        while (!layers.empty()) pop_one_layer();
        while (clips > 0) { alg_canvas_pop_clip(cv); --clips; }
    }
};

extern thread_local ReplayState* tl_immediate_replay;
extern thread_local std::string  tl_immediate_box_name;

// ----------------------------------------------------------------------------
// 4 个原生对象底层实体（CanvasObj / PathObj / SpringObj / ImageObj）
// ----------------------------------------------------------------------------

// 1) 画布对象：引用计数共享（便于把画布传给辅助子程序共同绘制同一帧）
struct CanvasObj {
    std::atomic<int32_t> refs{1};
    std::string target_name;
    bool recording = false;
    std::vector<DrawCmd> cmds;

    void retain() noexcept { refs.fetch_add(1, std::memory_order_relaxed); }
    void release() noexcept {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) <= 1) delete this;
    }
};

// 2) 矢量路径对象：独立值语义（深拷贝）
struct PathObj {
    std::vector<alg_path_cmd> cmds;
};

// 3) 阻尼弹簧对象：独立值语义（深拷贝）
struct SpringObj {
    alg_spring sp{0.0f, 0.0f, 0.0f, 0.35f, 0.75f, 0.001f};
};

// 4) 画布图像对象：内部持有 std::shared_ptr<ImageResource>（通过引用计数共享图像资源）
struct ImageObj {
    std::shared_ptr<ImageResource> res;
};

inline CanvasObj* ensure_canvas_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) {
        s->ptr = reinterpret_cast<std::intptr_t>(new CanvasObj());
    }
    return reinterpret_cast<CanvasObj*>(s->ptr);
}

inline PathObj* ensure_path_obj(Value* args, int count, int idx = 0) {
    HandleSlot* s = extract_handle_slot(args, count, idx);
    if (!s) return nullptr;
    if (!s->ptr) {
        s->ptr = reinterpret_cast<std::intptr_t>(new PathObj());
    }
    return reinterpret_cast<PathObj*>(s->ptr);
}

inline const PathObj* peek_path_obj(const Value* args, int count, int idx) {
    const HandleSlot* s = extract_const_handle_slot(args, count, idx);
    return (s && s->ptr) ? reinterpret_cast<const PathObj*>(s->ptr) : nullptr;
}

inline SpringObj* ensure_spring_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) {
        s->ptr = reinterpret_cast<std::intptr_t>(new SpringObj());
    }
    return reinterpret_cast<SpringObj*>(s->ptr);
}

inline ImageObj* ensure_image_obj(Value* args, int count, int idx = 0) {
    HandleSlot* s = extract_handle_slot(args, count, idx);
    if (!s) return nullptr;
    if (!s->ptr) {
        s->ptr = reinterpret_cast<std::intptr_t>(new ImageObj());
    }
    return reinterpret_cast<ImageObj*>(s->ptr);
}

inline const ImageObj* peek_image_obj(const Value* args, int count, int idx) {
    const HandleSlot* s = extract_const_handle_slot(args, count, idx);
    return (s && s->ptr) ? reinterpret_cast<const ImageObj*>(s->ptr) : nullptr;
}

// ----------------------------------------------------------------------------
// 跨编译单元共享的画布运行时与重放辅助（定义于 canvas_api.cpp）
// ----------------------------------------------------------------------------

void execute_draw_cmd(ReplayState& st, const DrawCmd& cmd);
void canvas_emit(CanvasObj* obj, DrawCmd&& cmd);
void complete_task_double(const abi::async_vtable* avt, int64_t tid, double val);
void complete_task_bool(const abi::async_vtable* avt, int64_t tid, bool val);
PaintBoxSlot* find_paint_box_locked(CanvasRuntime& rt, const char* name);
bool bind_canvas_locked(CanvasRuntime& rt, CanvasObj& obj);
bool query_canvas_obj_slot(CanvasObj* obj, alg_widget& out_w, float& out_bw, float& out_bh);

// ----------------------------------------------------------------------------
// 跨画布/矢量路径共享的 EDK 参数元数据（静态库构建省略）
// ----------------------------------------------------------------------------

#ifndef __E_STATIC_LIB
inline constexpr abi::arg_info rect4_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
};
inline constexpr abi::arg_info rrect5_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
};
inline constexpr abi::arg_info pt_args[]{
    arg("X", abi::sdt_double), arg("Y", abi::sdt_double),
};
#endif

} // namespace algui_lib::detail
