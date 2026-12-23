// AlGUI 跨平台界面支持库（零重复元数据，完全由 AlGUI 反射注册表自动驱动）
#include <edk.hpp>
#include <edk/universal_event.hpp>
#include <algui/algui.h>
#include <algui/algui_decl.h>
#include <algui/algui_extras.h>
#include <algui/algui_host_api.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <yyjson.h>
#ifdef __ANDROID__
#include "scene.h"
#endif

namespace abi = edk::abi;
namespace {
using Value = abi::mdata_inf;
using Handler = void (EDK_WINAPI*)();
using EventAdapter = void (EDK_CDECL*)(int32_t, const abi::event_arg_value*, Value*);
using Events = std::unordered_map<std::string, Handler>;

struct EventSlot {
    struct Session* session = nullptr;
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
struct SubWindowCore;
struct PageHost;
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
struct CanvasRuntime;
std::shared_ptr<CanvasRuntime> acquire_canvas_rt();
void init_canvas_runtime(struct Session& session, const char* layout_json);
void shutdown_canvas_runtime(const std::shared_ptr<CanvasRuntime>& rt);
bool bind_paint_box_paint_event(CanvasRuntime& rt, const std::string& id, Handler handler);
bool dispatch_ui_text_set(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id, const std::string& text);
bool dispatch_ui_prop_set(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id, const std::string& key, const std::string& val);
void dispatch_ui_quit(const std::shared_ptr<CanvasRuntime>& rt);
std::string dispatch_ui_text_get(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id);
std::string dispatch_ui_prop_get(const std::shared_ptr<CanvasRuntime>& rt, const std::string& id, const std::string& key);
void reset_desktop_ext_runtime();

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
    ~EventScope() { session.event_window = window; session.event_host = host; }
};

struct PageInstance;
bool read_page_configs(yyjson_val* node, bool page, PageConfigs& configs);
bool install_pages(Session&, alg_window, alg_decl_doc*, const char* name, const PageConfigs& configs,
                   PageHost* parent = nullptr, PageInstance* page = nullptr);
void remember_event_host(Session&, alg_widget host);
void release_pages(Session&, alg_window window = 0);
bool allow_page_close(Session&, alg_window);
alg_widget page_widget(Session&, std::string_view name, const char* key);
void release_children(Session& session);
void ALG_CALL design_main_closed(alg_window window, void* user);
alg_widget session_widget(Session* session, const char* id);
thread_local DesignedWindows pending_designs;
thread_local Events pending;
thread_local std::vector<PendingWidgetEvent> pending_widget_events;
thread_local Session* current = nullptr;
#ifdef __ANDROID__
thread_local alg_mobile_scene* creating = nullptr;
bool attach_android_scene(alg_mobile_scene& scene, Session& session);
#endif

// ============================================================================
// UI 线程定时器派发宿主桥接（对接 EDK NotifySys::NasRegisterUiTimerHost = 1052）
// ============================================================================

std::mutex g_ui_timer_mutex;
alg_engine g_ui_timer_engine = 0;

struct UiTimerWrap {
    abi::pfn_ui_timer_callback_t exec = nullptr;
    abi::pfn_ui_timer_callback_t release = nullptr;
    void* ctx = nullptr;
};

void ALG_CALL ui_timer_wrap_exec(void* raw) {
    auto* w = static_cast<UiTimerWrap*>(raw);
    if (w && w->exec) w->exec(w->ctx);
}

void ALG_CALL ui_timer_wrap_release(void* raw) {
    auto* w = static_cast<UiTimerWrap*>(raw);
    if (!w) return;
    if (w->release) w->release(w->ctx);
    delete w;
}

abi::bool_t EDK_CDECL ui_timer_host_post_ex(abi::pfn_ui_timer_callback_t exec,
                                            abi::pfn_ui_timer_callback_t release,
                                            void* ctx) {
    if (!exec) return 0;
    std::lock_guard<std::mutex> lock(g_ui_timer_mutex);
    if (!g_ui_timer_engine) return 0;
    auto* wrap = new (std::nothrow) UiTimerWrap{exec, release, ctx};
    if (!wrap) return 0;
    if (!alg_engine_post_ex(g_ui_timer_engine, &ui_timer_wrap_exec, wrap, &ui_timer_wrap_release)) {
        delete wrap;
        return 0;
    }
    return 1;
}

abi::bool_t EDK_CDECL ui_timer_host_is_ui_thread() {
    return current != nullptr ? 1 : 0;
}

const abi::ui_timer_host_vtable kUiTimerHostVTable{
    abi::kUiTimerHostAbiVersion,
    static_cast<std::uint32_t>(sizeof(abi::ui_timer_host_vtable)),
    &ui_timer_host_post_ex,
    &ui_timer_host_is_ui_thread,
};

void register_ui_timer_host(Session& session) {
    if (session.timer_host_registered || !session.engine) return;
    {
        std::lock_guard<std::mutex> lock(g_ui_timer_mutex);
        g_ui_timer_engine = session.engine;
    }
    session.timer_host_registered = true;
    (void)edk::host::notify(abi::NotifySys::NasRegisterUiTimerHost, abi::NotifyPtr(&kUiTimerHostVTable), 0);
}

void unregister_ui_timer_host(Session& session) {
    if (!session.timer_host_registered) return;
    session.timer_host_registered = false;
    (void)edk::host::notify(abi::NotifySys::NasRegisterUiTimerHost, 0, 0);
    std::lock_guard<std::mutex> lock(g_ui_timer_mutex);
    if (g_ui_timer_engine == session.engine) g_ui_timer_engine = 0;
}

Session::~Session() {
    release_pages(*this);
    release_children(*this);
    reset_desktop_ext_runtime();
    shutdown_canvas_runtime(canvas_rt);
    canvas_rt.reset();
    unregister_ui_timer_host(*this);
    if (document) alg_decl_destroy(document);
    if (engine) alg_engine_destroy(engine);
}

void ALG_CALL dispatch(alg_widget, const char* action, const char*, void* data) {
    auto* session = static_cast<Session*>(data);
    if (!action || !session || session != current) return;
    auto it = session->events.find(action);
    if (it != session->events.end() && it->second) it->second();
}

void ALG_CALL reflect_event_thunk(alg_widget widget, const char*, void* data) {
    auto* slot = static_cast<EventSlot*>(data);
    if (current && slot && slot->session == current && slot->handler) {
        EventScope scope(*current, alg_widget_window(widget), slot->page_host);
        remember_event_host(*current, slot->page_host);
        slot->handler();
    }
}

abi::data_type_t event_type(int32_t kind) {
    switch (kind) {
    case ALG_EVENT_INT: return abi::sdt_int;
    case ALG_EVENT_DOUBLE: return abi::sdt_double;
    case ALG_EVENT_TEXT: return abi::sdt_text;
    case ALG_EVENT_BOOL: return abi::sdt_bool;
    default: return abi::sdt_null;
    }
}

int32_t ALG_CALL reflect_event_adapter(alg_widget widget, const char*, const alg_event_value* args, int32_t count,
                                       alg_event_value* result, void* data) {
    const auto* slot = static_cast<EventSlot*>(data);
    if (!current || !slot || slot->session != current || !slot->adapter || (count && !args) ||
        static_cast<size_t>(count) > abi::kMaxEvent2ArgCount) return 0;
    EventScope scope(*current, alg_widget_window(widget), slot->page_host);
    remember_event_host(*current, slot->page_host);
    abi::event_arg_value values[abi::kMaxEvent2ArgCount]{};
    for (int32_t i = 0; i < count; ++i) {
        auto& v = values[i].m_inf;
        v.m_dtDataType = event_type(args[i].kind);
        switch (args[i].kind) {
        case ALG_EVENT_INT: v.m_int = args[i].i32; break;
        case ALG_EVENT_BOOL: v.m_bool = args[i].i32 != 0; break;
        case ALG_EVENT_DOUBLE: v.m_double = args[i].f64; break;
        // The LLVM event adapter copies borrowed text before entering user code.
        case ALG_EVENT_TEXT: v.m_pText = const_cast<char*>(args[i].text_utf8 ? args[i].text_utf8 : ""); break;
        default: return 0;
        }
    }
    Value ret{};
    slot->adapter(count, values, &ret);
    if (!result) return ret.m_dtDataType == abi::sdt_null;
    if (ret.m_dtDataType != event_type(result->kind)) return 0;
    switch (result->kind) {
    case ALG_EVENT_INT: result->i32 = ret.m_int; break;
    case ALG_EVENT_BOOL: result->i32 = ret.m_bool != 0; break;
    case ALG_EVENT_DOUBLE: result->f64 = ret.m_double; break;
    default: return 0;
    }
    return 1;
}

int32_t ALG_CALL confirm_close(alg_window, void* user) {
    auto* session = static_cast<Session*>(user);
    if (!session || current != session) return 1;
    EventScope scope(*session, session->window);
    if (!allow_page_close(*session, session->window)) return 0;
    if (!session->close_request) return 1;
    Value ret{};
    session->close_request(0, nullptr, &ret);
    return ret.m_dtDataType != abi::sdt_bool || ret.m_bool != 0;
}

bool bind_widget_slot(Session& session, WidgetSlots& slots, alg_widget w, const std::string& event_name, EventSlot slot) {
    auto [it, inserted] = slots.try_emplace(std::make_pair(w, event_name));
    slot.session = &session;
    const auto prev = it->second;
    it->second = slot;
    const bool ok = slot.adapter
        ? alg_widget_bind_event_ex(w, event_name.c_str(), reflect_event_adapter, &it->second)
        : alg_widget_bind_event(w, event_name.c_str(), reflect_event_thunk, &it->second);
    if (!ok) {
        if (inserted) slots.erase(it);
        else it->second = prev;
    }
    return ok;
}

bool attach_widget_event(Session& session, const std::string& id, const std::string& event_name, EventSlot slot) {
    if (id.empty() && event_name == "close-request" && slot.adapter) {
        session.close_request = slot.adapter;
        alg_window_on_close_request(session.window, confirm_close, &session);
        return true;
    }
    if (!session.document || id.empty() || event_name.empty()) return false;
    if (slot.handler && (event_name == "paint" || event_name == "被重绘") && session.canvas_rt) {
        if (bind_paint_box_paint_event(*session.canvas_rt, id, slot.handler)) return true;
    }
    const alg_widget w = alg_decl_find(session.document, id.c_str());
    if (!w) return false;
    return bind_widget_slot(session, session.widget_event_slots, w, event_name, slot);
}

std::string value_to_prop_text(const Value& v) {
    switch (v.m_dtDataType) {
    case abi::sdt_text:   return v.m_pText ? std::string(v.m_pText) : std::string{};
    case abi::sdt_bool:   return v.m_bool ? "1" : "0";
    case abi::sdt_byte:   return std::to_string(static_cast<unsigned>(v.m_byte));
    case abi::sdt_short:  return std::to_string(v.m_short);
    case abi::sdt_uint16: return std::to_string(v.m_uint16);
    case abi::sdt_int:    return std::to_string(v.m_int);
    case abi::sdt_uint32: return std::to_string(v.m_uint);
    case abi::sdt_int64:  return std::to_string(v.m_int64);
    case abi::sdt_uint64: return std::to_string(v.m_uint64);
    case abi::sdt_float: {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.7g", static_cast<double>(v.m_float));
        return buf;
    }
    case abi::sdt_double: {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.12g", v.m_double);
        return buf;
    }
    default: return {};
    }
}

bool value_to_bool(const Value& v) {
    switch (v.m_dtDataType) {
    case abi::sdt_bool:   return v.m_bool != 0;
    case abi::sdt_byte:   return v.m_byte != 0;
    case abi::sdt_short:  return v.m_short != 0;
    case abi::sdt_uint16: return v.m_uint16 != 0;
    case abi::sdt_int:    return v.m_int != 0;
    case abi::sdt_uint32: return v.m_uint != 0;
    case abi::sdt_int64:  return v.m_int64 != 0;
    case abi::sdt_uint64: return v.m_uint64 != 0;
    case abi::sdt_float:  return v.m_float != 0.0f;
    case abi::sdt_double: return v.m_double != 0.0;
    case abi::sdt_text: {
        if (!v.m_pText) return false;
        const std::string_view s(v.m_pText);
        return s == "1" || s == "true" || s == "TRUE" || s == "真";
    }
    default: return false;
    }
}

std::string read_prop_string(alg_widget w, const char* key) {
    if (!w || !key || !*key) return {};
    char buf[512];
    const int32_t need = alg_widget_get_prop(w, key, buf, static_cast<int32_t>(sizeof(buf)));
    if (need < 0) return {};
    if (need < static_cast<int32_t>(sizeof(buf))) return std::string(buf, static_cast<size_t>(need));
    std::string big(static_cast<size_t>(need) + 1, '\0');
    alg_widget_get_prop(w, key, big.data(), need + 1);
    big.resize(static_cast<size_t>(need));
    return big;
}

int run_ui(const char* layout, const char* css) {
    if (current) return -1;
    Session session;
#ifdef __ANDROID__
    if (!creating) return -1;
    constexpr auto flags = ALG_WINDOW_FRAMELESS | ALG_WINDOW_TOUCH_INPUT;
#else
    constexpr auto flags = ALG_WINDOW_RESIZABLE;
#endif
    session.events.swap(pending);
    session.designs.swap(pending_designs);
    std::vector<PendingWidgetEvent> widget_events;
    widget_events.swap(pending_widget_events);
    if (!layout || !*layout) return -2;
    const alg_engine_desc desc{sizeof(alg_engine_desc), nullptr, 15};
    session.engine = alg_engine_create(&desc);
    if (!session.engine || algui_extras_register(session.engine) != ALGUI_EXTRAS_CLASS_COUNT) return -3;
    const alg_plugin_host_ctx host_ctx{
        static_cast<uint32_t>(sizeof(alg_plugin_host_ctx)),
        ALG_HOST_API_VERSION,
        session.engine,
        alg_host_api_get()
    };
    (void)edk::host::notify(abi::NotifySys::NasBroadcastUniversalWidgets, abi::NotifyPtr(&host_ctx), 0);
    alg_window_desc window{sizeof(alg_window_desc), "AlGUI", 400, 280, flags, 0};
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
        yyjson_read(layout, std::strlen(layout), 0), yyjson_doc_free);
    auto* root = parsed ? yyjson_doc_get_root(parsed.get()) : nullptr;
    auto* node = yyjson_obj_get(root, "window");
    auto size = [&](const char* key, int fallback) {
        const auto n = yyjson_get_sint(yyjson_obj_get(node, key));
        return n > 0 ? static_cast<int>(std::clamp<int64_t>(n, 80, 8192)) : fallback;
    };
    const auto* title = yyjson_get_str(yyjson_obj_get(node, "title"));
    if (title && *title) window.title_utf8 = title;
    window.width = size("width", window.width);
    window.height = size("height", window.height);
    const auto win = session.window = alg_window_create(session.engine, &window);
    if (!win) return -4;
    alg_color win_bg{247, 249, 252, 255};
    if (auto* st = yyjson_obj_get(node, "style")) {
        if (const char* bg_s = yyjson_get_str(yyjson_obj_get(st, "background-color")); bg_s && *bg_s) {
            alg_color parsed_bg{};
            if (algui_color_parse(bg_s, &parsed_bg)) win_bg = parsed_bg;
        }
    }
    alg_window_set_background_color(win, win_bg);
    session.document = alg_decl_build(session.engine, alg_window_root(win), layout);
    if (!session.document || !alg_decl_ok(session.document)) return -5;
    if (css && *css && alg_decl_reapply_css(session.document, css) < 0) return -6;
    alg_decl_bind_commands(session.document, dispatch, &session);
    init_canvas_runtime(session, layout);
    for (auto& ev : widget_events) {
        const auto dot = ev.widget_id.find('.');
        if (dot != std::string::npos) {
            auto it = session.designs.find(ev.widget_id.substr(0, dot));
            if (it != session.designs.end()) {
                ev.widget_id.erase(0, dot + 1);
                it->second.events.push_back(std::move(ev));
                continue;
            }
        }
        if (!attach_widget_event(session, ev.widget_id, ev.event_key, ev.callback)) return -7;
    }
#ifdef __ANDROID__
    if (!attach_android_scene(*creating, session)) return -8;
#endif
    current = &session;
    session.event_window = win;
    alg_window_on_close(win, design_main_closed, &session);
    alg_window_on_close_request(win, confirm_close, &session);
    PageConfigs hosts;
    if (!read_page_configs(node, false, hosts) || !install_pages(session, win, session.document, "", hosts)) {
        current = nullptr;
        return -9;
    }
    alg_window_show(win);
    register_ui_timer_host(session);
    if (auto it = session.events.find("__window_ready__"); it != session.events.end() && it->second) {
        it->second();
    }
    const int result = session.quit_requested ? 0 : alg_run(session.engine);
    release_pages(session);
    reset_desktop_ext_runtime();
    shutdown_canvas_runtime(session.canvas_rt);
    unregister_ui_timer_host(session);
    current = nullptr;
    return result;
}

