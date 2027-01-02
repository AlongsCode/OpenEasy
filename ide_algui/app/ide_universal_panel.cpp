#include "ide_universal_document.hpp"
#include "ide_universal_designer.hpp"
#include <algui/algui_edit.h>
#include <algorithm>

namespace easycore_ide::universal {
namespace {
enum Action {
    Design, Desktop, Portrait, Landscape, Tablet, TouchSim, Arrange,
    Undo, Redo, Next, Remove, Toggle,
    Json, Css, Event, AutoSync, Format, Revert, Apply, Jump
};
constexpr const char* labels[] = {
    "设计", "桌面", "手机竖屏", "手机横屏", "平板", "触屏", "布局:自由",
    "撤销", "重做", "下个", "删除", "收起源码",
    "JSON 布局", "CSS 样式", "事件源码", "⚡实时", "格式化", "重置输入", "应用并刷新", "生成 / 查看事件"
};

void text(alg_widget w, const std::string& value) {
    if (!w) return;
    const auto* old = alg_widget_get_text(w);
    if (!old || value != old) alg_widget_set_text(w, value.c_str());
}

void set_box(alg_widget w, float x, float y, float width, float height) {
    if (!w) return;
    alg_rect b{x, y, std::max(1.f, width), std::max(1.f, height)};
    alg_widget_set_bounds(w, &b);
}

void update_status_badge(IdeApp& app) {
    auto& u = app.universal;
    if (!u.status_badge) return;
    const bool light = app.light_theme;
    if (!u.source_error.empty()) {
        text(u.status_badge, "⚠ 语法待修正");
        alg_widget_set_style_color_all(u.status_badge, ALG_STYLE_TEXT_COLOR,
            light ? alg_color{185, 28, 28, 255} : alg_color{248, 113, 113, 255});
    } else if (u.source_dirty) {
        text(u.status_badge, u.auto_sync ? "● 同步中..." : "● 未应用");
        alg_widget_set_style_color_all(u.status_badge, ALG_STYLE_TEXT_COLOR,
            light ? alg_color{180, 83, 9, 255} : alg_color{251, 191, 36, 255});
    } else {
        text(u.status_badge, u.auto_sync ? "● 已双向同步" : "● 已同步");
        alg_widget_set_style_color_all(u.status_badge, ALG_STYLE_TEXT_COLOR,
            light ? alg_color{21, 128, 61, 255} : alg_color{74, 222, 128, 255});
    }
}

void theme(IdeApp& app) {
    auto& u = app.universal;
    const bool light = app.light_theme;
    u.last_light = light;
    const alg_color ink = light ? alg_color{35, 52, 76, 255} : alg_color{219, 225, 235, 255};
    const alg_color bg = light ? alg_color{255, 255, 255, 255} : alg_color{33, 34, 38, 255};
    const alg_color panel_bg = light ? alg_color{243, 246, 251, 255} : alg_color{38, 40, 46, 255};
    const alg_color edge = light ? alg_color{209, 218, 232, 255} : alg_color{68, 70, 80, 255};
    const alg_color hover = light ? alg_color{226, 236, 252, 255} : alg_color{66, 72, 88, 255};
    const alg_color accent = alg_color{39, 101, 193, 255};
    const alg_color accent_edge = alg_color{53, 117, 214, 255};
    const alg_color accent_hover = alg_color{52, 116, 210, 255};
    const alg_color touch_accent = alg_color{16, 142, 104, 255};
    const alg_color touch_edge = alg_color{20, 165, 122, 255};

    alg_widget_set_style_color_all(u.tools, ALG_STYLE_BACKGROUND, panel_bg);
    alg_widget_set_style_color_all(u.inspector, ALG_STYLE_BACKGROUND, panel_bg);
    for (auto w : {u.source, u.dimensions, u.heading}) alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(u.source, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color_all(u.source, ALG_STYLE_BORDER_COLOR, edge);

    static_assert(std::size(labels) == std::tuple_size_v<decltype(u.actions)>);
    for (int i = 0; i < int(u.actions.size()); ++i) {
        const bool is_device = (i == Design && !u.preview) ||
                               (i == Desktop && u.preview && u.device == 1) ||
                               (i == Portrait && u.preview && u.device == 2) ||
                               (i == Landscape && u.preview && u.device == 3) ||
                               (i == Tablet && u.preview && u.device == 4);
        const bool is_touch = (i == TouchSim && u.preview && u.touch_sim);
        const bool is_autosync = (i == AutoSync && u.auto_sync);
        const bool selected = is_device || (i == Json + u.page) || (i == Apply && !u.auto_sync) ||
                              (i == Jump && u.page == 2) || is_autosync;
        const auto w = u.actions[i];
        const alg_color active_bg = is_touch ? touch_accent : accent;
        const alg_color active_edge = is_touch ? touch_edge : accent_edge;
        const bool lit = selected || is_touch;
        alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, lit ? alg_color{255, 255, 255, 255} : ink);
        alg_widget_set_style_color_all(w, ALG_STYLE_BACKGROUND, lit ? active_bg : bg);
        alg_widget_set_style_color_all(w, ALG_STYLE_BORDER_COLOR, lit ? active_edge : edge);
        alg_widget_set_style_color(w, ALG_STYLE_BACKGROUND, lit ? (is_touch ? touch_edge : accent_hover) : hover, ALG_STATE_HOVER);
    }

    // 动态展示当前窗口布局模式
    Layout tree(u.json);
    const std::string mode = tree.valid() ? layout_mode_of(tree.window, true) : "free";
    std::string arrange_lbl = "布局:自由";
    if (mode == "column") arrange_lbl = "布局:纵向";
    else if (mode == "row") arrange_lbl = "布局:横向";
    else if (mode == "grid") arrange_lbl = "布局:网格";
    else if (mode == "anchor") arrange_lbl = "布局:锚点";
    text(u.actions[Arrange], arrange_lbl);
    text(u.actions[Toggle], u.collapsed ? "显示源码" : "收起源码");
    text(u.actions[TouchSim], (u.preview && u.touch_sim) ? "触屏:开" : "触屏");
    text(u.actions[AutoSync], u.auto_sync ? "⚡实时" : "手动");
    update_status_badge(app);
}

void cancel_sync_timer(IdeApp& app) {
    if (app.universal.sync_timer != 0 && app.engine != 0) {
        alg_timer_cancel(app.engine, app.universal.sync_timer);
        app.universal.sync_timer = 0;
    }
}

void ALG_CALL auto_sync_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    app->universal.sync_timer = 0;
    if (!using_universal(*app) || !app->universal.auto_sync || !app->universal.source_dirty) return;
    (void)apply_source(*app, /*silent=*/true);
}

void invoke(IdeApp& app, int action) {
    auto& u = app.universal;
    if (action == Revert) {
        cancel_sync_timer(app);
        u.source_dirty = false;
        u.source_error.clear();
        u.source_base.clear();
        refresh_source(app);
        update_status_badge(app);
        return;
    }
    if (action == AutoSync) {
        u.auto_sync = !u.auto_sync;
        cancel_sync_timer(app);
        theme(app);
        if (u.auto_sync && u.source_dirty) (void)apply_source(app, /*silent=*/true);
        show_ide_toast(app, u.auto_sync ? "已开启 JSON/CSS 实时双向同步" : "已切换为手动应用源码");
        return;
    }
    if (action == Format) {
        if (u.page == 0) {
            const auto* raw = alg_widget_get_text(u.source);
            Layout tree(raw ? raw : "");
            if (!tree.valid()) {
                u.source_error = tree.error;
                update_status_badge(app);
                show_ide_toast(app, tree.error);
                return;
            }
            const std::string pretty = tree.serialize();
            u.source_syncing = true;
            text(u.source, pretty);
            u.source_syncing = false;
            u.source_error.clear();
            u.source_dirty = (pretty != u.source_base);
            if (u.source_dirty) (void)apply_source(app, /*silent=*/false);
            else update_status_badge(app);
        }
        return;
    }
    if (action == TouchSim) {
        toggle_touch_sim(app);
        return;
    }
    if (action == Apply) {
        cancel_sync_timer(app);
        if (!apply_source(app, /*silent=*/false)) return;
        u.bounds = {};
        sync(app);
        return;
    }
    if (!apply_source(app, /*silent=*/false)) return;
    const auto index = app.selected_live_unit;
    switch (action) {
    case Design: preview(app, 0); break;
    case Desktop: preview(app, 1); break;
    case Portrait: preview(app, 2); break;
    case Landscape: preview(app, 3); break;
    case Tablet: preview(app, 4); break;
    case Arrange: arrange(app); break;
    case Undo: designer_undo_cmd(app); break;
    case Redo: designer_redo_cmd(app); break;
    case Toggle:
        u.collapsed = !u.collapsed;
        u.bounds = {};
        sync(app);
        break;
    case Json: case Css: case Event:
        u.page = action - Json;
        u.source_error.clear();
        theme(app);
        refresh_source(app);
        if (u.page == 0) highlight_selected_in_source(app);
        break;
    case Jump: open_default_unit_event(app, index); break;
    case Next:
        if (u.units.size() > 1) select_designer_units(app, {index % (u.units.size() - 1) + 1});
        break;
    case Remove: delete_selected_designer_units(app); break;
    }
}

void ALG_CALL clicked(alg_widget w, void* user) {
    auto& app = *static_cast<IdeApp*>(user);
    const auto& buttons = app.universal.actions;
    auto it = std::ranges::find(buttons, w);
    if (it != buttons.end()) invoke(app, int(it - buttons.begin()));
}
} // namespace

