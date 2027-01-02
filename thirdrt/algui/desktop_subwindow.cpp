// ============================================================================
// AlGUI 桌面扩展：子窗口（SubWindow）对象与多窗口设计器生命周期（槽位 133..152, 157..162）
// ============================================================================

#include "desktop_ext_internal.hpp"

#include <yyjson.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace algui_lib::detail {

namespace {

// 解析窗体 JSON 中的标题、宽高与背景色
struct ParsedWindowMeta {
    std::string title = "子窗口";
    int32_t width = 420;
    int32_t height = 300;
    alg_color bg{247, 249, 252, 255};
};

ParsedWindowMeta parse_window_meta_json(const char* layout_json) {
    ParsedWindowMeta meta;
    if (!layout_json || !*layout_json) return meta;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
        yyjson_read(layout_json, std::strlen(layout_json), 0), yyjson_doc_free);
    auto* root = parsed ? yyjson_doc_get_root(parsed.get()) : nullptr;
    auto* node = yyjson_obj_get(root, "window");
    if (!node) return meta;
    if (const char* t = yyjson_get_str(yyjson_obj_get(node, "title")); t && *t) meta.title = t;
    const auto w = yyjson_get_sint(yyjson_obj_get(node, "width"));
    const auto h = yyjson_get_sint(yyjson_obj_get(node, "height"));
    if (w > 0) meta.width = static_cast<int32_t>(std::clamp<int64_t>(w, 80, 8192));
    if (h > 0) meta.height = static_cast<int32_t>(std::clamp<int64_t>(h, 60, 8192));
    if (auto* st = yyjson_obj_get(node, "style")) {
        if (const char* bg_s = yyjson_get_str(yyjson_obj_get(st, "background-color")); bg_s && *bg_s) {
            alg_color c{};
            if (algui_color_parse(bg_s, &c)) meta.bg = c;
        }
    }
    return meta;
}

struct SubWindowObj {
    std::shared_ptr<SubWindowCore> core = std::make_shared<SubWindowCore>();
};

void ALG_CALL subwin_dispatch_action(alg_widget, const char* action, const char*, void* data) {
    auto* c = static_cast<SubWindowCore*>(data);
    if (!c || !action) return;
    Handler fn = nullptr;
    {
        std::lock_guard<std::mutex> lock(c->mu);
        auto it = c->actions.find(action);
        if (it != c->actions.end()) fn = it->second;
    }
    if (fn) fn();
}

int32_t ALG_CALL subwin_confirm(alg_window window, void* data) {
    auto& core = *static_cast<SubWindowCore*>(data);
    if (!current) return 1;
    auto it = current->children.find(window);
    if (it == current->children.end()) return 1;
    auto keep_alive = it->second;
    EventScope scope(*current, window);
    if (!allow_page_close(*current, window)) return 0;
    if (!core.confirm) return 1;
    if (core.confirming) return 0;
    core.confirming = true;
    Value ret{};
    core.confirm(0, nullptr, &ret);
    core.confirming = false;
    return ret.m_dtDataType != abi::sdt_bool || ret.m_bool != 0;
}

// Programmatic destruction is already confirmed. Only user-initiated
// requests consult 可否被关闭. AlGUI defers native reclamation during delivery.
void destroy_window_instance(alg_window window, bool immediate) {
    if (!immediate) {
        alg_window_request_close(window);
        return;
    }
    alg_window_on_close_request(window, nullptr, nullptr);
    alg_window_inject_close(window);
}

void close_owned_windows(Session& session, alg_window owner) {
    std::vector<alg_window> owned;
    for (const auto& [window, child] : session.children)
        if (child->owner == owner) owned.push_back(window);
    for (auto window : owned)
        if (session.children.contains(window)) destroy_window_instance(window, true);
}