alg_widget find_widget(const Value* args) {
    if (!current || !args || !args[0].m_pText) return 0;
    return session_widget(current, args[0].m_pText);
}

bool resolve_meta_for_target(const char* name_or_id, alg_widget_class_meta& out) {
    if (!name_or_id || !*name_or_id) return false;
    if (current && current->engine) {
        if (current->document) {
            if (const alg_widget w = session_widget(current, name_or_id)) {
                if (const char* cls = alg_widget_class_name_of(w)) {
                    if (alg_widget_meta_find(current->engine, cls, &out)) return true;
                }
            }
        }
        if (alg_widget_meta_find(current->engine, name_or_id, &out)) return true;
    }
    return alg_widget_meta_builtin_find(name_or_id, &out) != 0;
}

// ============================================================================
// 支持库命令实现（全部透传到 AlGUI 统一反射 C ABI）
// ============================================================================

void bind_action(Value* out, int count, Value* args) {
    const bool valid = args && count == 2 && args[0].m_pText && *args[0].m_pText &&
                       args[1].m_dwSubCodeAdr && !current;
    if (valid) pending.insert_or_assign(args[0].m_pText, reinterpret_cast<Handler>(args[1].m_dwSubCodeAdr));
    if (out) out->m_bool = valid;
}

void run(Value* out, int count, Value* args) {
    const int code = run_ui(args && count > 0 ? args[0].m_pText : nullptr,
                            args && count > 1 ? args[1].m_pText : nullptr);
    if (out) out->m_int = code;
}

