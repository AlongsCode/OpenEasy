// ============================================================================
// AlGUI 面向对象的 Skia 高级自绘、矢量路径、阻尼弹簧、图像与 @异步 帧循环系统
//
// 4 个原生 EDK RAII 封装对象（固定索引 0..3，永不随反射控件扩容漂移）：
//   - 类型 0: 画布       (Canvas)      —— 绑定自绘画布，双缓冲录制提交、2D/3D/滤镜栈与 @异步 帧/指针等待
//   - 类型 1: 矢量路径   (CanvasPath)  —— 可多实例复用的独立贝塞尔/圆弧矢量路径对象（值拷贝）
//   - 类型 2: 阻尼弹簧   (Spring)      —— 状态自包含的可打断阻尼弹簧物理对象（值拷贝）
//   - 类型 3: 画布图像   (CanvasImage) —— 引用计数 RAII 跨平台图像对象（PNG/JPEG/BMP/GIF/SVG）
// ============================================================================

#include <atomic>
#include <condition_variable>

namespace {

constexpr abi::data_type_t kTypeCanvas      = abi::local_type(0);
constexpr abi::data_type_t kTypeCanvasPath  = abi::local_type(1);
constexpr abi::data_type_t kTypeSpring      = abi::local_type(2);
constexpr abi::data_type_t kTypeCanvasImage = abi::local_type(3);

// ----------------------------------------------------------------------------
// 颜色与参数解码辅助（兼容易语言 COLORREF 0x00BBGGRR + RGBA 透明度）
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

inline bool arg_present(const Value* args, int count, int idx) noexcept {
    return args != nullptr && idx >= 0 && idx < count && args[idx].m_dtDataType != abi::sdt_null;
}

inline double arg_double(const Value* args, int count, int idx, double fallback = 0.0) noexcept {
    if (!arg_present(args, count, idx)) return fallback;
    const Value& v = args[idx];
    const auto dt = v.m_dtDataType & ~abi::dt_is_var;
    const bool by_ref = (v.m_dtDataType & abi::dt_is_var) != 0;
    switch (dt) {
    case abi::sdt_double: return by_ref ? (v.m_pDouble ? *v.m_pDouble : fallback) : v.m_double;
    case abi::sdt_float:  return by_ref ? (v.m_pFloat ? static_cast<double>(*v.m_pFloat) : fallback) : static_cast<double>(v.m_float);
    case abi::sdt_int:    return by_ref ? (v.m_pInt ? static_cast<double>(*v.m_pInt) : fallback) : static_cast<double>(v.m_int);
    case abi::sdt_int64:  return by_ref ? (v.m_pInt64 ? static_cast<double>(*v.m_pInt64) : fallback) : static_cast<double>(v.m_int64);
    case abi::sdt_short:  return by_ref ? (v.m_pShort ? static_cast<double>(*v.m_pShort) : fallback) : static_cast<double>(v.m_short);
    case abi::sdt_byte:   return by_ref ? (v.m_pByte ? static_cast<double>(*v.m_pByte) : fallback) : static_cast<double>(v.m_byte);
    case abi::sdt_uint32: return by_ref ? (v.m_pUInt ? static_cast<double>(*v.m_pUInt) : fallback) : static_cast<double>(v.m_uint);
    case abi::sdt_uint64: return by_ref ? (v.m_pUInt64 ? static_cast<double>(*v.m_pUInt64) : fallback) : static_cast<double>(v.m_uint64);
    case abi::sdt_uint16: return by_ref ? (v.m_pUInt16 ? static_cast<double>(*v.m_pUInt16) : fallback) : static_cast<double>(v.m_uint16);
    case abi::sdt_bool:   return by_ref ? (v.m_pBool && *v.m_pBool ? 1.0 : 0.0) : (v.m_bool ? 1.0 : 0.0);
    default: return fallback;
    }
}

inline float arg_float(const Value* args, int count, int idx, float fallback = 0.0f) noexcept {
    return static_cast<float>(arg_double(args, count, idx, static_cast<double>(fallback)));
}

inline int32_t arg_int(const Value* args, int count, int idx, int32_t fallback = 0) noexcept {
    if (!arg_present(args, count, idx)) return fallback;
    const Value& v = args[idx];
    const auto dt = v.m_dtDataType & ~abi::dt_is_var;
    const bool by_ref = (v.m_dtDataType & abi::dt_is_var) != 0;
    if (dt == abi::sdt_int) return by_ref ? (v.m_pInt ? *v.m_pInt : fallback) : v.m_int;
    if (dt == abi::sdt_uint32) return static_cast<int32_t>(by_ref ? (v.m_pUInt ? *v.m_pUInt : 0u) : v.m_uint);
    if (dt == abi::sdt_int64) return static_cast<int32_t>(by_ref ? (v.m_pInt64 ? *v.m_pInt64 : 0) : v.m_int64);
    return static_cast<int32_t>(std::llround(arg_double(args, count, idx, static_cast<double>(fallback))));
}

inline bool arg_bool(const Value* args, int count, int idx, bool fallback = false) noexcept {
    if (!arg_present(args, count, idx)) return fallback;
    return value_to_bool(args[idx]);
}

inline const char* arg_cstr(const Value* args, int count, int idx) noexcept {
    if (!arg_present(args, count, idx)) return nullptr;
    const Value& v = args[idx];
    const auto dt = v.m_dtDataType & ~abi::dt_is_var;
    if (dt != abi::sdt_text) return nullptr;
    if ((v.m_dtDataType & abi::dt_is_var) != 0) return v.m_ppText ? *v.m_ppText : nullptr;
    return v.m_pText;
}

// 提取复合对象底层指针槽（1 个平台字长句柄，兼容传值与传址）
struct HandleSlot {
    std::intptr_t ptr = 0;
};

inline HandleSlot* extract_handle_slot(Value* args, int count, int idx) noexcept {
    if (!args || idx < 0 || idx >= count) return nullptr;
    return edk::get_compound_param<HandleSlot>(args[idx]);
}

inline const HandleSlot* extract_const_handle_slot(const Value* args, int count, int idx) noexcept {
    if (!args || idx < 0 || idx >= count) return nullptr;
    return edk::get_compound_param<HandleSlot>(args[idx]);
}

// ----------------------------------------------------------------------------
// 双缓冲 DisplayList 指令集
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

struct ImageResource;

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

struct CanvasRuntime {
    std::atomic<bool> alive{true};
    alg_engine engine = 0;
    alg_window window = 0;
    alg_decl_doc* document = nullptr;
    Session* session = nullptr;

