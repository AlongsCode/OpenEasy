#pragma once

#include <edk.hpp>
#include <algui/algui.h>
#include <algui/algui_decl.h>
#include <algui/algui_extras.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace algui_lib::detail {

namespace abi = edk::abi;
using Value = abi::mdata_inf;
using Handler = void (EDK_WINAPI*)();
using EventAdapter = void (EDK_CDECL*)(int32_t, const abi::event_arg_value*, Value*);
using Events = std::unordered_map<std::string, Handler>;

struct Session;
struct SubWindowCore;
struct PageHost;
struct PageInstance;
struct CanvasRuntime;

struct EventSlot {
    Session* session = nullptr;
    Handler handler = nullptr;
    EventAdapter adapter = nullptr;
    alg_widget page_host = 0;
};

struct PendingWidgetEvent {
    std::string widget_id;
    std::string event_key;
    EventSlot callback;
};

using WidgetSlots = std::map<std::pair<alg_widget, std::string>, EventSlot>;

struct PageHostConfig {
    std::string name, key, initial;
    int transition = 1, duration = 250;
    bool cache = true, automatic = true, swipe = false;
};
using PageConfigs = std::vector<PageHostConfig>;

struct DesignedWindow {
    std::string layout, css;
    std::vector<PendingWidgetEvent> events;
    std::shared_ptr<SubWindowCore> instance;
    bool page = false;
    alg_rect design_bounds{};
    PageConfigs hosts;
};
using DesignedWindows = std::map<std::string, DesignedWindow>;

struct Session {
    alg_engine engine = 0;
    alg_window window = 0;
    alg_decl_doc* document = nullptr;
    bool timer_host_registered = false;
    bool quit_requested = false;
    bool main_closed = false;
    std::shared_ptr<CanvasRuntime> canvas_rt;
    Events events;
    WidgetSlots widget_event_slots;
    DesignedWindows designs;
    std::map<alg_widget, std::shared_ptr<PageHost>> page_hosts;
    std::map<alg_window, alg_widget> last_page_host;
    alg_widget event_host = 0;
    alg_window event_window = 0;
    std::map<alg_window, std::shared_ptr<SubWindowCore>> children;
    EventAdapter close_request = nullptr;

    ~Session();
};

// A handler may enter another modal loop. Restore the calling window on unwind.
struct EventScope {
    Session& session;
    alg_window window;
    alg_widget host;
    EventScope(Session& s, alg_window owner, alg_widget container = 0)
        : session(s), window(s.event_window), host(s.event_host) {
        s.event_window = owner;
        s.event_host = container;
    }
    ~EventScope() {
        session.event_window = window;
        session.event_host = host;
    }
};

// 跨编译单元共享的线程局部会话状态与核心辅助（定义于 library.cpp）
extern thread_local Session* current;
DesignedWindows& pending_designs();

void ALG_CALL dispatch(alg_widget, const char* action, const char*, void* data);
bool bind_widget_slot(Session& session, WidgetSlots& slots, alg_widget w,
                      const std::string& event_name, EventSlot slot);
std::string value_to_prop_text(const Value& v);
bool value_to_bool(const Value& v);
std::string read_prop_string(alg_widget w, const char* key);

// ----------------------------------------------------------------------------
// 通用 EDK 参数解码与复合对象句柄提取辅助
// ----------------------------------------------------------------------------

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
// 共享 EDK 元数据辅助（静态库构建省略）
// ----------------------------------------------------------------------------

#ifndef __E_STATIC_LIB
inline constexpr auto platforms = abi::os_win | abi::os_linux | abi::os_android;
inline constexpr auto os = static_cast<abi::OsFlag>(platforms);

inline constexpr auto kOpt = abi::ArgState::DefaultValueEmpty;
inline constexpr auto kObjCtor = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct;
inline constexpr auto kObjCopy = abi::CommandState::Hidden | abi::CommandState::ObjectCopy;
inline constexpr auto kObjFree = abi::CommandState::Hidden | abi::CommandState::ObjectFree;

