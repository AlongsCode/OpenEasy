// Designed pages use the same document, component IDs and handlers as a window.
// Only the parent of the document changes. Each host owns its own history.
#include "page_navigation.hpp"
#include "canvas_api.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace algui_lib::detail {

struct PageInstance {
    std::string name;
    const DesignedWindow* design = nullptr;
    alg_widget root = 0;
    std::unique_ptr<alg_decl_doc, decltype(&alg_decl_destroy)> doc{nullptr, alg_decl_destroy};
    WidgetSlots slots;
    std::vector<std::shared_ptr<PageHost>> children;
    alg_widget last_child = 0;
    bool created = false;
};

struct PageHost : PageHostConfig {
    explicit PageHost(const PageHostConfig& config) : PageHostConfig(config) {}
    Session* session = nullptr;
    alg_widget widget = 0;
    alg_widget parent = 0, parent_page = 0;
    alg_window window = 0;
    std::string owner;
    bool changing = false, disposed = false;
    bool shown = false;
    std::vector<std::shared_ptr<PageInstance>> stack;
    std::vector<std::shared_ptr<PageInstance>> outgoing;
    PageInstance* lifecycle = nullptr;
};

namespace {

using HostPtr = std::shared_ptr<PageHost>;
using PagePtr = std::shared_ptr<PageInstance>;
enum class PageAction { Push, Pop, Replace, Reset };

HostPtr host_by_id(Session& s, alg_widget id) {
    const auto it = s.page_hosts.find(id);
    return it == s.page_hosts.end() ? nullptr : it->second;
}

bool active_host(const PageHost& host) {
    if (host.disposed) return false;
    for (auto w = host.widget; w; w = alg_widget_parent(w))
        if (!alg_widget_is_visible(w) || alg_widget_get_state(w) == ALG_STATE_DISABLED) return false;
    return true;
}

void remember_host(HostPtr h) {
    while (h->parent) {
        auto parent = host_by_id(*h->session, h->parent);
        if (!parent || parent->stack.empty() || parent->stack.back()->root != h->parent_page) return;
        parent->stack.back()->last_child = h->widget;
        h = parent;
    }
    h->session->last_page_host[h->window] = h->widget;
}

bool contains_focus(const PageHost& h) {
    for (auto w = alg_window_focused_widget(h.window); w; w = alg_widget_parent(w))
        if (h.widget == w) return true;
    return false;
}

HostPtr find_host(Session& s, std::string_view key = {}, alg_window window = 0) {
    if (!window) window = s.event_window ? s.event_window : s.window;
    auto local = host_by_id(s, s.event_host);
    if (key.empty() && local && local->window == window) return local;
    HostPtr first;
    const auto last = s.last_page_host.find(window);
    const auto dot = key.find('.');
    bool ambiguous = false;
    for (const auto& [id, h] : s.page_hosts) {
        if (h->disposed || (dot == key.npos ? h->window != window : h->owner != key.substr(0, dot))) continue;
        if (!key.empty()) {
            const auto name = dot == key.npos ? key : key.substr(dot + 1);
            if (h->name != name && h->key != name) continue;
            if (local && h->parent == local->widget) {
                const auto* page = local->lifecycle ? local->lifecycle :
                    local->stack.empty() ? nullptr : local->stack.back().get();
                if (page && h->parent_page == page->root) return h;
            }
            if (h->parent && !active_host(*h)) continue;
            if (first) ambiguous = true;
            first = h;
            continue;
        }
        if (h->parent || !active_host(*h)) continue;
        if (!first || (last != s.last_page_host.end() && id == last->second)) first = h;
        if (contains_focus(*h)) return h;
    }
    return ambiguous ? nullptr : first;
}

// Pick one branch before consulting any leave handler. A rejected pop must
// consume the request, never try another stack or close the owning window.
HostPtr back_target(HostPtr h, bool automatic) {
    if (!h || !active_host(*h)) return {};
    while (!h->stack.empty()) {
        auto& page = *h->stack.back();
        HostPtr selected;
        for (const auto& child : page.children) {
            if (!active_host(*child)) continue;
            if (contains_focus(*child)) { selected = child; break; }
            if (!selected || child->widget == page.last_child) selected = child;
        }
        if (!selected) break;
        h = selected;
    }
    for (; h; h = host_by_id(*h->session, h->parent))
        if ((!automatic || h->automatic) && h->stack.size() > 1) return h;
    return {};
}

bool page_event(PageHost& h, PageInstance& page, std::string_view key) {
    if (!current || current != h.session) return true;
    for (const auto& ev : page.design->events) {
        if (!ev.widget_id.empty() || ev.event_key != key) continue;
        EventScope scope(*current, h.window, h.widget);
        auto* previous = h.lifecycle;
        h.lifecycle = &page;
        Value answer{};
        if (ev.callback.adapter) ev.callback.adapter(0, nullptr, &answer);
        else if (ev.callback.handler) ev.callback.handler();
        h.lifecycle = previous;
        return key != "can-leave" || (answer.m_dtDataType == abi::sdt_bool && answer.m_bool);
    }
    return true;
}

void release_host(HostPtr h);

void dispose_page(PageHost& h, PageInstance& page) {
    if (!page.root) return;
    const auto root = page.root;
    auto children = std::move(page.children);
    for (auto& child : children) release_host(child);
    if (page.created) {
        page.created = false;
        page_event(h, page, "will-destroy");
    }
    if (!page.root) return;
    page.root = 0;
    forget_canvas_subtree(*h.session->canvas_rt, root);
    page.doc.reset();
    algui_page_host_remove(h.widget, root);
    page.slots.clear();
}

void drain_outgoing(PageHost& h) {
    auto pages = std::move(h.outgoing);
    h.outgoing.clear();
    for (auto& p : pages) dispose_page(h, *p);
}

void finish_page_show(const HostPtr& h) {
    if (h->disposed || h->stack.empty()) return;
    h->changing = true;
    drain_outgoing(*h);
    h->changing = false;
    h->shown = false;
    if (!h->disposed && !h->stack.empty()) {
        auto page = h->stack.back();
        page_event(*h, *page, "did-show");
    }
}

void ALG_CALL page_shown(alg_widget host, void*) {
    if (!current) return;
    auto it = current->page_hosts.find(host);
    if (it == current->page_hosts.end()) return;
    auto h = it->second;
    if (h->changing) h->shown = true;
    else finish_page_show(h);
}

struct PageChange {
    PageHost& host;
    explicit PageChange(PageHost& h) : host(h) { h.changing = true; }
    ~PageChange() { host.changing = false; }
};

// The caller guards this host. Descendants are checked from the inside out,
// including a child's first page when the entire parent is being replaced.
bool can_leave(PageHost& h) {
    if (h.stack.empty()) return true;
    auto page = h.stack.back();
    const auto children = page->children;
    for (const auto& child : children) {
        if (!active_host(*child)) continue;
        if (child->changing) return false;
        PageChange guard(*child);
        if (!can_leave(*child) || h.disposed) return false;
    }
    return page_event(h, *page, "can-leave") && !h.disposed;
}

bool install_nested(PageHost& host, PageInstance& page) {
    if (page.design->hosts.empty()) return true;
    // Raw runtime registrations do not necessarily come through EasyCL.
    // Only check ancestors still building their initial pages.
    for (auto h = host_by_id(*host.session, host.parent); h; h = host_by_id(*host.session, h->parent)) {
        if (!h->lifecycle) break;
        if (h->lifecycle->name == page.name) return false;
    }
    auto* previous = host.lifecycle;
    host.lifecycle = &page;
    const bool ok = install_pages(*host.session, host.window, page.doc.get(), page.name.c_str(),
                                  page.design->hosts, &host, &page);
    host.lifecycle = previous;
    return ok && !host.disposed;
}

bool navigate(HostPtr h, PageAction op, const std::string& name = {}) {
    if (!h || h->disposed || h->changing) return false;
    const bool back = op == PageAction::Pop;
    auto& s = *h->session;
    auto& stack = h->stack;
    if (back && stack.size() < 2) return false;
    const auto target = back ? stack[stack.size() - 2]->name : name;
    const auto design = s.designs.find(target);
    if (design == s.designs.end() || !design->second.page) return false;
    {
        PageChange guard(*h);
        auto old = stack.empty() ? PagePtr{} : stack.back();
        if (!can_leave(*h)) return false;
        auto next = back ? stack[stack.size() - 2] : std::make_shared<PageInstance>();
        const bool create = !next->root;
        if (create) {
            next->name = target;
            next->design = &design->second;
            next->root = algui_page_host_add(h->widget);
            if (!next->root) return false;
            const auto& def = *next->design;
            // Resolve positions in the designer's coordinate space first. Fitting
            // to the live host then moves scroll content with its viewport.
            if (def.design_bounds.w > 0 && def.design_bounds.h > 0)
                alg_widget_set_bounds(next->root, &def.design_bounds);
            next->doc.reset(alg_decl_build(s.engine, next->root, def.layout.c_str()));
            auto* doc = next->doc.get();
            if (!doc || !alg_decl_ok(doc) || (!def.css.empty() && alg_decl_reapply_css(doc, def.css.c_str()) < 0)
                || !bind_design_components(s, def, doc, next->slots, h->widget)) {
                dispose_page(*h, *next);
                return false;
            }
            alg_decl_bind_commands(doc, dispatch, &s);
            if (!install_nested(*h, *next)) {
                dispose_page(*h, *next);
                return false;
            }
            next->created = true;
            page_event(*h, *next, "ready");
        }
        if (!h->disposed) page_event(*h, *next, "will-show");
        h->shown = false;
        if (h->disposed || !algui_page_host_show(h->widget, next->root, old ? h->transition : 0, h->duration, back)) {
            if (create) dispose_page(*h, *next);
            return false;
        }

        // The outgoing document and its callbacks stay alive while it is painted.
        // On interruption, the next completed transition collects both old pages.
        if (old && (op != PageAction::Push || !h->cache)) {
            h->outgoing.push_back(old);
            stack.pop_back();
            if (op == PageAction::Push) {
                auto placeholder = std::make_shared<PageInstance>();
                placeholder->name = old->name;
                stack.push_back(std::move(placeholder));
            }
        }
        if (op == PageAction::Reset) {
            auto history = std::move(stack);
            stack.clear();
            for (auto it = history.rbegin(); it != history.rend(); ++it) dispose_page(*h, **it);
        }
        if (h->disposed) return false;
        if (!back) stack.push_back(next);
        remember_host(h);
    }
    if (h->shown) finish_page_show(h);
    return true;
}

void ALG_CALL page_back(alg_widget host, void*) {
    if (!current) return;
    if (auto h = back_target(host_by_id(*current, host), true))
        navigate(h, PageAction::Pop);
}

void release_host(HostPtr h) {
    if (h->disposed) return;
    h->disposed = true;
    algui_page_host_on_back(h->widget, 0, nullptr, nullptr);
    algui_page_host_on_shown(h->widget, nullptr, nullptr);
    drain_outgoing(*h);
    while (!h->stack.empty()) {
        auto p = h->stack.back();
        h->stack.pop_back();
        dispose_page(*h, *p);
    }
    h->session->page_hosts.erase(h->widget);
    if (!h->parent) h->session->last_page_host.erase(h->window);
}

const char* page_string(yyjson_val* node, const char* key) {
    const auto* value = yyjson_get_str(yyjson_obj_get(node, key));
    return value ? value : "";
}

template <class Fn>
void with_page_host(Value* args, int count, int index, Fn fn, bool back = false) {
    const char* key = arg_cstr(args, count, index);
    std::string name = key ? key : "";
    auto rt = acquire_canvas_rt();
    if (rt) run_on_ui_sync(rt, [&] {
        auto h = find_host(*rt->session, name);
        if (back && name.empty()) h = back_target(h, false);
        if (h) fn(h);
    });
}

template <PageAction action>
void page_command(Value* out, int count, Value* args) {
    constexpr bool pop = action == PageAction::Pop;
    const auto* page = pop ? "" : arg_cstr(args, count, 0);
    bool ok = false;
    if (page) with_page_host(args, count, pop ? 0 : 1, [&](const HostPtr& h) {
        ok = navigate(h, action, page);
    }, pop);
    if (out) out->m_bool = ok;
}

void current_page(Value* out, int count, Value* args) {
    if (!out) return;
    std::string name;
    with_page_host(args, count, 0, [&](const HostPtr& h) {
        if (!h->stack.empty()) name = h->stack.back()->name;
    });
    out->m_pText = edk::host::clone_text(name);
}

void page_depth(Value* out, int count, Value* args) {
    if (!out) return;
    out->m_int = 0;
    with_page_host(args, count, 0, [&](const HostPtr& h) { out->m_int = int(h->stack.size()); });
}

void can_go_back(Value* out, int count, Value* args) {
    if (!out) return;
    out->m_bool = false;
    with_page_host(args, count, 0, [&](const HostPtr& h) { out->m_bool = h->stack.size() > 1; }, true);
}

#ifndef __E_STATIC_LIB
constexpr auto host_arg = arg("容器名", abi::sdt_text,
    "可指定窗口名.容器名或页面名.容器名。省略时使用当前容器，返回操作优先查找最内层。",
    abi::ArgState::DefaultValueEmpty);
constexpr abi::arg_info page_target_args[]{
    arg("页面", abi::sdt_text, "设计页名称，例如商品详情页"),
    host_arg
};
constexpr abi::arg_info page_host_args[]{host_arg};
#endif

} // namespace