    std::mutex mtx;
    std::unordered_map<std::string, std::shared_ptr<PaintBoxSlot>> boxes;
    std::unordered_map<alg_widget, std::shared_ptr<PaintBoxSlot>> by_widget;
};

std::mutex g_canvas_rt_mtx;
std::shared_ptr<CanvasRuntime> g_canvas_rt;

inline std::shared_ptr<CanvasRuntime> acquire_canvas_rt() {
    std::lock_guard<std::mutex> lk(g_canvas_rt_mtx);
    return g_canvas_rt;
}

// ----------------------------------------------------------------------------
// UI 线程跨线程安全派发器
// ----------------------------------------------------------------------------

template <typename Fn>
bool run_on_ui_sync(const std::shared_ptr<CanvasRuntime>& rt, Fn&& fn) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;
    if (current && current == rt->session) {
        fn();
        return true;
    }
    struct SyncJob {
        std::shared_ptr<CanvasRuntime> rt;
        Fn fn;
        std::mutex mtx;
        std::condition_variable cv;
        bool done = false;
        bool ran = false;
        SyncJob(std::shared_ptr<CanvasRuntime> r, Fn f)
            : rt(std::move(r)), fn(std::move(f)) {}
    };
    auto job = std::make_shared<SyncJob>(rt, std::forward<Fn>(fn));
    auto* heap_holder = new (std::nothrow) std::shared_ptr<SyncJob>(job);
    if (!heap_holder) return false;
    const auto exec = [](void* p) {
        auto* holder = static_cast<std::shared_ptr<SyncJob>*>(p);
        if (!holder || !*holder) return;
        auto j = *holder;
        if (j->rt && j->rt->alive.load(std::memory_order_acquire)) {
            j->fn();
            std::lock_guard<std::mutex> lk(j->mtx);
            j->ran = true;
            j->done = true;
        } else {
            std::lock_guard<std::mutex> lk(j->mtx);
            j->done = true;
        }
        j->cv.notify_all();
    };
    const auto release = [](void* p) {
        auto* holder = static_cast<std::shared_ptr<SyncJob>*>(p);
        if (!holder) return;
        if (auto j = *holder) {
            std::lock_guard<std::mutex> lk(j->mtx);
            if (!j->done) {
                j->done = true;
                j->cv.notify_all();
            }
        }
        delete holder;
    };
    if (!alg_engine_post_ex(rt->engine, exec, heap_holder, release)) {
        delete heap_holder;
        return false;
    }
    std::unique_lock<std::mutex> lk(job->mtx);
    job->cv.wait(lk, [&] { return job->done || !rt->alive.load(std::memory_order_acquire); });
    return job->ran;
}