void schedule_auto_sync(IdeApp& app) {
    auto& u = app.universal;
    cancel_sync_timer(app);
    if (!u.auto_sync || !app.engine || u.page == 2) return;
    u.sync_timer = alg_timer_start(app.engine, 350, 0, auto_sync_timer_cb, &app);
}

void highlight_selected_in_source(IdeApp& app) {
    auto& u = app.universal;
    if (!u.source || u.page != 0 || u.source_dirty || u.collapsed) return;
    const auto index = app.selected_live_unit;
    if (index == 0 || index >= u.ids.size() || u.ids[index].empty()) return;
    int32_t start = 0, end = 0;
    if (locate_node_in_json(u.source_base, u.ids[index], start, end)) {
        algui_edit_box_set_selection(u.source, start, end);
    }
}

void create_panel(IdeApp& app) {
    auto& u = app.universal;
    alg_rect box{0, 0, 1, 1};
    u.tools = alg_container_create(app.universal.canvas, &box);
    u.inspector = alg_container_create(app.universal.canvas, &box);
    alg_widget_set_clip_children(u.tools, 1);
    alg_widget_set_clip_children(u.inspector, 1);
    for (int i = 0; i < int(u.actions.size()); ++i) {
        auto& w = u.actions[i];
        w = alg_button_create(i <= Toggle ? u.tools : u.inspector, &box, labels[i]);
        alg_widget_set_font_size(w, 12);
        alg_widget_set_style_number(w, ALG_STYLE_BORDER_RADIUS, 4, ALG_STYLE_ANY_STATE);
        alg_widget_on_click(w, clicked, &app);
    }
    u.dimensions = alg_label_create(u.tools, &box, "");
    u.heading = alg_label_create(u.inspector, &box, "");
    u.status_badge = alg_label_create(u.inspector, &box, "● 已双向同步");
    for (auto label : {u.dimensions, u.heading, u.status_badge}) {
        alg_widget_set_font_size(label, 12);
        alg_widget_set_text_align(label, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    }
    alg_widget_set_text_align(u.status_badge, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    u.source = alg_widget_create_ex(u.inspector, ALGUI_CLASS_EDIT_BOX, &box);
    alg_widget_set_font_family(u.source, "Consolas");
    alg_widget_set_font_size(u.source, 13);
    algui_edit_box_set_multiline(u.source, 1);
    alg_widget_set_style_number(u.source, ALGUI_STYLE_WORD_WRAP, 1, ALG_STYLE_ANY_STATE);
    algui_edit_box_on_change(u.source, [](alg_widget w, void* user) {
        auto& app = *static_cast<IdeApp*>(user);
        auto& u = app.universal;
        if (u.source_syncing || u.page == 2) return;
        auto* raw = alg_widget_get_text(w);
        const std::string cur = raw ? raw : "";
        u.source_dirty = (u.source_base != cur);
        u.source_error.clear();
        if (u.source_dirty) {
            mark_active_form_tab_unsaved(app);
            schedule_auto_sync(app);
        } else {
            cancel_sync_timer(app);
        }
        alg_widget_set_enabled(u.actions[Revert], u.source_dirty);
        update_status_badge(app);
    }, &app);
}

alg_rect layout_panel(IdeApp& app, alg_rect b) {
    auto& u = app.universal;
    theme(app);
    const float y = b.y + 5, right = b.x + b.w - 8;
    set_box(u.tools, b.x, b.y, b.w, 36);
    float x = b.x + 8;
    const auto width_of = [](int i) -> float {
        switch (i) {
        case Design: case Desktop: case Tablet: case Undo: case Redo: case Next: case Remove: return 46.f;
        case TouchSim: return 56.f;
        case Portrait: case Landscape: return 64.f;
        case Arrange: return 74.f;
        default: return 66.f;
        }
    };
    for (auto i : {Design, Desktop, Portrait, Landscape, Tablet, TouchSim, Arrange, Undo, Redo, Next, Remove}) {
        const float width = width_of(i);
        if (i == TouchSim || i == Arrange || i == Undo || i == Next) x += 6;
        const bool show = x + width < right - 82;
        alg_widget_set_visible(u.actions[i], show);
        if (show) {
            set_box(u.actions[i], x, y, width, 26);
            x += width + 3;
        }
    }
    set_box(u.actions[Toggle], right - 74, y, 74, 26);
    alg_widget_set_visible(u.dimensions, right - x > 140);
    set_box(u.dimensions, x + 8, y, right - x - 86, 26);

    b.y += 36;
    b.h = std::max(1.f, b.h - 36);
    const auto min_work = u.device == 3 ? 640.f : 260.f;
    const bool show = !u.collapsed && b.w >= min_work + 280 && b.h >= 164;
    alg_widget_set_visible(u.inspector, show);
    alg_widget_set_enabled(u.actions[Toggle], b.w >= min_work + 280 && b.h >= 164);
    if (!show) return b;

    const float width = std::clamp(std::round(b.w * .38f), 278.f, std::min(480.f, b.w - min_work - 16));
    const float left = right - width;
    b.w -= width + 16;
    set_box(u.inspector, left, b.y, width, b.h);
    const float tab_width = (width - 8) / 3;
    for (int i = 0; i < 3; ++i)
        set_box(u.actions[Json + i], left + i * (tab_width + 4), b.y + 4, tab_width, 26);

    // 标题 + 同步状态徽章 + ⚡实时 开关
    const float auto_w = 54.f;
    const float badge_w = 96.f;
    set_box(u.heading, left + 4, b.y + 33, std::max(40.f, width - auto_w - badge_w - 14), 24);
    set_box(u.status_badge, left + width - auto_w - badge_w - 6, b.y + 33, badge_w, 24);
    set_box(u.actions[AutoSync], left + width - auto_w, b.y + 33, auto_w, 24);

    set_box(u.source, left, b.y + 60, width, b.h - 98);
    const float third = (width - 10) / 3;
    set_box(u.actions[Format], left, b.y + b.h - 33, third, 26);
    set_box(u.actions[Revert], left + third + 5, b.y + b.h - 33, third, 26);
    set_box(u.actions[Apply],  left + (third + 5) * 2, b.y + b.h - 33, width - (third + 5) * 2, 26);
    set_box(u.actions[Jump], left, b.y + b.h - 33, width, 26);
    return b;
}

void refresh_source(IdeApp& app) {
    auto& u = app.universal;
    if (!u.source || u.source_syncing) return;
    const auto index = app.selected_live_unit < u.units.size() ? app.selected_live_unit : 0;
    const bool can_edit = !app.safe_view_only && !is_debug_readonly(app) && !u.preview;
    const bool events = u.page == 2;
    const auto box = u.view ? alg_widget_get_bounds(u.view) : alg_rect{0, 0, float(app.form_w), float(app.form_h)};
    std::string dim = std::to_string(int(box.w)) + " × " + std::to_string(int(box.h));
    if (u.preview) {
        if (u.device == 2) dim += " · 手机竖屏";
        else if (u.device == 3) dim += " · 手机横屏";
        else if (u.device == 4) dim += " · 平板";
        else dim += " · 桌面预览";
        if (u.touch_sim) dim += " · 触屏";
    }
    text(u.dimensions, dim);
    const auto title = index ? u.units[index].name + " · " + u.units[index].type_name : app.form_title + " · 窗口";
    text(u.heading, !u.source_error.empty() ? u.source_error : title);
    {
        Layout lt(u.json);
        const std::string mode = lt.valid() ? layout_mode_of(lt.window, true) : "free";
        std::string arrange_lbl = "布局:自由";
        if (mode == "column") arrange_lbl = "布局:纵向";
        else if (mode == "row") arrange_lbl = "布局:横向";
        else if (mode == "grid") arrange_lbl = "布局:网格";
        else if (mode == "anchor") arrange_lbl = "布局:锚点";
        text(u.actions[Arrange], arrange_lbl);
    }
    update_status_badge(app);

    for (auto i : {Undo, Redo, Arrange, Next, Remove})
        alg_widget_set_enabled(u.actions[i], can_edit && (i != Remove || index != 0));
    alg_widget_set_visible(u.actions[Format], !events && u.page == 0);
    for (auto i : {Revert, Apply}) alg_widget_set_visible(u.actions[i], !events);
    alg_widget_set_visible(u.actions[Jump], events);
    alg_widget_set_visible(u.actions[AutoSync], !events);
    alg_widget_set_enabled(u.actions[Format], can_edit && u.page == 0);
    alg_widget_set_enabled(u.actions[Revert], can_edit && u.source_dirty);
    alg_widget_set_enabled(u.actions[Apply], can_edit);
    algui_edit_box_set_readonly(u.source, !can_edit || events);
    if (u.source_dirty) return;

    std::string value;
    if (events) {
        const auto options = unit_events(app, index);
        const bool has_event = !options.empty();
        alg_widget_set_enabled(u.actions[Jump], can_edit && has_event);
        if (!has_event) {
            value = "当前组件暂无交互事件，可选中按钮、编辑框、开关、滑块条等组件查看事件。";
        } else {
            value = "事件：" + options.front().name + "\n双击组件或点击下方「生成 / 查看事件」创建处理子程序。";
            if (options.front().handled) {
                const auto name = core::event_handler_name(u.units[index].name, options.front().name);
                const auto source = active_form_assembly_source_utf8(app);
                const auto start = declaration(source, name);
                if (start != source.npos) {
                    const auto end = source.find("\n.子程序", start + 1);
                    value = trim(source.substr(start, end - start));
                }
            }
        }
    } else {
        value = u.page == 0 ? u.json : u.css;
    }
    if (value == u.source_base && alg_widget_get_text(u.source) && value == alg_widget_get_text(u.source)) return;
    u.source_syncing = true;
    text(u.source, value);
    u.source_base = std::move(value);
    u.source_syncing = false;
    if (u.page == 0) highlight_selected_in_source(app);
}

bool apply_source(IdeApp& app, bool silent) {
    auto& u = app.universal;
    if (!u.source_dirty) return true;
    if (u.source_base != (u.page == 0 ? u.json : u.css)) {
        if (!silent) show_ide_toast(app, "布局或样式已在别处修改，请复制当前输入后重置");
        return false;
    }
    const auto* raw = alg_widget_get_text(u.source);
    const std::string value = raw ? raw : "";
    const auto selected = app.selected_live_unit < u.ids.size() ? u.ids[app.selected_live_unit] : std::string{};
    const int32_t saved_caret = algui_edit_box_caret(u.source);

    // 实时 CSS 热更新：原地差量应用样式表，不销毁重建画布控件、不丢焦点！
    if (u.page == 1 && u.doc && silent) {
        const auto* form = active_form(app);
        if (!form) return false;
        auto* style = eobjparse::universal::style(app.project_doc.raw.resource, *form);
        if (!style || style->decodedValue.text != u.css ||
            std::ranges::any_of(app.doc_list, [](const auto& t) { return t.key == "code:constants" && t.dirty; }))
            return false;
        if (alg_decl_reapply_css(u.doc, value.c_str()) < 0) {
            const char* diag = alg_decl_diagnostics(u.doc);
            u.source_error = (diag && *diag) ? std::string(diag) : "CSS 样式语法有误";
            text(u.heading, u.source_error);
            update_status_badge(app);
            return false;
        }
        u.css = value;
        u.source_base = value;
        u.source_dirty = false;
        u.source_error.clear();
        style->decodedValue.text = value;
        style->rawBody.clear();
        style->rawValue.clear();
        refresh_constants(app);
        app.project_doc.dirty = true;
        mark_active_form_tab_unsaved(app);
        alg_widget_set_enabled(u.actions[Revert], 0);
        alg_widget_invalidate(app.universal.canvas);
        text(u.heading, app.selected_live_unit && app.selected_live_unit < u.units.size()
            ? u.units[app.selected_live_unit].name + " · " + u.units[app.selected_live_unit].type_name
            : app.form_title + " · 窗口");
        update_status_badge(app);
        return true;
    }

    if (u.page == 0) {
        Layout probe(value);
        if (!probe.valid()) {
            u.source_error = probe.error;
            text(u.heading, u.source_error);
            update_status_badge(app);
            return false;
        }
    }

    u.source_dirty = false;
    u.source_error.clear();
    const bool ok = u.page == 0 ? commit(app, value, "修改 JSON 布局") : commit(app, u.json, "修改 CSS 样式", &value);
    if (!ok) {
        u.source_dirty = true;
        u.source_error = "应用失败，请检查输入";
        text(u.heading, u.source_error);
        update_status_badge(app);
        return false;
    }
    const auto it = std::ranges::find(u.ids, selected);
    const size_t next_sel = (it != u.ids.end()) ? size_t(it - u.ids.begin()) : 0u;
    if (silent) {
        // 实时同步时保持编辑器焦点和光标位置，不打断用户连续敲代码
        app.selected_live_unit = next_sel;
        populate_fne_property_grid(app, next_sel);
        alg_widget_set_focus(u.source);
        algui_edit_box_set_caret(u.source, saved_caret);
    } else {
        select_designer_units(app, {next_sel});
    }
    update_status_badge(app);
    return true;
}

void refresh_theme(IdeApp& app) {
    auto& u = app.universal;
    if (!u.tools && !u.inspector) return;
    theme(app);
    if (u.overlay) {
        sync_designer_scrollbars(u.overlay);
        alg_widget_invalidate(u.overlay);
    }
    if (u.tools) alg_widget_invalidate(u.tools);
    if (u.inspector) alg_widget_invalidate(u.inspector);
    if (u.canvas) alg_widget_invalidate(u.canvas);
}

} // namespace easycore_ide::universal