void remember_event_host(Session& session, alg_widget host) {
    if (!host) return;
    if (auto h = host_by_id(session, host); h && active_host(*h)) remember_host(h);
}

alg_widget page_widget(Session& s, std::string_view name, const char* key) {
    auto resolve = [&](const PageHost& host) -> alg_widget {
        auto get = [key](const PageInstance& page) {
            if (key) return alg_decl_find(page.doc.get(), key);
            const alg_widget doc_root = page.doc ? alg_decl_root(page.doc.get()) : 0;
            return doc_root ? doc_root : page.root;
        };
        if (host.lifecycle && host.lifecycle->name == name) return get(*host.lifecycle);
        for (auto it = host.stack.rbegin(); it != host.stack.rend(); ++it)
            if ((*it)->name == name && (*it)->doc) return get(**it);
        return 0;
    };
    for (auto local = host_by_id(s, s.event_host); local; local = host_by_id(s, local->parent))
        if (auto w = resolve(*local)) return w;
    alg_widget found = 0;
    bool visible = false, ambiguous = false;
    for (const auto& [id, h] : s.page_hosts) {
        if (const auto w = resolve(*h)) {
            const bool active = active_host(*h) && !h->stack.empty() && h->stack.back()->name == name;
            if (found && active == visible) { ambiguous = true; continue; }
            if (visible) continue;
            visible = active;
            ambiguous = false;
            found = w;
        }
    }
    return ambiguous ? 0 : found;
}