template <typename Fn>
bool post_on_ui_async(const std::shared_ptr<CanvasRuntime>& rt, Fn&& fn) {
    if (!rt || !rt->alive.load(std::memory_order_acquire)) return false;
    if (current && current == rt->session) {
        fn();
        return true;
    }
    struct AsyncJob {
        std::shared_ptr<CanvasRuntime> rt;
        Fn fn;
    };
    auto* job = new (std::nothrow) AsyncJob{rt, std::forward<Fn>(fn)};
    if (!job) return false;
    const auto exec = [](void* p) {
        auto* j = static_cast<AsyncJob*>(p);
        if (j && j->rt && j->rt->alive.load(std::memory_order_acquire)) j->fn();
    };
    const auto release = [](void* p) {
        delete static_cast<AsyncJob*>(p);
    };
    if (!alg_engine_post_ex(rt->engine, exec, job, release)) {
        delete job;
        return false;
    }
    return true;
}

// ----------------------------------------------------------------------------
// 图像 RAII 资源封装（析构时自动投递 UI 线程释放 Skia 图像）
// ----------------------------------------------------------------------------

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

// ----------------------------------------------------------------------------
// 重放引擎（带变换/图层/裁剪栈自动配平，绝不损坏 Skia 状态）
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

thread_local ReplayState* tl_immediate_replay = nullptr;
thread_local std::string  tl_immediate_box_name;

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

// 4) 画布图像对象：内部持有 std::shared_ptr<ImageResource>（零拷贝引用计数共享）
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

inline void canvas_emit(CanvasObj* obj, DrawCmd&& cmd) {
    if (obj && obj->recording) {
        obj->cmds.push_back(std::move(cmd));
    } else if (tl_immediate_replay) {
        execute_draw_cmd(*tl_immediate_replay, cmd);
    }
}

// ----------------------------------------------------------------------------
// PaintBox 宿主回调与 CanvasRuntime 生命周期
// ----------------------------------------------------------------------------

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

// Qualified names can be reused when a page is replaced. Index retained
// drawing commands by the actual widget, including its handle generation.
std::string canvas_widget_key(alg_widget widget) {
    return "@" + std::to_string(widget);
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
// 对象 1：矢量路径（CanvasPath）成员方法实现（槽位 71..84）
// ============================================================================

void path_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void path_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new PathObj(*reinterpret_cast<const PathObj*>(src->ptr))) : 0;
}

void path_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<PathObj*>(s->ptr);
    s->ptr = 0;
}

void path_clear(Value*, int count, Value* args) {
    if (PathObj* p = ensure_path_obj(args, count)) p->cmds.clear();
}

void path_move_to(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (p) p->cmds.push_back({ALG_PATH_MOVE_TO, arg_float(ua, uc, 0), arg_float(ua, uc, 1), 0, 0, 0, 0});
}

void path_line_to(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (p) p->cmds.push_back({ALG_PATH_LINE_TO, arg_float(ua, uc, 0), arg_float(ua, uc, 1), 0, 0, 0, 0});
}

void path_quad_to(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (p) p->cmds.push_back({ALG_PATH_QUAD_TO, arg_float(ua, uc, 0), arg_float(ua, uc, 1),
                              arg_float(ua, uc, 2), arg_float(ua, uc, 3), 0, 0});
}

void path_cubic_to(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (p) p->cmds.push_back({ALG_PATH_CUBIC_TO, arg_float(ua, uc, 0), arg_float(ua, uc, 1),
                              arg_float(ua, uc, 2), arg_float(ua, uc, 3),
                              arg_float(ua, uc, 4), arg_float(ua, uc, 5)});
}