void set_text(Value* out, int count, Value* args) {
    bool ok = false;
    if (count == 2 && args && args[0].m_pText) {
        const char* txt = args[1].m_pText ? args[1].m_pText : "";
        if (current) {
            if (const auto widget = find_widget(args)) {
                alg_widget_set_text(widget, txt);
                alg_widget_invalidate(widget);
                ok = true;
            }
        } else if (auto rt = acquire_canvas_rt()) {
            ok = dispatch_ui_text_set(rt, args[0].m_pText, txt);
        }
    }
    if (out) out->m_bool = ok;
}

void get_text(Value* out, int count, Value* args) {
    if (!out) return;
    if (count == 1 && args && args[0].m_pText) {
        if (current) {
            const auto widget = find_widget(args);
            const auto text = widget ? alg_widget_get_text(widget) : nullptr;
            out->m_pText = text ? edk::host::clone_text(text) : nullptr;
            return;
        }
        if (auto rt = acquire_canvas_rt()) {
            const std::string text = dispatch_ui_text_get(rt, args[0].m_pText);
            out->m_pText = edk::host::clone_text(text);
            return;
        }
    }
    out->m_pText = nullptr;
}

void quit(Value*, int, Value*) {
    if (current) {
        current->quit_requested = true;
        alg_quit(current->engine);
    } else if (auto rt = acquire_canvas_rt()) {
        dispatch_ui_quit(rt);
    }
}