constexpr abi::arg_info arg(const char* name, abi::data_type_t t = abi::sdt_text,
                            const char* explain = "", abi::ArgState st = abi::ArgState::None) {
    return {.m_szName = name, .m_szExplain = explain, .m_dtType = t, .m_dwState = st};
}

constexpr abi::cmd_info command(const char* name, const char* symbol, const char* help,
                                abi::data_type_t ret, int count, const abi::arg_info* args,
                                abi::CommandState extra_state = abi::CommandState::None) {
    return {.m_szName = name, .m_szEgName = symbol, .m_szExplain = help,
        .m_shtCategory = 1, .m_wState = abi::cmd_os(os) | extra_state, .m_dtRetValType = ret,
        .m_shtUserLevel = abi::level::simple, .m_nArgCount = count, .m_pBeginArgInfo = args};
}

constexpr abi::cmd_info member_cmd(const char* name, const char* symbol, const char* help,
                                   abi::data_type_t ret, int count, const abi::arg_info* args,
                                   abi::CommandState extra_state = abi::CommandState::None) {
    return {.m_szName = name, .m_szEgName = symbol, .m_szExplain = help,
        .m_shtCategory = -1, .m_wState = abi::cmd_os(os) | extra_state, .m_dtRetValType = ret,
        .m_shtUserLevel = abi::level::simple, .m_nArgCount = count, .m_pBeginArgInfo = args};
}

inline constexpr abi::lib_data_type_element kOpaqueHandleField[]{
    {.m_dtType = abi::sdt_int_ptr, .m_pArySpec = nullptr, .m_szName = "句柄",
     .m_szEgName = "handle", .m_szExplain = "内部对象句柄",
     .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0}
};

inline constexpr abi::arg_info binding[]{arg("动作名"), arg("事件子程序", abi::sdt_sub_ptr)};
inline constexpr abi::arg_info text_args[]{arg("组件名称"), arg("标题")};
inline constexpr abi::arg_info set_prop_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("属性名", abi::sdt_text, "组件属性名、中文名或 style.<CSS属性名>"),
    arg("属性值", abi::sdt_all, "文本、整数、小数、逻辑或颜色值")
};
inline constexpr abi::arg_info get_prop_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("属性名", abi::sdt_text, "组件属性名、中文名或 style.<CSS属性名>")
};
inline constexpr abi::arg_info set_style_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("样式名", abi::sdt_text, "CSS / AlGUI 样式属性名（如 background-color、border-radius）"),
    arg("样式值", abi::sdt_all, "颜色文本(#RRGGBB)/颜色整数/数值/字符串，留空恢复默认继承")
};
inline constexpr abi::arg_info apply_css_args[]{arg("样式CSS", abi::sdt_text, "新的 CSS 样式表文本，支持运行时热换肤")};
inline constexpr abi::arg_info bind_event_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("事件名", abi::sdt_text, "规范事件键或中文事件名（如 被单击、状态被改变、页被切换）"),
    arg("事件子程序", abi::sdt_sub_ptr, "无参数、无返回值事件处理子程序")
};
inline constexpr abi::arg_info typed_event_args[]{
    arg("组件名称", abi::sdt_text, "主窗口使用空名称"),
    arg("事件名"),
    arg("事件子程序", abi::sdt_sub_ptr, "由编译器按组件事件签名适配的子程序地址")
};
inline constexpr abi::arg_info screenshot_args[]{
    arg("保存路径", abi::sdt_text, "输出 PNG 文件路径（UTF-8）"),
    arg("宽度", abi::sdt_int, "离屏渲染宽度（<=0 取当前窗口宽）", kOpt),
    arg("高度", abi::sdt_int, "离屏渲染高度（<=0 取当前窗口高）", kOpt),
};
#endif

} // namespace algui_lib::detail