void ALG_CALL subwin_on_close(alg_window window, void* data) {
    auto& session = *static_cast<Session*>(data);
    auto node = session.children.extract(window);
    if (node.empty()) return;
    auto c = std::move(node.mapped());
    release_pages(session, window);
    Handler close_cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(c->mu);
        close_cb = c->on_close_handler;
        c->open.store(false, std::memory_order_release);
        c->slots.clear();
        c->confirm = nullptr;
        if (c->doc) { alg_decl_destroy(c->doc); c->doc = nullptr; }
        c->win = 0;
    }
    c->cv.notify_all();
    close_owned_windows(session, window);
    if (close_cb) close_cb();
}

} // namespace

void ALG_CALL design_main_closed(alg_window window, void* user) {
    auto& session = *static_cast<Session*>(user);
    release_pages(session, window);
    session.main_closed = true;
    close_owned_windows(session, window);
}

// Engine teardown can bypass the native close event. Drain remaining
// documents while widget handles still belong to a live engine.
void release_children(Session& session) {
    for (auto& [_, core] : session.children) core->on_close_handler = nullptr;
    while (!session.children.empty()) {
        auto& [window, core] = *session.children.begin();
        alg_window_on_close(window, nullptr, nullptr);
        alg_window_on_close_request(window, nullptr, nullptr);
        subwin_on_close(window, &session);
    }
}

alg_widget session_widget(Session* session, const char* id) {
    if (!session || !id) return 0;
    const std::string_view key(id);
    const auto dot = key.find('.');
    if (dot != key.npos) {
        auto it = session->designs.find(std::string(key.substr(0, dot)));
        if (it != session->designs.end()) {
            if (it->second.page) return page_widget(*session, it->first, id + dot + 1);
            const auto& core = it->second.instance;
            return core && core->doc ? alg_decl_find(core->doc, id + dot + 1) : 0;
        }
    }
    if (!session->main_closed && session->document) {
        if (const alg_widget w = alg_decl_find(session->document, id)) return w;
    }
    auto it = session->designs.find(std::string(key));
    if (it != session->designs.end() && it->second.page) {
        return page_widget(*session, it->first, nullptr);
    }
    return 0;
}

namespace {

SubWindowObj* ensure_subwin_obj(Value* args, int count) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s) return nullptr;
    if (!s->ptr) s->ptr = reinterpret_cast<std::intptr_t>(new SubWindowObj());
    return reinterpret_cast<SubWindowObj*>(s->ptr);
}

void subwin_ctor(Value*, int count, Value* args) {
    if (HandleSlot* s = extract_handle_slot(args, count, 0)) s->ptr = 0;
}

void subwin_copy(Value*, int count, Value* args) {
    HandleSlot* dst = extract_handle_slot(args, count, 0);
    const HandleSlot* src = extract_const_handle_slot(args, count, 1);
    if (!dst || !src || dst == src) return;
    dst->ptr = src->ptr ? reinterpret_cast<std::intptr_t>(new SubWindowObj(*reinterpret_cast<const SubWindowObj*>(src->ptr))) : 0;
}

void subwin_dtor(Value*, int count, Value* args) {
    HandleSlot* s = extract_handle_slot(args, count, 0);
    if (!s || !s->ptr) return;
    delete reinterpret_cast<SubWindowObj*>(s->ptr);
    s->ptr = 0;
}

