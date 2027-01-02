// ============================================================================
// AlGUI 矢量路径（CanvasPath）、阻尼弹簧（Spring）、画布图像（CanvasImage）
// 成员方法实现与 EDK 槽位注册（槽位 71..106）
// ============================================================================

#include "canvas_internal.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace algui_lib::detail {

namespace {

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
// 路径 / 弹簧 / 图像参数元数据（静态库构建省略）
// ============================================================================

#ifndef __E_STATIC_LIB
constexpr abi::arg_info copy_path_args[]{arg("源路径", kTypeCanvasPath)};
constexpr abi::arg_info copy_spring_args[]{arg("源弹簧", kTypeSpring)};
constexpr abi::arg_info copy_image_args[]{arg("源图像", kTypeCanvasImage)};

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
#endif

} // namespace

} // namespace algui_lib::detail

using namespace algui_lib::detail;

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