bool bind_design_components(Session& s, const DesignedWindow& design, alg_decl_doc* doc,
                            WidgetSlots& slots, alg_widget host) {
    for (const auto& ev : design.events) {
        if (ev.widget_id.empty()) continue;
        const auto w = alg_decl_find(doc, ev.widget_id.c_str());
        if (!w) return false;
        auto slot = ev.callback;
        slot.page_host = host;
        if (slot.handler && (ev.event_key == "paint" || ev.event_key == "被重绘") &&
            alg_widget_class_name_of(w) && std::strcmp(alg_widget_class_name_of(w), ALGUI_CLASS_PAINT_BOX) == 0) {
            if (!s.canvas_rt || !bind_paint_box_widget_paint_event(*s.canvas_rt, w, slot.handler)) return false;
        } else if (!bind_widget_slot(s, slots, w, ev.event_key, slot)) return false;
    }
    return true;
}

bool allow_page_close(Session& s, alg_window win) {
#ifdef __ANDROID__
    // alg_host_back already selected the top modal window.
    if (auto h = back_target(find_host(s, {}, win), true)) {
        navigate(h, PageAction::Pop);
        return false;
    }
#endif
    std::vector<HostPtr> hosts;
    for (const auto& [_, h] : s.page_hosts)
        if (h->window == win && !h->parent && active_host(*h)) hosts.push_back(h);
    for (auto& h : hosts) {
        if (h->changing) return false;
        if (h->disposed || h->stack.empty()) continue;
        PageChange guard(*h);
        if (!can_leave(*h)) return false;
    }
    return true;
}

