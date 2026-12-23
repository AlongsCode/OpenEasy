// 第三方全平台自绘组件支持库参考实现：仪表盘（algui_gauge）
// 一份源码同时编译为动态 .fne（经 alg_host_api 共享宿主引擎）与静态 _static.lib（直接链接唯一 algui_static.lib，零符号重定义）。
#include <edk.hpp>
#include <algui/algui_plugin.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

namespace abi = edk::abi;
namespace {

constexpr const char* kGaugeGuid      = "c9a74f32e1084d27b3c4610955e8a2f1";
constexpr const char* kGaugeClassName = "ext.gauge";
constexpr const char* kGaugeShortName = "gauge";
constexpr float       kPi             = 3.14159265358979323846f;

struct GaugeState {
    double      value   = 72.0;
    double      min_val = 0.0;
    double      max_val = 100.0;
    std::string title   = "CPU 负载";
    std::string unit    = "%";
    alg_color   accent  = {37, 99, 235, 255};
    alg_color   track   = {226, 232, 240, 255};
    void*       change_slot = nullptr;
    bool        dragging = false;
};

struct GaugeSlot {
    GaugeState* ptr;
};

GaugeState* get_state(alg_widget w) {
    auto* slot = static_cast<GaugeSlot*>(alg_widget_user_data(w));
    return slot ? slot->ptr : nullptr;
}

int32_t copy_str(std::string_view src, char* buf, int32_t cap) {
    const int32_t need = static_cast<int32_t>(src.size());
    if (!buf || cap <= 0) return need;
    const int32_t n = std::min(need, cap - 1);
    if (n > 0) std::memcpy(buf, src.data(), static_cast<size_t>(n));
    buf[n] = '\0';
    return need;
}

std::string fmt_num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    return buf;
}

std::string fmt_hex(alg_color c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", c.r, c.g, c.b);
    return buf;
}

void draw_line_stroke(alg_canvas* c, float x0, float y0, float x1, float y1, alg_color color, float width) {
    alg_path_cmd cmds[2]{};
    cmds[0].op = ALG_PATH_MOVE_TO; cmds[0].x0 = x0; cmds[0].y0 = y0;
    cmds[1].op = ALG_PATH_LINE_TO; cmds[1].x0 = x1; cmds[1].y0 = y1;
    alg_path_stroke_desc sd{};
    sd.struct_size = static_cast<uint32_t>(sizeof(alg_path_stroke_desc));
    sd.width = width;
    sd.cap   = ALG_CAP_ROUND;
    alg_canvas_stroke_path(c, cmds, 2, color, &sd);
}

void draw_arc_stroke(alg_canvas* c, float cx, float cy, float r, float start_deg, float sweep_deg,
                     alg_color color, float width, float glow_sigma = 0.f) {
    if (sweep_deg <= 0.1f || r <= 1.f) return;
    alg_path_cmd cmd{};
    cmd.op = ALG_PATH_ARC_TO;
    cmd.x0 = cx - r;
    cmd.y0 = cy - r;
    cmd.x1 = r * 2.f;
    cmd.y1 = r * 2.f;
    cmd.x2 = start_deg;
    cmd.y2 = sweep_deg;
    alg_path_stroke_desc sd{};
    sd.struct_size = static_cast<uint32_t>(sizeof(alg_path_stroke_desc));
    sd.width       = width;
    sd.cap         = ALG_CAP_ROUND;
    sd.join        = ALG_JOIN_ROUND;
    sd.glow_sigma  = glow_sigma;
    alg_canvas_stroke_path(c, &cmd, 1, color, &sd);
}