bool create_child(const std::shared_ptr<SubWindowCore>& core, const std::shared_ptr<CanvasRuntime>& rt,
                  const std::string& s_layout, const std::string& s_css, bool modal, alg_window owner) {
    if (!rt || !rt->engine || !rt->session || core->win) return false;
    const ParsedWindowMeta pm = parse_window_meta_json(s_layout.c_str());
    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.title_utf8 = pm.title.c_str();
    wd.width = pm.width;
    wd.height = pm.height;
    wd.flags = ALG_WINDOW_RESIZABLE | (modal ? ALG_WINDOW_MODAL : 0u);
    wd.owner = owner;
    alg_window w = alg_window_create(rt->engine, &wd);
    if (!w) return false;
    alg_window_set_background_color(w, pm.bg);
    alg_decl_doc* doc = alg_decl_build(rt->engine, alg_window_root(w), s_layout.c_str());
    if (!doc || !alg_decl_ok(doc)) {
        if (doc) alg_decl_destroy(doc);
        alg_window_destroy(w);
        return false;
    }
    if (!s_css.empty() && alg_decl_reapply_css(doc, s_css.c_str()) < 0) {
        alg_decl_destroy(doc);
        alg_window_destroy(w);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(core->mu);
        core->rt = rt;
        core->win = w;
        core->owner = owner;
        core->doc = doc;
        core->modal_flag = modal;
        core->exit_code.store(0, std::memory_order_release);
        core->open.store(true, std::memory_order_release);
    }
    alg_decl_bind_commands(doc, &subwin_dispatch_action, core.get());
    rt->session->children.emplace(w, core);
    alg_window_on_close(w, subwin_on_close, rt->session);
    return true;
}