void set_prop(Value* out, int count, Value* args) {
    bool ok = false;
    if (count == 3 && args && args[0].m_pText && args[1].m_pText) {
        const std::string val = value_to_prop_text(args[2]);
        if (current) {
            if (const alg_widget w = find_widget(args)) {
                ok = alg_widget_set_prop(w, args[1].m_pText, val.c_str()) != 0;
            }
        } else if (auto rt = acquire_canvas_rt()) {
            ok = dispatch_ui_prop_set(rt, args[0].m_pText, args[1].m_pText, val);
        }
    }
    if (out) out->m_bool = ok;
}

void get_prop(Value* out, int count, Value* args) {
    if (!out) return;
    std::string val;
    if (count == 2 && args && args[0].m_pText && args[1].m_pText) {
        if (current) {
            if (const alg_widget w = find_widget(args)) val = read_prop_string(w, args[1].m_pText);
        } else if (auto rt = acquire_canvas_rt()) {
            val = dispatch_ui_prop_get(rt, args[0].m_pText, args[1].m_pText);
        }
    }
    out->m_pText = edk::host::clone_text(val);
}

void get_int_prop(Value* out, int count, Value* args) {
    int32_t val = 0;
    if (count == 2 && args && args[0].m_pText && args[1].m_pText) {
        std::string s;
        if (current) {
            if (const alg_widget w = find_widget(args)) s = read_prop_string(w, args[1].m_pText);
        } else if (auto rt = acquire_canvas_rt()) {
            s = dispatch_ui_prop_get(rt, args[0].m_pText, args[1].m_pText);
        }
        if (!s.empty()) {
            alg_color c{};
            if (s[0] == '#' && algui_color_parse(s.c_str(), &c)) {
                val = static_cast<int32_t>(uint32_t(c.r) | (uint32_t(c.g) << 8) | (uint32_t(c.b) << 16));
            } else {
                val = static_cast<int32_t>(std::llround(std::strtod(s.c_str(), nullptr)));
            }
        }
    }
    if (out) out->m_int = val;
}

void get_double_prop(Value* out, int count, Value* args) {
    double val = 0.0;
    if (count == 2 && args && args[0].m_pText && args[1].m_pText) {
        std::string s;
        if (current) {
            if (const alg_widget w = find_widget(args)) s = read_prop_string(w, args[1].m_pText);
        } else if (auto rt = acquire_canvas_rt()) {
            s = dispatch_ui_prop_get(rt, args[0].m_pText, args[1].m_pText);
        }
        if (!s.empty()) val = std::strtod(s.c_str(), nullptr);
    }
    if (out) out->m_double = val;
}

void get_bool_prop(Value* out, int count, Value* args) {
    bool val = false;
    if (count == 2 && args && args[0].m_pText && args[1].m_pText) {
        std::string s;
        if (current) {
            if (const alg_widget w = find_widget(args)) s = read_prop_string(w, args[1].m_pText);
        } else if (auto rt = acquire_canvas_rt()) {
            s = dispatch_ui_prop_get(rt, args[0].m_pText, args[1].m_pText);
        }
        val = (s == "1" || s == "true" || s == "TRUE" || s == "真");
    }
    if (out) out->m_bool = val;
}

void set_style(Value* out, int count, Value* args) {
    bool ok = false;
    if (count == 3 && args && args[0].m_pText && args[1].m_pText) {
        std::string key(args[1].m_pText);
        if (!key.starts_with("style.")) key = "style." + key;
        const std::string val = value_to_prop_text(args[2]);
        if (current) {
            if (const alg_widget w = find_widget(args)) {
                ok = alg_widget_set_prop(w, key.c_str(), val.c_str()) != 0;
            }
        } else if (auto rt = acquire_canvas_rt()) {
            ok = dispatch_ui_prop_set(rt, args[0].m_pText, key, val);
        }
    }
    if (out) out->m_bool = ok;
}

void apply_css(Value* out, int count, Value* args) {
    int32_t changed = -1;
    if (current && current->document && count == 1 && args && args[0].m_pText) {
        changed = alg_decl_reapply_css(current->document, args[0].m_pText);
    }
    if (out) out->m_int = changed;
}