bool update_value_from_pointer(alg_widget self, GaugeState& st, float x, float y) {
    const alg_rect b = alg_widget_get_bounds(self);
    const float cx = b.w * 0.5f;
    const float cy = b.h * 0.54f;
    float deg = std::atan2(y - cy, x - cx) * (180.f / kPi);
    if (deg < 0.f) deg += 360.f;
    float rel = deg - 150.f;
    if (rel < -60.f) rel += 360.f;
    const float ratio = std::clamp(rel / 240.f, 0.f, 1.f);
    const double next = std::round(st.min_val + double(ratio) * (st.max_val - st.min_val));
    if (std::abs(next - st.value) < 1e-6) return false;
    st.value = next;
    alg_widget_invalidate(self);
    if (st.change_slot) {
        alg_event_value reading{};
        reading.kind = ALG_EVENT_DOUBLE;
        reading.f64 = next;
        alg_widget_reflect_fire_event_ex(self, st.change_slot, &reading, 1, nullptr);
    }
    return true;
}

int32_t ALG_CALL gauge_proc(alg_widget self, int32_t event, const alg_widget_event_info* e, void*) {
    auto* slot = static_cast<GaugeSlot*>(alg_widget_user_data(self));
    if (!slot) return 0;
    if (event == ALG_WE_INIT) {
        slot->ptr = new GaugeState();
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        delete slot->ptr;
        slot->ptr = nullptr;
        return 1;
    }
    GaugeState* st = slot->ptr;
    if (!st || !e) return 0;

    if (event == ALG_WE_POINTER_DOWN && (e->buttons & ALG_MOUSE_BUTTON_LEFT)) {
        st->dragging = true;
        update_value_from_pointer(self, *st, e->x, e->y);
        return 1;
    }
    if (event == ALG_WE_POINTER_MOVE && st->dragging) {
        update_value_from_pointer(self, *st, e->x, e->y);
        return 1;
    }
    if (event == ALG_WE_POINTER_UP && st->dragging) {
        st->dragging = false;
        return 1;
    }
    if (event != ALG_WE_PAINT || !e->canvas) return 0;

    alg_canvas* c = e->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const float side = std::min(b.w, b.h);
    const float cx = b.x + b.w * 0.5f;
    const float cy = b.y + b.h * 0.54f;
    const float radius = std::max(16.f, side * 0.38f);
    const float stroke_w = std::clamp(radius * 0.17f, 4.f, 11.f);

    // 卡片底板与柔和描边
    const alg_rect card{b.x + 2.f, b.y + 2.f, std::max(0.f, b.w - 4.f), std::max(0.f, b.h - 4.f)};
    alg_canvas_fill_round_rect(c, &card, 12.f, alg_color{255, 255, 255, 240});
    alg_canvas_stroke_round_rect(c, &card, 12.f, alg_color{203, 213, 225, 210}, 1.f);

    // 240° 背景轨道弧（150° → 390°）
    draw_arc_stroke(c, cx, cy, radius, 150.f, 240.f, st->track, stroke_w);

    // 带柔和外辉光的进度弧
    const double span = std::max(1e-6, st->max_val - st->min_val);
    const float ratio = static_cast<float>(std::clamp((st->value - st->min_val) / span, 0.0, 1.0));
    draw_arc_stroke(c, cx, cy, radius, 150.f, 240.f * ratio, st->accent, stroke_w, 3.0f);

    // 11 条径向刻度线
    for (int i = 0; i <= 10; ++i) {
        const float rad = (150.f + 24.f * float(i)) * (kPi / 180.f);
        const float r_in = radius - stroke_w * 0.72f - (i % 5 == 0 ? 6.f : 3.5f);
        const float r_out = radius - stroke_w * 0.65f;
        draw_line_stroke(c,
            cx + std::cos(rad) * r_in, cy + std::sin(rad) * r_in,
            cx + std::cos(rad) * r_out, cy + std::sin(rad) * r_out,
            alg_color{148, 163, 184, 215}, i % 5 == 0 ? 1.8f : 1.0f);
    }

    // 指针与中心轴帽
    const float needle_rad = (150.f + 240.f * ratio) * (kPi / 180.f);
    const float needle_len = radius * 0.66f;
    draw_line_stroke(c, cx, cy,
        cx + std::cos(needle_rad) * needle_len, cy + std::sin(needle_rad) * needle_len,
        alg_color{30, 41, 59, 255}, 2.4f);
    const alg_rect hub{cx - 4.5f, cy - 4.5f, 9.f, 9.f};
    alg_canvas_fill_round_rect(c, &hub, 4.5f, st->accent);

    // 中心数值与底部标题
    const std::string val_txt = fmt_num(std::round(st->value * 10.0) / 10.0) + st->unit;
    const alg_rect val_rect{b.x + 8.f, cy + radius * 0.22f, std::max(0.f, b.w - 16.f), 20.f};
    alg_canvas_draw_text(c, self, val_txt.c_str(), &val_rect,
                         alg_color{15, 23, 42, 255}, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    if (!st->title.empty()) {
        const alg_rect title_rect{b.x + 8.f, b.y + b.h - 22.f, std::max(0.f, b.w - 16.f), 18.f};
        alg_canvas_draw_text(c, self, st->title.c_str(), &title_rect,
                             alg_color{100, 116, 139, 255}, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }
    return 1;
}

int32_t ALG_CALL gauge_set_prop(alg_widget w, const char* key, const char* val, void*) {
    GaugeState* st = get_state(w);
    if (!st || !key) return 0;
    const std::string_view k(key);
    const std::string_view v(val ? val : "");
    if (k == "value")  { st->value   = std::strtod(v.data(), nullptr); alg_widget_invalidate(w); return 1; }
    if (k == "min")    { st->min_val = std::strtod(v.data(), nullptr); alg_widget_invalidate(w); return 1; }
    if (k == "max")    { st->max_val = std::strtod(v.data(), nullptr); alg_widget_invalidate(w); return 1; }
    if (k == "text")   { st->title   = std::string(v); alg_widget_invalidate(w); return 1; }
    if (k == "unit")   { st->unit    = std::string(v); alg_widget_invalidate(w); return 1; }
    if (k == "accent") {
        alg_color c{};
        if (algui_color_parse(v.data(), &c)) { st->accent = c; alg_widget_invalidate(w); }
        return 1;
    }
    if (k == "track") {
        alg_color c{};
        if (algui_color_parse(v.data(), &c)) { st->track = c; alg_widget_invalidate(w); }
        return 1;
    }
    return 0;
}

int32_t ALG_CALL gauge_get_prop(alg_widget w, const char* key, char* buf, int32_t cap, void*) {
    GaugeState* st = get_state(w);
    if (!st || !key) return -1;
    const std::string_view k(key);
    if (k == "value")  return copy_str(fmt_num(st->value), buf, cap);
    if (k == "min")    return copy_str(fmt_num(st->min_val), buf, cap);
    if (k == "max")    return copy_str(fmt_num(st->max_val), buf, cap);
    if (k == "text")   return copy_str(st->title, buf, cap);
    if (k == "unit")   return copy_str(st->unit, buf, cap);
    if (k == "accent") return copy_str(fmt_hex(st->accent), buf, cap);
    if (k == "track")  return copy_str(fmt_hex(st->track), buf, cap);
    return -1;
}

int32_t ALG_CALL gauge_bind_event(alg_widget w, const char* ev, void* slot, void*) {
    GaugeState* st = get_state(w);
    if (!st || !ev) return 0;
    if (std::strcmp(ev, "change") == 0) {
        st->change_slot = slot;
        return 1;
    }
    return 0;
}

constexpr uint32_t kDesign = ALG_PROP_FLAG_DESIGN_ONLY;
constexpr uint32_t kStyle  = ALG_PROP_FLAG_STYLE;
constexpr uint32_t kGroup  = ALG_PROP_FLAG_GROUP_START;

constexpr alg_prop_meta P(const char* key, const char* label, const char* explain,
                          int32_t kind, uint32_t flags = 0, const char* def = "") {
    return {static_cast<uint32_t>(sizeof(alg_prop_meta)), key, label, explain, kind, flags, def, nullptr};
}

constexpr alg_prop_meta kGaugeProps[] = {
    P("name",         "名称",   "唯一组件名",                ALG_PROP_TEXT,   kDesign),
    P("text",         "标题",   "仪表盘底部说明文字",         ALG_PROP_TEXT,   0,       "CPU 负载"),
    P("value",        "当前值", "指针当前数值",               ALG_PROP_DOUBLE, 0,       "72"),
    P("min",          "最小值", "量程下限",                   ALG_PROP_DOUBLE, 0,       "0"),
    P("max",          "最大值", "量程上限",                   ALG_PROP_DOUBLE, 0,       "100"),
    P("unit",         "单位",   "数值后缀单位（如 %、km/h）",  ALG_PROP_TEXT,   0,       "%"),
    P("accent",       "强调色", "弧线与指针中心色",           ALG_PROP_COLOR,  kGroup,  "#2563EB"),
    P("track",        "轨道色", "背景弧线轨道色",             ALG_PROP_COLOR,  0,       "#E2E8F0"),
    P("class",        "样式类", "CSS 类名",                  ALG_PROP_TEXT,   kDesign),
    P("visible",      "可视",   "是否可见",                  ALG_PROP_BOOL,   0,       "1"),
    P("style.margin", "外边距", "外边距（像素）",             ALG_PROP_TEXT,   kStyle),
};

constexpr alg_event_meta kGaugeEvents[] = {
    {static_cast<uint32_t>(sizeof(alg_event_meta)), "change", "数值被改变", "拖动指针改变仪表盘读数时触发"},
};

int32_t register_gauge_widget(alg_engine engine) {
    const alg_widget_class cls{
        static_cast<uint32_t>(sizeof(alg_widget_class)),
        kGaugeClassName,
        static_cast<uint32_t>(sizeof(GaugeSlot)),
        ALG_WCF_INTERACTIVE,
        ALG_CURSOR_HAND,
        &gauge_proc,
        nullptr
    };
    alg_widget_class_meta existing{};
    if (alg_widget_meta_find(engine, kGaugeShortName, &existing) ||
        !alg_widget_class_register(engine, &cls)) return 0;

    const alg_widget_class_meta meta{
        static_cast<uint32_t>(sizeof(alg_widget_class_meta)),
        kGaugeClassName,
        kGaugeShortName,
        "仪表盘",
        "图表",
        "第三方自绘跨平台圆形仪表盘（共享宿主 AlGUI 画布，零符号重定义）",
        168.f,
        156.f,
        ALG_CLASS_META_DESIGNABLE,
        kGaugeProps,
        static_cast<int32_t>(sizeof(kGaugeProps) / sizeof(kGaugeProps[0])),
        kGaugeEvents,
        static_cast<int32_t>(sizeof(kGaugeEvents) / sizeof(kGaugeEvents[0])),
        &gauge_set_prop,
        &gauge_get_prop,
        &gauge_bind_event,
        nullptr
    };
    constexpr alg_event_arg_meta reading{"当前读数", ALG_EVENT_DOUBLE};
    const alg_event_signature change{sizeof(alg_event_signature), &reading, 1, ALG_EVENT_VOID};
    return alg_widget_meta_register(engine, &meta) &&
           alg_widget_meta_register_event_signature(engine, kGaugeClassName, "change", &change);
}

#ifndef __E_STATIC_LIB
constexpr abi::OsFlag kPlatforms = abi::OsFlag::Windows | abi::OsFlag::Linux;
constexpr auto kPropOs = abi::prop_os(kPlatforms);
constexpr auto kEvOs   = abi::EventState::Version2 | abi::event_os(kPlatforms);

constexpr abi::unit_property kEdkGaugeProps[] = {
    {"名称",   "name",         "唯一组件名",                abi::PropertyKind::Text,      kPropOs,                                   nullptr},
    {"标题",   "text",         "仪表盘底部说明文字",         abi::PropertyKind::Text,      kPropOs,                                   nullptr},
    {"当前值", "value",        "指针当前数值",               abi::PropertyKind::Double,    kPropOs,                                   nullptr},
    {"最小值", "min",          "量程下限",                   abi::PropertyKind::Double,    kPropOs,                                   nullptr},
    {"最大值", "max",          "量程上限",                   abi::PropertyKind::Double,    kPropOs,                                   nullptr},
    {"单位",   "unit",         "数值后缀单位（如 %、km/h）",  abi::PropertyKind::Text,      kPropOs,                                   nullptr},
    {"强调色", "accent",       "弧线与指针中心色",           abi::PropertyKind::ColorBack, kPropOs | abi::PropertyState::GroupLine,   nullptr},
    {"轨道色", "track",        "背景弧线轨道色",             abi::PropertyKind::ColorBack, kPropOs,                                   nullptr},
    {"样式类", "class",        "CSS 类名",                  abi::PropertyKind::Text,      kPropOs,                                   nullptr},
    {"可视",   "visible",      "是否可见",                  abi::PropertyKind::Bool,      kPropOs,                                   nullptr},
    {"外边距", "style.margin", "外边距（像素）",             abi::PropertyKind::Text,      kPropOs,                                   nullptr},
};

constexpr abi::event_arg_info2 kReading{"当前读数", "", abi::EventArgState::None, abi::sdt_double};
constexpr abi::event_info2 kEdkGaugeEvents[] = {
    {"数值被改变", "[event:change] 拖动指针改变仪表盘读数时触发", kEvOs, 1, &kReading, abi::sdt_null},
};

abi::lib_data_type_info kEdkGaugeTypes[] = {{
    .m_szName         = "仪表盘",
    .m_szEgName       = "gauge",
    .m_szExplain      = "第三方自绘跨平台圆形仪表盘（演示零符号重定义与宿主画布共享）",
    .m_dwState        = abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit |
                        static_cast<abi::DataTypeState>(abi::dt_os(kPlatforms)),
    .m_nEventCount    = 1,
    .m_pEventBegin    = const_cast<abi::event_info2*>(kEdkGaugeEvents),
    .m_nPropertyCount = static_cast<int32_t>(sizeof(kEdkGaugeProps) / sizeof(kEdkGaugeProps[0])),
    .m_pPropertyBegin = const_cast<abi::unit_property*>(kEdkGaugeProps),
}};
#endif

} // namespace

extern "C" abi::notify_ret_t EDK_WINAPI algui_gauge_notify(
    abi::NotifyLib message, abi::notify_param_t p1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(p1));
        return abi::nr_ok;
    case abi::NotifyLib::RegisterUniversalWidgets: {
        const auto* ctx = reinterpret_cast<const alg_plugin_host_ctx*>(p1);
        const alg_engine eng = alg_plugin_bind_host_min(ctx, ALG_HOST_API_SIZE_THROUGH(alg_widget_reflect_fire_event_ex));
        return eng && register_gauge_widget(eng) ? 1 : abi::nr_err;
    }
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("algui_gauge_notify");
#endif
    default:
        return abi::nr_err;
    }
}