void subwin_create(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* layout = arg_cstr(ua, uc, 0);
    const char* css = arg_cstr(ua, uc, 1);
    const bool modal = arg_bool(ua, uc, 2, false);
    const bool owned = arg_bool(ua, uc, 3, true);
    auto rt = acquire_canvas_rt();

    if (obj && layout && *layout && rt && rt->alive.load(std::memory_order_acquire)) {
        std::string s_layout(layout);
        std::string s_css(css ? css : "");
        auto core = obj->core;
        run_on_ui_sync(rt, [&]() {
            if (core->win) alg_window_inject_close(core->win);
            ok = create_child(core, rt, s_layout, s_css, modal, (owned || modal) ? rt->window : 0);
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void register_design(Value* out, int count, Value* args) {
    const auto name = arg_cstr(args, count, 0);
    const auto layout = arg_cstr(args, count, 1);
    const auto css = arg_cstr(args, count, 2);
    bool ok = !current && name && *name && layout && *layout;
    if (ok) {
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
            yyjson_read(layout, std::strlen(layout), 0), yyjson_doc_free);
        auto* node = parsed ? yyjson_obj_get(yyjson_doc_get_root(parsed.get()), "window") : nullptr;
        const auto dimension = [node](const char* key) {
            return float(std::clamp<int64_t>(yyjson_get_sint(yyjson_obj_get(node, key)), 0, 16384));
        };
        DesignedWindow design{layout, css ? css : "", {}, {},
            yyjson_is_true(yyjson_obj_get(node, "page")), {0, 0, dimension("width"), dimension("height")}, {}};
        ok = read_page_configs(node, design.page, design.hosts);
        if (ok) pending_designs()[name] = std::move(design);
    }
    if (out) out->m_bool = ok;
}

bool load_design(Session& session, const std::string& name, DesignedWindow& design, alg_window owner, bool modal) {
    if (design.page) return false;
    if (design.instance && design.instance->win) {
        if (modal) return false;
        alg_window_show(design.instance->win);
        return true;
    }
    auto core = std::make_shared<SubWindowCore>();
    if (!create_child(core, session.canvas_rt, design.layout, design.css, modal, owner)) return false;
    design.instance = core;
    EventScope scope(session, core->win);
    Handler ready = nullptr;
    for (const auto& ev : design.events) {
        if (ev.widget_id.empty() && ev.event_key == "ready") {
            ready = ev.callback.handler;
        } else if (ev.widget_id.empty() && ev.event_key == "close-request") {
            core->confirm = ev.callback.adapter;
        }
    }
    alg_window_on_close_request(core->win, subwin_confirm, core.get());
    if (!bind_design_components(session, design, core->doc, core->slots) ||
        !install_pages(session, core->win, core->doc, name.c_str(), design.hosts)) {
        if (core->open) destroy_window_instance(core->win, true);
        return false;
    }
    if (!core->open) return true;
    alg_window_show(core->win);
    if (ready && core->open) ready();
    if (modal && core->open) {
        alg_engine_run_modal(session.engine, [](void* ptr) -> int32_t {
            return static_cast<SubWindowCore*>(ptr)->open.load() ? 1 : 0;
        }, core.get());
    }
    return true;
}

alg_window loaded_window(const Session& session, const std::string& name) {
    if (name == "主界面") return session.main_closed ? 0 : session.window;
    const auto it = session.designs.find(name);
    return it != session.designs.end() && it->second.instance ? it->second.instance->win : 0;
}

template <class Fn>
bool with_design_name(const Value* args, int count, Fn fn) {
    const auto* name = arg_cstr(args, count, 0);
    if (!name || !*name) return false;
    auto rt = acquire_canvas_rt();
    if (!rt || !rt->alive) return false;
    const std::string key(name);
    bool result = false;
    run_on_ui_sync(rt, [&] { result = fn(*rt->session, key); });
    return result;
}

void load_win(Value* out, int count, Value* args) {
    const char* parent = arg_cstr(args, count, 1);
    const std::string parent_name = parent ? parent : "";
    const bool modal = arg_bool(args, count, 2, true);
    const bool loaded = with_design_name(args, count, [&](Session& session, const std::string& name) {
        const auto it = session.designs.find(name);
        if (it == session.designs.end() || name == parent_name) return false;
        // A non-modal window without an explicit owner is independent.
        const auto owner = parent_name.empty() ? (modal ? loaded_window(session, "主界面") : 0)
                                               : loaded_window(session, parent_name);
        if (!parent_name.empty() && !owner) return false;
        return load_design(session, name, it->second, owner, modal);
    });
    if (out) out->m_bool = loaded;
}

void is_created(Value* out, int count, Value* args) {
    const bool exists = with_design_name(args, count, [](Session& session, const std::string& name) {
        auto it = session.designs.find(name);
        if (it != session.designs.end() && it->second.page) return page_widget(session, name, nullptr) != 0;
        if (name == "主界面" || session.designs.contains(name)) return loaded_window(session, name) != 0;
        return session_widget(&session, name.c_str()) != 0;
    });
    if (out) out->m_bool = exists;
}

void destroy_design(Value*, int count, Value* args) {
    const bool now = arg_bool(args, count, 1);
    with_design_name(args, count, [&](Session& session, const std::string& name) {
        const auto window = loaded_window(session, name);
        if (!window) return false;
        destroy_window_instance(window, now);
        return true;
    });
}

void subwin_show(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (obj && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w) { alg_window_show(w); ok = true; }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_show_modal(Value* out, int count, Value* args) {
    int32_t code = 0;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (obj && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        auto core = obj->core;
        auto rt = core->rt;
        if (is_ui_thread_active()) {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w && current && current->engine) {
                alg_window_show(w);
                auto pred = [](void* u) -> int32_t {
                    auto* c = static_cast<SubWindowCore*>(u);
                    return (c && c->open.load(std::memory_order_acquire)) ? 1 : 0;
                };
                (void)alg_engine_run_modal(current->engine, pred, core.get());
                code = core->exit_code.load(std::memory_order_acquire);
            }
        } else {
            run_on_ui_sync(rt, [&]() {
                alg_window w = 0;
                {
                    std::lock_guard<std::mutex> lock(core->mu);
                    w = core->win;
                }
                if (w) alg_window_show(w);
            });
            std::unique_lock<std::mutex> lock(core->mu);
            core->cv.wait(lock, [&]() {
                return !core->open.load(std::memory_order_acquire) || !rt->alive.load(std::memory_order_acquire);
            });
            code = core->exit_code.load(std::memory_order_acquire);
        }
    }
    if (out) out->m_int = code;
}

void subwin_close(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const int32_t code = arg_int(ua, uc, 0, 0);
    if (!obj || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    auto core = obj->core;
    core->exit_code.store(code, std::memory_order_release);
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) alg_window_inject_close(w);
    });
}

void subwin_is_open(Value* out, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    if (out) out->m_bool = (obj && obj->core->open.load(std::memory_order_acquire)) ? 1 : 0;
}

void subwin_set_title(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* title = arg_cstr(ua, uc, 0);
    if (!obj || !title || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    std::string s(title);
    auto core = obj->core;
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) {
            if (alg_widget lbl = alg_window_title_part(w, ALG_TITLE_LABEL)) {
                alg_widget_set_text(lbl, s.c_str());
            }
        }
    });
}