void bind_widget_callback(Value* out, int count, Value* args, bool typed) {
    bool ok = false;
    if (count == 3 && args && args[0].m_pText &&
        args[1].m_pText && *args[1].m_pText && args[2].m_dwSubCodeAdr) {
        EventSlot slot{};
        if (typed) slot.adapter = reinterpret_cast<EventAdapter>(args[2].m_dwSubCodeAdr);
        else slot.handler = reinterpret_cast<Handler>(args[2].m_dwSubCodeAdr);
        const std::string_view event(args[1].m_pText);
        if (!*args[0].m_pText && (!typed || event != "close-request")) {
            if (out) out->m_bool = 0;
            return;
        }
        if (current) {
            ok = attach_widget_event(*current, args[0].m_pText, args[1].m_pText, slot);
        } else {
            pending_widget_events.push_back({args[0].m_pText, args[1].m_pText, slot});
            ok = true;
        }
    }
    if (out) out->m_bool = ok;
}

void bind_event(Value* out, int count, Value* args) { bind_widget_callback(out, count, args, false); }
void bind_typed_event(Value* out, int count, Value* args) { bind_widget_callback(out, count, args, true); }

void get_registered_widgets(Value* out, int count, Value* args) {
    if (!out) return;
    const bool english = (count >= 1 && args && args[0].m_dtDataType != abi::sdt_null) && value_to_bool(args[0]);
    std::vector<std::string> items;
    if (current && current->engine) {
        const int32_t n = alg_widget_meta_count(current->engine);
        items.reserve(static_cast<size_t>(std::max(0, n)));
        for (int32_t i = 0; i < n; ++i) {
            alg_widget_class_meta m{};
            if (alg_widget_meta_at(current->engine, i, &m)) {
                const char* s = english ? m.short_name_utf8 : m.display_name_utf8;
                if (s && *s) items.emplace_back(s);
            }
        }
    } else {
        const int32_t n = alg_widget_meta_builtin_count();
        items.reserve(static_cast<size_t>(std::max(0, n)));
        for (int32_t i = 0; i < n; ++i) {
            alg_widget_class_meta m{};
            if (alg_widget_meta_builtin_at(i, &m)) {
                const char* s = english ? m.short_name_utf8 : m.display_name_utf8;
                if (s && *s) items.emplace_back(s);
            }
        }
    }
    out->m_pAryData = edk::make_text_ary(items);
}

void get_widget_properties(Value* out, int count, Value* args) {
    if (!out) return;
    const bool english = (count >= 2 && args && args[1].m_dtDataType != abi::sdt_null) && value_to_bool(args[1]);
    std::vector<std::string> items;
    alg_widget_class_meta meta{};
    if (count >= 1 && args && args[0].m_pText && resolve_meta_for_target(args[0].m_pText, meta)) {
        items.reserve(static_cast<size_t>(std::max(0, meta.prop_count)));
        for (int32_t i = 0; i < meta.prop_count; ++i) {
            const auto& p = meta.props[i];
            const char* s = english ? p.key_utf8 : p.label_utf8;
            if (s && *s) items.emplace_back(s);
        }
    }
    out->m_pAryData = edk::make_text_ary(items);
}

void get_widget_events(Value* out, int count, Value* args) {
    if (!out) return;
    const bool english = (count >= 2 && args && args[1].m_dtDataType != abi::sdt_null) && value_to_bool(args[1]);
    std::vector<std::string> items;
    alg_widget_class_meta meta{};
    if (count >= 1 && args && args[0].m_pText && resolve_meta_for_target(args[0].m_pText, meta)) {
        items.reserve(static_cast<size_t>(std::max(0, meta.event_count)));
        for (int32_t i = 0; i < meta.event_count; ++i) {
            const auto& e = meta.events[i];
            const char* s = english ? e.key_utf8 : e.label_utf8;
            if (s && *s) items.emplace_back(s);
        }
    }
    out->m_pAryData = edk::make_text_ary(items);
}

// 从 AlGUI 控件反射注册表生成 EDK 元数据

#ifndef __E_STATIC_LIB
constexpr auto platforms = abi::os_win | abi::os_linux | abi::os_android;
constexpr auto os = static_cast<abi::OsFlag>(platforms);

constexpr abi::arg_info arg(const char* name, abi::data_type_t t = abi::sdt_text,
                            const char* explain = "", abi::ArgState st = abi::ArgState::None) {
    return {.m_szName = name, .m_szExplain = explain, .m_dtType = t, .m_dwState = st};
}
constexpr abi::arg_info binding[]{arg("动作名"), arg("事件子程序", abi::sdt_sub_ptr)};
constexpr abi::arg_info document[]{arg("布局JSON"), arg("样式CSS")};
constexpr abi::arg_info text_args[]{arg("组件名称"), arg("标题")};
constexpr abi::arg_info set_prop_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("属性名", abi::sdt_text, "组件属性名、中文名或 style.<CSS属性名>"),
    arg("属性值", abi::sdt_all, "文本、整数、小数、逻辑或颜色值")
};
constexpr abi::arg_info get_prop_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("属性名", abi::sdt_text, "组件属性名、中文名或 style.<CSS属性名>")
};
constexpr abi::arg_info set_style_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("样式名", abi::sdt_text, "CSS / AlGUI 样式属性名（如 background-color、border-radius）"),
    arg("样式值", abi::sdt_all, "颜色文本(#RRGGBB)/颜色整数/数值/字符串，留空恢复默认继承")
};
constexpr abi::arg_info apply_css_args[]{arg("样式CSS", abi::sdt_text, "新的 CSS 样式表文本，支持运行时热换肤")};
constexpr abi::arg_info bind_event_args[]{
    arg("组件名称", abi::sdt_text, "JSON 布局中的组件名称或 ID"),
    arg("事件名", abi::sdt_text, "规范事件键或中文事件名（如 被单击、状态被改变、页被切换）"),
    arg("事件子程序", abi::sdt_sub_ptr, "无参数、无返回值事件处理子程序")
};
constexpr abi::arg_info design_args[]{arg("窗口名"), arg("布局JSON"), arg("样式CSS")};
constexpr abi::arg_info load_win_args[]{
    arg("欲载入的窗口", abi::sdt_text, "设计窗口，例如窗口1"),
    arg("父窗口", abi::sdt_text, "已载入的父窗口，例如主界面", abi::ArgState::DefaultValueEmpty),
    {.m_szName = "是否采用对话框方式", .m_szExplain = "默认为真，等待窗口销毁后返回。为假时立即返回。",
     .m_dtType = abi::sdt_bool, .m_nDefault = 1, .m_dwState = abi::ArgState::HasDefaultValue}
};
constexpr abi::arg_info is_created_args[]{arg("欲被检查的窗口或窗口组件", abi::sdt_all)};
constexpr abi::arg_info destroy_design_args[]{
    arg("窗口"), arg("立即销毁", abi::sdt_bool, "省略时在当前事件处理完毕后销毁", abi::ArgState::DefaultValueEmpty)
};
constexpr abi::arg_info typed_event_args[]{
    arg("组件名称", abi::sdt_text, "主窗口使用空名称"),
    arg("事件名"),
    arg("事件子程序", abi::sdt_sub_ptr, "由编译器按组件事件签名适配的子程序地址")
};
constexpr abi::arg_info reg_widgets_args[]{
    arg("返回英文标识", abi::sdt_bool, "假=返回中文名称（默认），真=返回英文短名", abi::ArgState::DefaultValueEmpty)
};
constexpr abi::arg_info widget_meta_args[]{
    arg("组件类型或名称", abi::sdt_text, "组件中文名（如“滑块条”）、英文短名（如“slider”）或运行期组件 ID"),
    arg("返回英文键", abi::sdt_bool, "假=返回中文显示名（默认），真=返回属性/事件英文键", abi::ArgState::DefaultValueEmpty)
};