void path_arc_to(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (p) p->cmds.push_back({ALG_PATH_ARC_TO, arg_float(ua, uc, 0), arg_float(ua, uc, 1),
                              arg_float(ua, uc, 2), arg_float(ua, uc, 3),
                              arg_float(ua, uc, 4), arg_float(ua, uc, 5)});
}

void path_add_rect(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (!p) return;
    const float x = arg_float(ua, uc, 0), y = arg_float(ua, uc, 1);
    const float w = arg_float(ua, uc, 2), h = arg_float(ua, uc, 3);
    p->cmds.push_back({ALG_PATH_MOVE_TO, x, y, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_LINE_TO, x + w, y, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_LINE_TO, x + w, y + h, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_LINE_TO, x, y + h, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_CLOSE, 0, 0, 0, 0, 0, 0});
}

void path_add_round_rect(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (!p) return;
    const float x = arg_float(ua, uc, 0), y = arg_float(ua, uc, 1);
    const float w = arg_float(ua, uc, 2), h = arg_float(ua, uc, 3);
    const float r = std::clamp(arg_float(ua, uc, 4, 0.0f), 0.0f, std::min(w, h) * 0.5f);
    if (r <= 0.1f) {
        p->cmds.push_back({ALG_PATH_MOVE_TO, x, y, 0, 0, 0, 0});
        p->cmds.push_back({ALG_PATH_LINE_TO, x + w, y, 0, 0, 0, 0});
        p->cmds.push_back({ALG_PATH_LINE_TO, x + w, y + h, 0, 0, 0, 0});
        p->cmds.push_back({ALG_PATH_LINE_TO, x, y + h, 0, 0, 0, 0});
        p->cmds.push_back({ALG_PATH_CLOSE, 0, 0, 0, 0, 0, 0});
        return;
    }
    const float d = r * 2.0f;
    p->cmds.push_back({ALG_PATH_MOVE_TO, x + r, y, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_LINE_TO, x + w - r, y, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_ARC_TO, x + w - d, y, d, d, -90.0f, 90.0f});
    p->cmds.push_back({ALG_PATH_LINE_TO, x + w, y + h - r, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_ARC_TO, x + w - d, y + h - d, d, d, 0.0f, 90.0f});
    p->cmds.push_back({ALG_PATH_LINE_TO, x + r, y + h, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_ARC_TO, x, y + h - d, d, d, 90.0f, 90.0f});
    p->cmds.push_back({ALG_PATH_LINE_TO, x, y + r, 0, 0, 0, 0});
    p->cmds.push_back({ALG_PATH_ARC_TO, x, y, d, d, 180.0f, 90.0f});
    p->cmds.push_back({ALG_PATH_CLOSE, 0, 0, 0, 0, 0, 0});
}

void path_add_ellipse(Value*, int count, Value* args) {
    PathObj* p = ensure_path_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (!p) return;
    const float x = arg_float(ua, uc, 0), y = arg_float(ua, uc, 1);
    const float w = arg_float(ua, uc, 2), h = arg_float(ua, uc, 3);
    p->cmds.push_back({ALG_PATH_ARC_TO, x, y, w, h, 0.0f, 180.0f});
    p->cmds.push_back({ALG_PATH_ARC_TO, x, y, w, h, 180.0f, 180.0f});
    p->cmds.push_back({ALG_PATH_CLOSE, 0, 0, 0, 0, 0, 0});
}

void path_close(Value*, int count, Value* args) {
    if (PathObj* p = ensure_path_obj(args, count)) p->cmds.push_back({ALG_PATH_CLOSE, 0, 0, 0, 0, 0, 0});
}

void path_count(Value* out, int count, Value* args) {
    const PathObj* p = peek_path_obj(args, count, 0);
    if (out) out->m_int = p ? static_cast<int32_t>(p->cmds.size()) : 0;
}

// ============================================================================
// 对象 2：阻尼弹簧（Spring）成员方法实现（槽位 85..96）
// ============================================================================

void spring_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void spring_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new SpringObj(*reinterpret_cast<const SpringObj*>(src->ptr))) : 0;
}

void spring_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<SpringObj*>(s->ptr);
    s->ptr = 0;
}

void spring_init(Value*, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) {
        alg_spring_init(&obj->sp, arg_float(ua, uc, 0, 0.0f),
                        arg_float(ua, uc, 1, 0.35f), arg_float(ua, uc, 2, 0.75f));
    }
}