#ifndef __E_STATIC_LIB
#if defined(_MSC_VER) && defined(_M_IX86)
#pragma comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0")
extern "C" abi::lib_info* EDK_WINAPI GetNewInf() {
#else
extern "C" EDK_EXPORT abi::lib_info* EDK_WINAPI GetNewInf() {
#endif
    static abi::lib_info info{
        .m_dwLibFormatVer        = abi::lib_format_ver,
        .m_szGuid                = kGaugeGuid,
        .m_nMajorVersion         = 1,
        .m_nMinorVersion         = 0,
        .m_nRqSysMajorVer        = 6,
        .m_nRqSysKrnlLibMajorVer = 1,
        .m_szName                = "AlGUI 仪表盘扩展库",
        .m_nLanguage             = abi::lang::utf8,
        .m_szExplain             = "第三方跨平台自绘全平台组件示例（零符号重定义，共享宿主 AlGUI 渲染引擎）",
        .m_dwState               = static_cast<abi::LibState>(abi::lib_os(kPlatforms)),
        .m_nDataTypeCount        = 1,
        .m_pDataType             = kEdkGaugeTypes,
        .m_nCategoryCount        = 1,
        .m_szzCategory           = "扩展图表\0",
        .m_pfnNotify             = &algui_gauge_notify,
    };
    return &info;
}
#endif