constexpr abi::cmd_info command(const char* name, const char* symbol, const char* help,
                                abi::data_type_t ret, int count, const abi::arg_info* args,
                                abi::CommandState extra_state = abi::CommandState::None) {
    return {.m_szName = name, .m_szEgName = symbol, .m_szExplain = help,
        .m_shtCategory = 1, .m_wState = abi::cmd_os(os) | extra_state, .m_dtRetValType = ret,
        .m_shtUserLevel = abi::level::simple, .m_nArgCount = count, .m_pBeginArgInfo = args};
}

struct AutoEdkTypeStorage {
    std::vector<std::string> pick_buffers;
    std::deque<std::string> event_help;
    std::deque<std::vector<abi::event_arg_info2>> event_args;
    std::vector<std::vector<abi::unit_property>> prop_tables;
    std::vector<std::vector<abi::event_info2>>   event_tables;
    std::vector<abi::lib_data_type_info>         types;
};

abi::PropertyKind map_prop_kind(int32_t kind) {
    switch (kind) {
    case ALG_PROP_INT:    return abi::PropertyKind::Int;
    case ALG_PROP_DOUBLE: return abi::PropertyKind::Double;
    case ALG_PROP_BOOL:   return abi::PropertyKind::Bool;
    case ALG_PROP_COLOR:  return abi::PropertyKind::ColorBack;
    case ALG_PROP_CHOICE: return abi::PropertyKind::PickText;
    default:              return abi::PropertyKind::Text;
    }
}

std::string build_pick_multisz(const char* choices_utf8) {
    std::string out;
    if (!choices_utf8 || !*choices_utf8) return out;
    std::string_view sv(choices_utf8);
    size_t pos = 0;
    while (pos <= sv.size()) {
        size_t bar = sv.find('|', pos);
        if (bar == std::string_view::npos) bar = sv.size();
        const std::string_view item = sv.substr(pos, bar - pos);
        if (!item.empty()) {
            const size_t eq = item.find('=');
            const std::string_view label = (eq == std::string_view::npos) ? item : item.substr(0, eq);
            out.append(label);
            out.push_back('\0');
        }
        if (bar == sv.size()) break;
        pos = bar + 1;
    }
    out.push_back('\0');
    return out;
}

void append_canvas_object_types(std::vector<abi::lib_data_type_info>& out);
void append_desktop_ext_object_types(std::vector<abi::lib_data_type_info>& out);

const AutoEdkTypeStorage& get_auto_edk_types() {
    static AutoEdkTypeStorage storage = [] {
        AutoEdkTypeStorage st;
        const int32_t count = alg_widget_meta_builtin_count();
        st.prop_tables.reserve(static_cast<size_t>(std::max(0, count)));
        st.event_tables.reserve(static_cast<size_t>(std::max(0, count)));
        st.types.reserve(static_cast<size_t>(std::max(0, count)) + 6u);

        // 固定索引 0..5：6 个原生 RAII 封装对象（画布 / 矢量路径 / 阻尼弹簧 / 画布图像 / 弹出菜单 / 子窗口）。
        append_canvas_object_types(st.types);
        append_desktop_ext_object_types(st.types);

        // 先收齐全部 pick_buffers（避免后续 push_back 重分配导致指针失效）
        std::vector<std::vector<int32_t>> pick_indices;
        pick_indices.resize(static_cast<size_t>(std::max(0, count)));
        for (int32_t i = 0; i < count; ++i) {
            alg_widget_class_meta m{};
            if (!alg_widget_meta_builtin_at(i, &m)) continue;
            pick_indices[static_cast<size_t>(i)].assign(static_cast<size_t>(std::max(0, m.prop_count)), -1);
            for (int32_t p = 0; p < m.prop_count; ++p) {
                if (m.props[p].kind == ALG_PROP_CHOICE && m.props[p].choices_utf8) {
                    pick_indices[static_cast<size_t>(i)][static_cast<size_t>(p)] = static_cast<int32_t>(st.pick_buffers.size());
                    st.pick_buffers.push_back(build_pick_multisz(m.props[p].choices_utf8));
                }
            }
        }

        const auto base_prop_state = abi::prop_os(os);
        const auto base_ev_state   = abi::EventState::Version2 | abi::event_os(os);
        for (int32_t i = 0; i < count; ++i) {
            alg_widget_class_meta m{};
            if (!alg_widget_meta_builtin_at(i, &m)) continue;

            std::vector<abi::unit_property> props;
            props.reserve(static_cast<size_t>(std::max(0, m.prop_count)));
            for (int32_t p = 0; p < m.prop_count; ++p) {
                const auto& src = m.props[p];
                auto pst = base_prop_state;
                if (src.flags & ALG_PROP_FLAG_GROUP_START) pst = pst | abi::PropertyState::GroupLine;
                if (src.flags & ALG_PROP_FLAG_READONLY)    pst = pst | abi::PropertyState::ReadOnly;
                if (src.flags & ALG_PROP_FLAG_DESIGN_ONLY) pst = pst | edk::universal::design_only;
                const int32_t pi = pick_indices[static_cast<size_t>(i)][static_cast<size_t>(p)];
                const char* picks = (pi >= 0) ? st.pick_buffers[static_cast<size_t>(pi)].c_str() : nullptr;
                props.push_back({src.label_utf8, src.key_utf8, src.explain_utf8, map_prop_kind(src.kind), pst, picks});
            }
            st.prop_tables.push_back(std::move(props));

            std::vector<abi::event_info2> evs;
            evs.reserve(static_cast<size_t>(std::max(0, m.event_count)));
            for (int32_t e = 0; e < m.event_count; ++e) {
                const auto& src = m.events[e];
                alg_event_signature sig{};
                sig.struct_size = sizeof(sig);
                alg_widget_meta_event_signature(0, m.class_name_utf8, src.key_utf8, &sig);
                auto& args = st.event_args.emplace_back();
                for (int32_t j = 0; j < sig.arg_count; ++j) {
                    const auto& a = sig.args[j];
                    args.push_back({a.name_utf8, "", abi::EventArgState::None, event_type(a.kind)});
                }
                auto& help = st.event_help.emplace_back(edk::universal::event_description(
                    src.key_utf8 ? src.key_utf8 : "", src.explain_utf8 ? src.explain_utf8 : ""));
                evs.push_back({src.label_utf8, help.c_str(), base_ev_state, sig.arg_count,
                               args.empty() ? nullptr : args.data(), event_type(sig.result_kind)});
            }
            st.event_tables.push_back(std::move(evs));

            auto dt_st = abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit |
                         static_cast<abi::DataTypeState>(abi::dt_os(platforms));
            if (m.flags & ALG_CLASS_META_CONTAINER) dt_st = dt_st | abi::DataTypeState::Container;

            const auto& pt = st.prop_tables.back();
            const auto& et = st.event_tables.back();
            abi::lib_data_type_info dt{};
            dt.m_szName = m.display_name_utf8;
            dt.m_szEgName = m.short_name_utf8;
            dt.m_szExplain = m.explain_utf8;
            dt.m_dwState = dt_st;
            dt.m_nEventCount = static_cast<int32_t>(et.size());
            dt.m_pEventBegin = et.empty() ? nullptr : et.data();
            dt.m_nPropertyCount = static_cast<int32_t>(pt.size());
            dt.m_pPropertyBegin = pt.empty() ? nullptr : pt.data();
            st.types.push_back(dt);
        }
        return st;
    }();
    return storage;
}
#endif
} // namespace