void spring_set_target(Value*, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) alg_spring_set_target(&obj->sp, arg_float(ua, uc, 0, 0.0f));
}

void spring_impulse(Value*, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) alg_spring_impulse(&obj->sp, arg_float(ua, uc, 0, 0.0f));
}

void spring_snap(Value*, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    if (obj) alg_spring_snap(&obj->sp, arg_float(ua, uc, 0, 0.0f));
}

void spring_step(Value* out, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t active = obj ? alg_spring_step(&obj->sp, arg_float(ua, uc, 0, 16.0f)) : 0;
    if (out) out->m_bool = active != 0 ? 1 : 0;
}

void spring_get_value(Value* out, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    if (out) out->m_double = obj ? static_cast<double>(obj->sp.value) : 0.0;
}

void spring_get_velocity(Value* out, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    if (out) out->m_double = obj ? static_cast<double>(obj->sp.velocity) : 0.0;
}

void spring_get_target(Value* out, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    if (out) out->m_double = obj ? static_cast<double>(obj->sp.target) : 0.0;
}

void spring_is_active(Value* out, int count, Value* args) {
    SpringObj* obj = ensure_spring_obj(args, count);
    if (out) out->m_bool = (obj && alg_spring_is_active(&obj->sp) != 0) ? 1 : 0;
}

// ============================================================================
// 对象 3：画布图像（CanvasImage）成员方法实现（槽位 97..106）
// ============================================================================

void image_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void image_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new ImageObj(*reinterpret_cast<const ImageObj*>(src->ptr))) : 0;
}

void image_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<ImageObj*>(s->ptr);
    s->ptr = 0;
}