void subwin_set_topmost(Value*, int count, Value* args) {
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const bool on = arg_bool(ua, uc, 0, true);
    if (!obj || !obj->core->rt || !obj->core->rt->alive.load(std::memory_order_acquire)) return;
    auto core = obj->core;
    run_on_ui_sync(core->rt, [&]() {
        alg_window w = 0;
        {
            std::lock_guard<std::mutex> lock(core->mu);
            w = core->win;
        }
        if (w) alg_window_set_topmost(w, on ? 1 : 0);
    });
}

void subwin_set_text(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* txt = arg_cstr(ua, uc, 1);
    if (obj && id && *id && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id);
        std::string s_txt(txt ? txt : "");
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    alg_widget_set_text(w, s_txt.c_str());
                    alg_widget_invalidate(w);
                    ok = true;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_get_text(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    if (obj && id && *id && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    if (const char* t = alg_widget_get_text(w)) res = t;
                }
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

void subwin_set_prop(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && uc >= 3 && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key(key), s_val = value_to_prop_text(ua[2]);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    ok = alg_widget_set_prop(w, s_key.c_str(), s_val.c_str()) != 0;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_get_prop(Value* out, int count, Value* args) {
    if (!out) return;
    std::string res;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key(key);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    res = read_prop_string(w, s_key.c_str());
                }
            }
        });
    }
    out->m_pText = edk::host::clone_text(res);
}

void subwin_set_style(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* key = arg_cstr(ua, uc, 1);
    if (obj && id && *id && key && *key && uc >= 3 && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_key = std::string("style.") + key, s_val = value_to_prop_text(ua[2]);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) {
                if (alg_widget w = alg_decl_find(d, s_id.c_str())) {
                    ok = alg_widget_set_prop(w, s_key.c_str(), s_val.c_str()) != 0;
                }
            }
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_apply_css(Value* out, int count, Value* args) {
    int32_t changed = -1;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* css = arg_cstr(ua, uc, 0);
    if (obj && css && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_css(css);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (d) changed = alg_decl_reapply_css(d, s_css.c_str());
        });
    }
    if (out) out->m_int = changed;
}

void subwin_bind_callback(Value* out, int count, Value* args, bool typed) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* id = arg_cstr(ua, uc, 0);
    const char* ev = arg_cstr(ua, uc, 1);
    Handler fn = (uc >= 3 && ua && ua[2].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[2].m_dwSubCodeAdr) : nullptr;
    if (obj && id && *id && ev && *ev && fn && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_id(id), s_ev(ev);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_decl_doc* d = nullptr;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                d = core->doc;
            }
            if (!d) return;
            alg_widget w = alg_decl_find(d, s_id.c_str());
            if (!w) return;
            EventSlot slot{};
            if (typed) slot.adapter = reinterpret_cast<EventAdapter>(fn);
            else slot.handler = fn;
            ok = bind_widget_slot(*core->rt->session, core->slots, w, s_ev, slot);
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_bind_event(Value* out, int count, Value* args) { subwin_bind_callback(out, count, args, false); }
void subwin_bind_typed(Value* out, int count, Value* args) { subwin_bind_callback(out, count, args, true); }

void subwin_bind_confirm(Value* out, int count, Value* args) {
    auto* obj = ensure_subwin_obj(args, count);
    bool ok = false;
    if (obj && obj->core->rt && count == 2 && args[1].m_dwSubCodeAdr) {
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&] {
            if (!core->win) return;
            core->confirm = reinterpret_cast<EventAdapter>(args[1].m_dwSubCodeAdr);
            alg_window_on_close_request(core->win, subwin_confirm, core.get());
            ok = true;
        });
    }
    if (out) out->m_bool = ok;
}