#ifdef __ANDROID__
#include "android_scene.inc"
#endif

// 命令表（0..13 保持稳定槽位；14..16 为新增跨平台反射自省命令）
EDK_DEFINE_NAMED_RAW_CMD(Algui, 0, algui_bind_action, bind_action,
    command("绑定界面事件", "BindAction", "为下一次运行绑定无参数子程序。同名动作只保留最后一次绑定。", abi::sdt_bool, 2, binding))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 1, algui_run_ui, run,
    command("运行界面", "RunUi", "按布局创建窗口，运行至关闭。负数表示加载失败。", abi::sdt_int, 2, document))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 2, algui_set_text, set_text,
    command("界面置文本", "SetText", "按组件名称更改显示文本。", abi::sdt_bool, 2, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 3, algui_get_text, get_text,
    command("界面取文本", "GetText", "读取指定组件的文本。", abi::sdt_text, 1, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 4, algui_quit_ui, quit,
    command("退出界面", "QuitUi", "结束当前界面的消息循环。", abi::sdt_null, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 5, algui_set_prop, set_prop,
    command("置界面属性", "SetProp", "按字符串属性名设置任意组件属性或样式（支持全部内置与扩展控件）。", abi::sdt_bool, 3, set_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 6, algui_get_prop, get_prop,
    command("取界面属性", "GetProp", "按字符串属性名以文本形式读取任意组件属性或样式。", abi::sdt_text, 2, get_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 7, algui_get_text_prop, get_prop,
    command("取界面文本属性", "GetTextProp", "按属性名读取组件文本属性。", abi::sdt_text, 2, get_prop_args, abi::CommandState::Hidden))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 8, algui_get_int_prop, get_int_prop,
    command("取界面整数属性", "GetIntProp", "按属性名读取组件整数/颜色属性。", abi::sdt_int, 2, get_prop_args, abi::CommandState::Hidden))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 9, algui_get_double_prop, get_double_prop,
    command("取界面小数属性", "GetDoubleProp", "按属性名读取组件双精度数值属性。", abi::sdt_double, 2, get_prop_args, abi::CommandState::Hidden))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 10, algui_get_bool_prop, get_bool_prop,
    command("取界面逻辑属性", "GetBoolProp", "按属性名读取组件逻辑属性。", abi::sdt_bool, 2, get_prop_args, abi::CommandState::Hidden))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 11, algui_set_style, set_style,
    command("置界面样式", "SetStyle", "按 CSS 样式名实时修改组件样式（如 background-color、border-radius）。", abi::sdt_bool, 3, set_style_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 12, algui_apply_css, apply_css,
    command("重设界面样式表", "ApplyCss", "差量重新应用整份 CSS 样式表，实现不重建控件的在线换肤。", abi::sdt_int, 1, apply_css_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 13, algui_bind_event, bind_event,
    command("绑定组件事件", "BindEvent", "按组件名与事件名（规范键或中文名）绑定处理子程序。", abi::sdt_bool, 3, bind_event_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 14, algui_get_registered_widgets, get_registered_widgets,
    command("取已注册组件", "GetRegisteredWidgets", "枚举当前引擎中全部已注册的全平台组件名称列表。", abi::sdt_text, 1, reg_widgets_args, abi::CommandState::ReturnArray))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 15, algui_get_widget_properties, get_widget_properties,
    command("取组件全部属性", "GetWidgetProperties", "枚举指定组件类型或活组件的全部可反射属性列表。", abi::sdt_text, 2, widget_meta_args, abi::CommandState::ReturnArray))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 16, algui_get_widget_events, get_widget_events,
    command("取组件全部事件", "GetWidgetEvents", "枚举指定组件类型或活组件的全部可绑定事件列表。", abi::sdt_text, 2, widget_meta_args, abi::CommandState::ReturnArray))

#include "canvas_api.inc"
#include "page_navigation.inc"
#include "desktop_ext.inc"

EDK_DEFINE_NAMED_RAW_CMD(Algui, 156, algui_bind_typed_event, bind_typed_event,
    command("绑定组件签名事件", "BindTypedEvent", "按组件声明的参数及返回类型绑定事件，由编译器生成调用。", abi::sdt_bool, 3, typed_event_args))

EDK_DEFINE_NAMED_RAW_CMD(Algui, 157, algui_register_design, register_design,
    command("登记设计窗口", "RegisterDesign", "为下次运行登记窗口布局和样式，由编译器生成。", abi::sdt_bool, 3, design_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 158, algui_load_win, load_win,
    command("载入", "LoadWin", "载入指定窗口，成功返回真。例：载入 (窗口1, , 假)。", abi::sdt_bool, 3, load_win_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 159, algui_is_created, is_created,
    command("是否已创建", "IsCreated", "检查窗口或窗口组件是否已经创建。", abi::sdt_bool, 1, is_created_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 160, algui_destroy_design, destroy_design,
    command("销毁设计窗口", "DestroyDesign", "由窗口的销毁方法调用。", abi::sdt_null, 2, destroy_design_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 161, algui_subwin_bind_typed, subwin_bind_typed,
    member_cmd("绑定组件签名事件", "BindTypedEvent", "按组件的事件签名绑定子程序。", abi::sdt_bool, 3, typed_event_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 162, algui_subwin_bind_confirm, subwin_bind_confirm,
    member_cmd("绑定关闭确认事件", "BindCloseRequest", "绑定无参数逻辑型子程序，返回假取消关闭。", abi::sdt_bool, 1, subwin_confirm_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 163, algui_push_page, page_command<PageAction::Push>,
    command("进入页面", "PushPage", "将页面压入当前容器的导航栈。", abi::sdt_bool, 2, page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 164, algui_pop_page, page_command<PageAction::Pop>,
    command("返回上页", "PopPage", "返回上一个页面，已在首页或页面拒绝离开时返回假。", abi::sdt_bool, 1, page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 165, algui_replace_page, page_command<PageAction::Replace>,
    command("替换页面", "ReplacePage", "用目标页面替换栈顶，保留之前的历史。", abi::sdt_bool, 2, page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 166, algui_reset_page, page_command<PageAction::Reset>,
    command("重置页面", "ResetPage", "清空导航历史，仅保留新建的目标页面。", abi::sdt_bool, 2, page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 167, algui_current_page, current_page,
    command("取当前页面", "CurrentPage", "返回容器当前显示的页面名称。", abi::sdt_text, 1, page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 168, algui_can_go_back, can_go_back,
    command("能否返回", "CanGoBack", "检查是否有上一页。", abi::sdt_bool, 1, page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 169, algui_page_depth, page_depth,
    command("取页面层数", "PageDepth", "返回容器中的页面数量，含当前页面。", abi::sdt_int, 1, page_host_args))

extern "C" abi::notify_ret_t EDK_WINAPI algui_notify(abi::NotifyLib message, abi::notify_param_t p1, abi::notify_param_t);

#ifndef __E_STATIC_LIB
namespace edk_auto_Algui {
EDK_SCANNED_TABLES
static ::edk::modular::assembled_library& ensure_ready() {
    static auto state = [] {
        constexpr abi::lib_info base{
            .m_dwLibFormatVer = abi::lib_format_ver, .m_szGuid = abi::kAlGuiLibraryGuid,
            .m_nMajorVersion = 1, .m_nMinorVersion = 0,
            .m_nRqSysMajorVer = 6, .m_nRqSysKrnlLibMajorVer = 1,
            .m_szName = "AlGUI 界面支持库", .m_nLanguage = abi::lang::utf8,
            .m_szExplain = "原生跨平台窗口、JSON 布局、CSS 样式、统一控件反射、Skia 面向对象自绘与异步帧动效",
            .m_dwState = static_cast<abi::LibState>(abi::lib_os(platforms)),
            .m_nCategoryCount = 1, .m_szzCategory = "界面\0",
            .m_pfnNotify = &algui_notify
        };
        ::edk::modular::assembled_library collected;
        collected.assemble(base, EDK_SCANNED_RANGES);
        const auto& auto_types = get_auto_edk_types();
        collected.lib_info.m_nDataTypeCount = static_cast<int32_t>(auto_types.types.size());
        collected.lib_info.m_pDataType = const_cast<abi::lib_data_type_info*>(
            auto_types.types.empty() ? nullptr : auto_types.types.data());
        return collected;
    }();
    return state;
}
} // namespace edk_auto_Algui
EDK_DEFINE_AUTO_GETNEWINF_IMPL(Algui)
#endif

extern "C" abi::notify_ret_t EDK_WINAPI algui_notify(abi::NotifyLib message, abi::notify_param_t p1, abi::notify_param_t) {
    switch (message) {
    case abi::NotifyLib::SysNotifyFunction:
        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(p1));
        return abi::nr_ok;
    case abi::NotifyLib::RegisterUniversalWidgets: {
        const auto* ctx = reinterpret_cast<const alg_plugin_host_ctx*>(p1);
        return alg_plugin_host_compatible(ctx, sizeof(alg_host_api))
            ? static_cast<abi::notify_ret_t>(algui_reflect_register_builtins(ctx->engine))
            : abi::nr_err;
    }
#ifndef __E_STATIC_LIB
    case abi::NotifyLib::GetDependentLibs:
        return reinterpret_cast<abi::notify_ret_t>(
            "dwrite.lib\0user32.lib\0gdi32.lib\0ole32.lib\0advapi32.lib\0comctl32.lib\0shell32.lib\0"
            "windowscodecs.lib\0d2d1.lib\0dxgi.lib\0d3d11.lib\0");
    case abi::NotifyLib::GetCmdFuncNames: {
        const auto& names = edk_auto_Algui::ensure_ready().cmd_syms;
        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());
    }
    case abi::NotifyLib::GetNotifyLibFuncName:
        return reinterpret_cast<abi::notify_ret_t>("algui_notify");
#endif
    default:
        return abi::nr_err;
    }
}