void image_load_file(Value* out, int count, Value* args) {
    bool ok = false;
    ImageObj* obj = ensure_image_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* path = arg_cstr(ua, uc, 0);
    auto rt = acquire_canvas_rt();
    if (obj && path && *path && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string p(path);
        alg_image h = 0;
        alg_size sz{};
        run_on_ui_sync(rt, [&]() {
            if (rt->engine) {
                h = alg_image_load(rt->engine, p.c_str());
                if (h) sz = alg_image_size(h);
            }
        });
        if (h) {
            auto r = std::make_shared<ImageResource>();
            r->owner_rt = rt;
            r->handle = h;
            r->width = sz.w;
            r->height = sz.h;
            obj->res = std::move(r);
            ok = true;
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void image_load_mem(Value* out, int count, Value* args) {
    bool ok = false;
    ImageObj* obj = ensure_image_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    auto rt = acquire_canvas_rt();
    if (obj && arg_present(ua, uc, 0) && rt && rt->alive.load(std::memory_order_acquire)) {
        const auto* raw = ua[0].m_pBin;
        if (raw) {
            int32_t len = 0;
            std::memcpy(&len, raw + 4, 4);
            if (len > 0) {
                std::vector<uint8_t> bytes(raw + 8, raw + 8 + len);
                alg_image h = 0;
                alg_size sz{};
                run_on_ui_sync(rt, [&]() {
                    if (rt->engine) {
                        h = alg_image_load_memory(rt->engine, bytes.data(), bytes.size());
                        if (h) sz = alg_image_size(h);
                    }
                });
                if (h) {
                    auto r = std::make_shared<ImageResource>();
                    r->owner_rt = rt;
                    r->handle = h;
                    r->width = sz.w;
                    r->height = sz.h;
                    obj->res = std::move(r);
                    ok = true;
                }
            }
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void image_load_svg(Value* out, int count, Value* args) {
    bool ok = false;
    ImageObj* obj = ensure_image_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* path = arg_cstr(ua, uc, 0);
    const int32_t w = arg_int(ua, uc, 1, 0);
    const int32_t h_px = arg_int(ua, uc, 2, 0);
    auto rt = acquire_canvas_rt();
    if (obj && path && *path && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string p(path);
        alg_image h = 0;
        alg_size sz{};
        run_on_ui_sync(rt, [&]() {
            if (rt->engine) {
                h = alg_image_load_svg(rt->engine, p.c_str(), w, h_px);
                if (h) sz = alg_image_size(h);
            }
        });
        if (h) {
            auto r = std::make_shared<ImageResource>();
            r->owner_rt = rt;
            r->handle = h;
            r->width = sz.w;
            r->height = sz.h;
            obj->res = std::move(r);
            ok = true;
        }
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void image_release(Value*, int count, Value* args) {
    if (ImageObj* obj = ensure_image_obj(args, count)) obj->res.reset();
}

void image_is_valid(Value* out, int count, Value* args) {
    const ImageObj* obj = peek_image_obj(args, count, 0);
    if (out) out->m_bool = (obj && obj->res && obj->res->handle != 0) ? 1 : 0;
}

void image_width(Value* out, int count, Value* args) {
    const ImageObj* obj = peek_image_obj(args, count, 0);
    if (out) out->m_double = (obj && obj->res) ? static_cast<double>(obj->res->width) : 0.0;
}

void image_height(Value* out, int count, Value* args) {
    const ImageObj* obj = peek_image_obj(args, count, 0);
    if (out) out->m_double = (obj && obj->res) ? static_cast<double>(obj->res->height) : 0.0;
}

// ============================================================================
// EDK 元数据：参数表、成员命令表与 4 个原生对象类型定义
// ============================================================================

#ifndef __E_STATIC_LIB
constexpr abi::cmd_info member_cmd(const char* name, const char* symbol, const char* help,
                                   abi::data_type_t ret, int count, const abi::arg_info* args,
                                   abi::CommandState extra_state = abi::CommandState::None) {
    return {.m_szName = name, .m_szEgName = symbol, .m_szExplain = help,
        .m_shtCategory = -1, .m_wState = abi::cmd_os(os) | extra_state, .m_dtRetValType = ret,
        .m_shtUserLevel = abi::level::simple, .m_nArgCount = count, .m_pBeginArgInfo = args};
}

constexpr auto kOpt = abi::ArgState::DefaultValueEmpty;
constexpr auto kObjCtor = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct;
constexpr auto kObjCopy = abi::CommandState::Hidden | abi::CommandState::ObjectCopy;
constexpr auto kObjFree = abi::CommandState::Hidden | abi::CommandState::ObjectFree;

constexpr abi::arg_info screenshot_args[]{
    arg("保存路径", abi::sdt_text, "输出 PNG 文件路径（UTF-8）"),
    arg("宽度", abi::sdt_int, "离屏渲染宽度（<=0 取当前窗口宽）", kOpt),
    arg("高度", abi::sdt_int, "离屏渲染高度（<=0 取当前窗口高）", kOpt),
};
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

constexpr abi::arg_info copy_canvas_args[]{arg("源画布", kTypeCanvas)};
constexpr abi::arg_info copy_path_args[]{arg("源路径", kTypeCanvasPath)};
constexpr abi::arg_info copy_spring_args[]{arg("源弹簧", kTypeSpring)};
constexpr abi::arg_info copy_image_args[]{arg("源图像", kTypeCanvasImage)};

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
    arg("颜色3", abi::sdt_int, "可选第三色标（自动首尾闭环）", kOpt),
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
constexpr abi::arg_info rect4_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
};
constexpr abi::arg_info rrect5_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("圆角半径", abi::sdt_double),
};
constexpr abi::arg_info pt_args[]{arg("X", abi::sdt_double), arg("Y", abi::sdt_double)};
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
constexpr abi::arg_info quad_args[]{
    arg("控制X", abi::sdt_double), arg("控制Y", abi::sdt_double),
    arg("终点X", abi::sdt_double), arg("终点Y", abi::sdt_double),
};
constexpr abi::arg_info cubic_args[]{
    arg("控制1X", abi::sdt_double), arg("控制1Y", abi::sdt_double),
    arg("控制2X", abi::sdt_double), arg("控制2Y", abi::sdt_double),
    arg("终点X", abi::sdt_double), arg("终点Y", abi::sdt_double),
};
constexpr abi::arg_info arc_args[]{
    arg("左边", abi::sdt_double), arg("顶边", abi::sdt_double),
    arg("宽度", abi::sdt_double), arg("高度", abi::sdt_double),
    arg("起始角度", abi::sdt_double), arg("扫过角度", abi::sdt_double),
};
constexpr abi::arg_info spring_init_args[]{
    arg("初始值", abi::sdt_double),
    arg("响应周期", abi::sdt_double, "秒，越小越快（默认 0.35）", kOpt),
    arg("阻尼比", abi::sdt_double, "<1 弹性过冲，=1 临界阻尼（默认 0.75）", kOpt),
};
constexpr abi::arg_info single_double_args[]{arg("数值", abi::sdt_double)};
constexpr abi::arg_info dt_args[]{arg("帧间隔毫秒", abi::sdt_double, "本帧耗时（可直接传入 画布.等待下一帧 () 的返回值）")};
constexpr abi::arg_info img_path_args[]{arg("文件路径", abi::sdt_text, "支持 PNG/JPEG/BMP/GIF/SVG")};
constexpr abi::arg_info img_bin_args[]{arg("图像数据", abi::sdt_bin, "PNG/JPEG/SVG 字节集")};
constexpr abi::arg_info img_svg_args[]{
    arg("文件路径", abi::sdt_text, "SVG 矢量文件路径"),
    arg("宽度", abi::sdt_int, "目标光栅化宽度（0 取原始尺寸）", kOpt),
    arg("高度", abi::sdt_int, "目标光栅化高度（0 按比例缩放）", kOpt),
};

constexpr abi::lib_data_type_element kOpaqueHandleField[]{
    {.m_dtType = abi::sdt_int_ptr, .m_pArySpec = nullptr, .m_szName = "句柄",
     .m_szEgName = "handle", .m_szExplain = "内部对象句柄",
     .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0}
};

constexpr std::int32_t kCanvasMethods[]{
    22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38,
    39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
    56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70
};
constexpr std::int32_t kPathMethods[]{71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84};
constexpr std::int32_t kSpringMethods[]{85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96};
constexpr std::int32_t kImageMethods[]{97, 98, 99, 100, 101, 102, 103, 104, 105, 106};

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
             "可打断阻尼弹簧物理对象：帧率无关解析解，支持运动中途丝滑改变目标与施加冲量。",
             kSpringMethods, sizeof(kSpringMethods) / sizeof(kSpringMethods[0]));
    push_obj("画布图像", "CanvasImage",
             "RAII 自动释放的跨平台图像对象（支持 PNG/JPEG/BMP/GIF/SVG 矢量图），可直接交由画布绘制。",
             kImageMethods, sizeof(kImageMethods) / sizeof(kImageMethods[0]));
}
#endif

} // namespace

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

// ============================================================================
// 对象 1：矢量路径（CanvasPath）成员命令注册（槽位 71..84）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 71, algui_path_ctor, path_ctor,
    member_cmd("构造", "Path_ctor", "构造矢量路径对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 72, algui_path_copy, path_copy,
    member_cmd("复制", "Path_copy", "深拷贝矢量路径对象。", abi::sdt_null, 1, copy_path_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 73, algui_path_dtor, path_dtor,
    member_cmd("析构", "Path_dtor", "销毁矢量路径对象。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 74, algui_path_clear, path_clear,
    member_cmd("清空", "Clear", "清空路径内所有线段与曲线命令。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 75, algui_path_move_to, path_move_to,
    member_cmd("移至", "MoveTo", "将路径画笔移动到新起点 (X, Y)。", abi::sdt_null, 2, pt_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 76, algui_path_line_to, path_line_to,
    member_cmd("连线", "LineTo", "从当前点向 (X, Y) 追加直线段。", abi::sdt_null, 2, pt_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 77, algui_path_quad_to, path_quad_to,
    member_cmd("二次贝塞尔", "QuadTo", "追加二次贝塞尔曲线段。", abi::sdt_null, 4, quad_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 78, algui_path_cubic_to, path_cubic_to,
    member_cmd("三次贝塞尔", "CubicTo", "追加三次贝塞尔曲线段。", abi::sdt_null, 6, cubic_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 79, algui_path_arc_to, path_arc_to,
    member_cmd("圆弧", "ArcTo", "按外接矩形与角度追加椭圆弧段。", abi::sdt_null, 6, arc_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 80, algui_path_add_rect, path_add_rect,
    member_cmd("添加矩形", "AddRect", "向路径添加一个闭合矩形子路径。", abi::sdt_null, 4, rect4_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 81, algui_path_add_rrect, path_add_round_rect,
    member_cmd("添加圆角矩形", "AddRoundRect", "向路径添加一个闭合圆角矩形子路径。", abi::sdt_null, 5, rrect5_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 82, algui_path_add_ellipse, path_add_ellipse,
    member_cmd("添加椭圆", "AddEllipse", "向路径添加一个闭合椭圆子路径。", abi::sdt_null, 4, rect4_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 83, algui_path_close, path_close,
    member_cmd("闭合", "Close", "闭合当前子路径。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 84, algui_path_count, path_count,
    member_cmd("取命令数", "Count", "返回路径中当前包含的矢量命令条数。", abi::sdt_int, 0, nullptr))

// ============================================================================
// 对象 2：阻尼弹簧（Spring）成员命令注册（槽位 85..96）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 85, algui_spring_ctor, spring_ctor,
    member_cmd("构造", "Spring_ctor", "构造阻尼弹簧对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 86, algui_spring_copy, spring_copy,
    member_cmd("复制", "Spring_copy", "复制阻尼弹簧状态。", abi::sdt_null, 1, copy_spring_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 87, algui_spring_dtor, spring_dtor,
    member_cmd("析构", "Spring_dtor", "销毁阻尼弹簧对象。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 88, algui_spring_init, spring_init,
    member_cmd("初始化", "Init", "设置弹簧初始值、响应周期（秒）与阻尼比。", abi::sdt_null, 3, spring_init_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 89, algui_spring_set_target, spring_set_target,
    member_cmd("置目标", "SetTarget", "设置新的目标位置（运动中途改目标会保留当前速度平滑转弯）。", abi::sdt_null, 1, single_double_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 90, algui_spring_impulse, spring_impulse,
    member_cmd("施加冲量", "Impulse", "向弹簧叠加瞬时速度冲量（适合点击回弹/撞击手感）。", abi::sdt_null, 1, single_double_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 91, algui_spring_snap, spring_snap,
    member_cmd("瞬移", "Snap", "立即将弹簧位置与目标同步到指定值并清零速度。", abi::sdt_null, 1, single_double_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 92, algui_spring_step, spring_step,
    member_cmd("推进", "Step", "按帧间隔毫秒推进弹簧物理，仍在运动返回真，已静止收敛返回假。", abi::sdt_bool, 1, dt_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 93, algui_spring_value, spring_get_value,
    member_cmd("取当前值", "Value", "读取弹簧当前位置值。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 94, algui_spring_velocity, spring_get_velocity,
    member_cmd("取速度", "Velocity", "读取弹簧当前速度（单位/秒）。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 95, algui_spring_target, spring_get_target,
    member_cmd("取目标", "Target", "读取弹簧当前目标位置。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 96, algui_spring_active, spring_is_active,
    member_cmd("运动中", "IsActive", "查询弹簧是否尚未收敛静止。", abi::sdt_bool, 0, nullptr))

// ============================================================================
// 对象 3：画布图像（CanvasImage）成员命令注册（槽位 97..106）
// ============================================================================

EDK_DEFINE_NAMED_RAW_CMD(Algui, 97, algui_image_ctor, image_ctor,
    member_cmd("构造", "Image_ctor", "构造画布图像对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 98, algui_image_copy, image_copy,
    member_cmd("复制", "Image_copy", "引用计数共享复制画布图像对象。", abi::sdt_null, 1, copy_image_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 99, algui_image_dtor, image_dtor,
    member_cmd("析构", "Image_dtor", "释放画布图像对象（最后一个引用释放时自动回收 GPU/Skia 图像）。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 100, algui_image_load_file, image_load_file,
    member_cmd("加载文件", "LoadFile", "从文件路径加载 PNG/JPEG/BMP/GIF/SVG 图像。", abi::sdt_bool, 1, img_path_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 101, algui_image_load_mem, image_load_mem,
    member_cmd("加载内存", "LoadMemory", "从字节集加载 PNG/JPEG/SVG 图像。", abi::sdt_bool, 1, img_bin_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 102, algui_image_load_svg, image_load_svg,
    member_cmd("加载SVG", "LoadSvg", "按目标像素尺寸高清光栅化加载 SVG 矢量图标。", abi::sdt_bool, 3, img_svg_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 103, algui_image_release, image_release,
    member_cmd("释放", "Release", "主动提前释放当前图像资源。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 104, algui_image_valid, image_is_valid,
    member_cmd("是否有效", "IsValid", "查询图像是否已成功加载且有效。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 105, algui_image_width, image_width,
    member_cmd("取宽度", "Width", "取图像原始宽度（像素）。", abi::sdt_double, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 106, algui_image_height, image_height,
    member_cmd("取高度", "Height", "取图像原始高度（像素）。", abi::sdt_double, 0, nullptr))