void subwin_bind_action(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* act = arg_cstr(ua, uc, 0);
    Handler fn = (uc >= 2 && ua && ua[1].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[1].m_dwSubCodeAdr) : nullptr;
    if (obj && act && *act && fn) {
        std::lock_guard<std::mutex> lock(obj->core->mu);
        obj->core->actions.insert_or_assign(act, fn);
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_bind_close(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    Handler fn = (uc >= 1 && ua && ua[0].m_dwSubCodeAdr) ? reinterpret_cast<Handler>(ua[0].m_dwSubCodeAdr) : nullptr;
    if (obj) {
        std::lock_guard<std::mutex> lock(obj->core->mu);
        obj->core->on_close_handler = fn;
        ok = true;
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

void subwin_screenshot(Value* out, int count, Value* args) {
    bool ok = false;
    SubWindowObj* obj = ensure_subwin_obj(args, count);
    const Value* ua = (args && count > 1) ? (args + 1) : nullptr;
    const int uc = (count > 1) ? (count - 1) : 0;
    const char* path = arg_cstr(ua, uc, 0);
    const int32_t w_px = arg_int(ua, uc, 1, 0);
    const int32_t h_px = arg_int(ua, uc, 2, 0);
    if (obj && path && *path && obj->core->rt && obj->core->rt->alive.load(std::memory_order_acquire)) {
        std::string s_path(path);
        auto core = obj->core;
        run_on_ui_sync(core->rt, [&]() {
            alg_window w = 0;
            {
                std::lock_guard<std::mutex> lock(core->mu);
                w = core->win;
            }
            if (w) ok = alg_window_render_to_png(w, s_path.c_str(), w_px, h_px) != 0;
        });
    }
    if (out) out->m_bool = ok ? 1 : 0;
}

#ifndef __E_STATIC_LIB
constexpr auto kOptArg = kOpt;

constexpr abi::arg_info copy_subwin_args[]{arg("源窗口", kTypeSubWindow, "被复制的子窗口对象")};
constexpr abi::arg_info subwin_create_args[]{
    arg("布局JSON", abi::sdt_text, "子窗口布局 JSON 文本（如 #设置窗口布局）"),
    arg("样式CSS", abi::sdt_text, "可选样式表 CSS 文本", kOptArg),
    arg("是否模态", abi::sdt_bool, "真=弹出时锁定父窗口（模态弹窗），默认假", kOptArg),
    arg("归属主窗口", abi::sdt_bool, "真=作为主窗口附属窗口始终位于其上方，默认真", kOptArg),
};
constexpr abi::arg_info subwin_close_args[]{
    arg("结果码", abi::sdt_int, "供 模态显示 返回的结果整数（默认 0）", kOptArg),
};
constexpr abi::arg_info subwin_title_args[]{arg("标题", abi::sdt_text, "新的窗口标题")};
constexpr abi::arg_info subwin_bool_args[]{arg("是否置顶", abi::sdt_bool, "真=置顶，假=取消置顶")};
constexpr abi::arg_info subwin_confirm_args[]{arg("可否被关闭", abi::sdt_sub_ptr, "无参数、返回逻辑型的子程序")};
constexpr abi::arg_info subwin_close_bind_args[]{arg("关闭子程序", abi::sdt_sub_ptr, "窗口关闭后触发的无参数子程序")};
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
#endif

} // namespace

} // namespace algui_lib::detail

using namespace algui_lib::detail;

EDK_DEFINE_NAMED_RAW_CMD(Algui, 133, algui_subwin_ctor, subwin_ctor,
    member_cmd("构造", "SubWindow_ctor", "构造子窗口对象。", abi::sdt_null, 0, nullptr, kObjCtor))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 134, algui_subwin_copy, subwin_copy,
    member_cmd("复制", "SubWindow_copy", "共享句柄复制子窗口对象。", abi::sdt_null, 1, copy_subwin_args, kObjCopy))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 135, algui_subwin_dtor, subwin_dtor,
    member_cmd("析构", "SubWindow_dtor", "销毁子窗口对象引用。", abi::sdt_null, 0, nullptr, kObjFree))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 136, algui_subwin_create, subwin_create,
    member_cmd("创建", "Create", "按布局 JSON 与可选 CSS 创建跨平台次级窗口（支持模态与父窗口归属）。", abi::sdt_bool, 4, subwin_create_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 137, algui_subwin_show, subwin_show,
    member_cmd("显示", "Show", "以非模态方式显示子窗口并立即返回。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 138, algui_subwin_show_modal, subwin_show_modal,
    member_cmd("模态显示", "ShowModal", "显示子窗口并等待其关闭，返回关闭时传入的结果码。", abi::sdt_int, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 139, algui_subwin_close, subwin_close,
    member_cmd("关闭", "Close", "关闭子窗口并记录可选结果码。", abi::sdt_null, 1, subwin_close_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 140, algui_subwin_is_open, subwin_is_open,
    member_cmd("是否打开", "IsOpen", "查询子窗口当前是否仍处于存活打开状态。", abi::sdt_bool, 0, nullptr))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 141, algui_subwin_set_title, subwin_set_title,
    member_cmd("置标题", "SetTitle", "修改子窗口标题栏文字。", abi::sdt_null, 1, subwin_title_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 142, algui_subwin_set_topmost, subwin_set_topmost,
    member_cmd("置置顶", "SetTopmost", "设置子窗口是否置顶显示。", abi::sdt_null, 1, subwin_bool_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 143, algui_subwin_set_text, subwin_set_text,
    member_cmd("置文本", "SetText", "按组件名称修改子窗口内指定组件的文本。", abi::sdt_bool, 2, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 144, algui_subwin_get_text, subwin_get_text,
    member_cmd("取文本", "GetText", "按组件名称读取子窗口内指定组件的文本。", abi::sdt_text, 1, text_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 145, algui_subwin_set_prop, subwin_set_prop,
    member_cmd("置属性", "SetProp", "按属性名修改子窗口内指定组件的任意反射属性。", abi::sdt_bool, 3, set_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 146, algui_subwin_get_prop, subwin_get_prop,
    member_cmd("取属性", "GetProp", "按属性名读取子窗口内指定组件的任意反射属性。", abi::sdt_text, 2, get_prop_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 147, algui_subwin_set_style, subwin_set_style,
    member_cmd("置样式", "SetStyle", "实时修改子窗口内指定组件的 CSS 样式属性。", abi::sdt_bool, 3, set_style_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 148, algui_subwin_apply_css, subwin_apply_css,
    member_cmd("重设样式表", "ApplyCss", "对子窗口在线热更新 CSS 样式表。", abi::sdt_int, 1, apply_css_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 149, algui_subwin_bind_event, subwin_bind_event,
    member_cmd("绑定组件事件", "BindEvent", "绑定子窗口内指定组件的反射事件处理子程序。", abi::sdt_bool, 3, bind_event_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 150, algui_subwin_bind_action, subwin_bind_action,
    member_cmd("绑定动作事件", "BindAction", "绑定子窗口内 JSON command 动作名的处理子程序。", abi::sdt_bool, 2, binding))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 151, algui_subwin_bind_close, subwin_bind_close,
    member_cmd("绑定关闭事件", "BindClose", "绑定子窗口关闭时触发的无参数子程序。", abi::sdt_bool, 1, subwin_close_bind_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 152, algui_subwin_screenshot, subwin_screenshot,
    member_cmd("截图", "Screenshot", "将子窗口当前画面离屏渲染并保存为 PNG 图片。", abi::sdt_bool, 3, screenshot_args))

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