void release_pages(Session& s, alg_window window) {
    std::vector<HostPtr> hosts;
    for (const auto& [_, h] : s.page_hosts)
        if ((!window || h->window == window) && !h->parent) hosts.push_back(h);
    for (auto& h : hosts) release_host(h);
}

// Read once with the design. Each live page gets its own hosts and stacks.
bool read_page_configs(yyjson_val* node, bool page, PageConfigs& configs) {
    if (!yyjson_is_obj(node)) return false;
    auto add = [&](yyjson_val* spec, bool implicit) {
        auto& c = configs.emplace_back();
        if (!implicit) {
            c.name = page_string(spec, "name");
            c.key = page_string(spec, "id");
            if (c.key.empty()) c.key = c.name;
            if (c.name.empty()) c.name = c.key;
        }
        c.initial = page_string(spec, "initialPage");
        c.cache = !yyjson_is_false(yyjson_obj_get(spec, "cachePages"));
        c.automatic = !yyjson_is_false(yyjson_obj_get(spec, "autoBack"));
        c.swipe = yyjson_is_true(yyjson_obj_get(spec, "swipeBack"));
        const auto style = std::string_view(page_string(spec, "transition"));
        c.transition = style == "none" ? 0 : style == "fade" ? 2 : 1;
        auto* duration = yyjson_obj_get(spec, "duration");
        if (yyjson_is_int(duration)) c.duration = int(std::clamp<int64_t>(yyjson_get_sint(duration), 0, 5000));
    };
    auto walk = [&](auto&& self, yyjson_val* parent, int depth) -> bool {
        if (depth > 64) return false;
        size_t i, n;
        yyjson_val* child;
        yyjson_arr_foreach(yyjson_obj_get(parent, "children"), i, n, child) {
            const std::string_view tag = page_string(child, "type");
            if (tag == "page_host" || tag == ALGUI_CLASS_PAGE_HOST) {
                if (!*page_string(child, "name") && !*page_string(child, "id")) return false;
                add(child, false);
            }
            if (!self(self, child, depth + 1)) return false;
        }
        return true;
    };
    if (!walk(walk, node, 0)) return false;
    if (!page && *page_string(node, "initialPage")) add(node, true);
    return true;
}

bool install_pages(Session& s, alg_window win, alg_decl_doc* doc, const char* owner,
                   const PageConfigs& configs, PageHost* parent, PageInstance* container) {
    std::vector<HostPtr> initial;
    for (const auto& config : configs) {
        alg_widget widget = 0;
        if (!config.key.empty()) {
            widget = alg_decl_find(doc, config.key.c_str());
        } else {
            auto root = alg_window_root(win);
            auto rect = alg_widget_get_bounds(root);
            widget = alg_widget_create_ex(root, ALGUI_CLASS_PAGE_HOST, &rect);
            if (!widget) return false;
            alg_widget_set_style_number(widget, ALGUI_STYLE_FILL_PARENT, 1.0f, ALG_STYLE_ANY_STATE);
        }
        if (!widget || s.page_hosts.contains(widget)) return false;
        auto h = std::make_shared<PageHost>(config);
        h->session = &s;
        h->window = win;
        h->widget = widget;
        h->owner = *owner ? owner : "主界面";
        if (parent) {
            h->parent = parent->widget;
            h->parent_page = container->root;
            container->children.push_back(h);
        }
        s.page_hosts.emplace(widget, h);
        algui_page_host_on_back(widget, h->swipe && h->automatic, h->automatic ? page_back : nullptr, nullptr);
        algui_page_host_on_shown(widget, page_shown, nullptr);
        if (!h->initial.empty()) initial.push_back(h);
    }
    for (auto& h : initial)
        if (!navigate(h, PageAction::Push, h->initial)) return false;
    return true;
}

} // namespace algui_lib::detail

namespace {
namespace abi = edk::abi;
namespace alg = algui_lib::detail;
} // namespace

EDK_DEFINE_NAMED_RAW_CMD(Algui, 163, algui_push_page, alg::page_command<alg::PageAction::Push>,
    alg::command("进入页面", "PushPage", "将页面压入当前容器的导航栈。", abi::sdt_bool, 2, alg::page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 164, algui_pop_page, alg::page_command<alg::PageAction::Pop>,
    alg::command("返回上页", "PopPage", "返回上一个页面，已在首页或页面拒绝离开时返回假。", abi::sdt_bool, 1, alg::page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 165, algui_replace_page, alg::page_command<alg::PageAction::Replace>,
    alg::command("替换页面", "ReplacePage", "用目标页面替换栈顶，保留之前的历史。", abi::sdt_bool, 2, alg::page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 166, algui_reset_page, alg::page_command<alg::PageAction::Reset>,
    alg::command("重置页面", "ResetPage", "清空导航历史，仅保留新建的目标页面。", abi::sdt_bool, 2, alg::page_target_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 167, algui_current_page, alg::current_page,
    alg::command("取当前页面", "CurrentPage", "返回容器当前显示的页面名称。", abi::sdt_text, 1, alg::page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 168, algui_can_go_back, alg::can_go_back,
    alg::command("能否返回", "CanGoBack", "检查是否有上一页。", abi::sdt_bool, 1, alg::page_host_args))
EDK_DEFINE_NAMED_RAW_CMD(Algui, 169, algui_page_depth, alg::page_depth,
    alg::command("取页面层数", "PageDepth", "返回容器中的页面数量，含当前页面。", abi::sdt_int, 1, alg::page_host_args))
