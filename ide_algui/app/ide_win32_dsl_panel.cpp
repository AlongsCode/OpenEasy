#include "ide_app.hpp"
#include "ide_designer_provider.hpp"
#include "ide_core/ide_ez_project_io.hpp"

#include <algui/algui_edit.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

namespace {

constexpr float kDslExpandedW = 344.0f;
constexpr float kDslCollapsedW = 30.0f;

struct DslPanelSyncMeta {
    uint32_t  last_form_id = 0;
    int32_t   last_form_index = -1;
    uint64_t  last_content_rev = 0;
    bool      has_synced = false;
    alg_timer refresh_timer = 0;
};

std::unordered_map<alg_widget, DslPanelSyncMeta> g_dsl_sync_meta;

void cancel_dsl_refresh_timer(IdeApp& app, alg_widget page) {
    auto it = g_dsl_sync_meta.find(page);
    if (it != g_dsl_sync_meta.end() && it->second.refresh_timer && app.engine) {
        alg_timer_cancel(app.engine, it->second.refresh_timer);
        it->second.refresh_timer = 0;
    }
}

void style_dsl_btn(alg_widget btn, bool lt, bool primary) {
    if (!btn) return;
    alg_color bg{}, hbg{}, pbg{}, fg{}, bd{};
    if (primary) {
        bg  = lt ? alg_color{86, 73, 176, 255}  : alg_color{113, 96, 232, 255};
        hbg = lt ? alg_color{100, 87, 191, 255} : alg_color{130, 115, 238, 255};
        pbg = lt ? alg_color{67, 55, 148, 255}  : alg_color{93, 77, 214, 255};
        fg  = {255, 255, 255, 255};
        bd  = lt ? alg_color{73, 61, 158, 255}  : alg_color{145, 132, 238, 255};
    } else {
        bg  = lt ? alg_color{255, 255, 255, 255} : alg_color{46, 46, 50, 255};
        hbg = lt ? alg_color{239, 239, 246, 255} : alg_color{58, 58, 64, 255};
        pbg = lt ? alg_color{226, 226, 236, 255} : alg_color{38, 38, 42, 255};
        fg  = lt ? alg_color{30, 30, 36, 255}    : alg_color{224, 224, 228, 255};
        bd  = lt ? alg_color{198, 198, 208, 255} : alg_color{68, 68, 76, 255};
    }
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void cancel_dsl_sync_timer(IdeApp& app, Win32DslPanel& d) {
    if (d.sync_timer && app.engine) {
        alg_timer_cancel(app.engine, d.sync_timer);
        d.sync_timer = 0;
    }
}

void prune_closed_dsl_panels(IdeApp& app) {
    auto* ds = find_designer_subsystem(app);
    if (!ds) return;
    for (auto it = ds->win32_dsl_panels.begin(); it != ds->win32_dsl_panels.end(); ) {
        const alg_widget pg = it->first;
        bool alive = (pg == app.form_page);
        if (!alive) {
            for (const auto& t : app.doc_list) {
                if (t.page == pg) { alive = true; break; }
            }
        }
        if (!alive) {
            cancel_dsl_sync_timer(app, it->second);
            cancel_dsl_refresh_timer(app, pg);
            g_dsl_sync_meta.erase(pg);
            it = ds->win32_dsl_panels.erase(it);
        } else {
            ++it;
        }
    }
}

Win32DslPanel* active_dsl_panel(IdeApp& app) {
    prune_closed_dsl_panels(app);
    auto* ds = find_designer_subsystem(app);
    if (!ds) return nullptr;
    alg_widget page = app.form_page;
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form &&
        app.doc_list[static_cast<size_t>(sel)].page != 0) {
        page = app.doc_list[static_cast<size_t>(sel)].page;
    }
    auto it = ds->win32_dsl_panels.find(page);
    return it == ds->win32_dsl_panels.end() ? nullptr : &it->second;
}

Win32DslPanel* find_dsl_panel_by_widget(IdeApp& app, alg_widget w) {
    if (auto* ds = find_designer_subsystem(app)) {
        for (auto& [_, d] : ds->win32_dsl_panels) {
            if (w == d.editor || w == d.btn_toggle || w == d.btn_apply || w == d.btn_revert || w == d.host) {
                return &d;
            }
        }
    }
    return active_dsl_panel(app);
}

void update_dsl_status_ui(IdeApp& app, Win32DslPanel& d, const std::string& err_msg = {}, bool typing = false) {
    if (!d.status_lbl) return;
    const bool lt = app.light_theme;
    if (!err_msg.empty()) {
        alg_widget_set_text(d.status_lbl, typing ? "● 待补全" : "✗ 语法有误");
        alg_widget_set_style_color_all(
            d.status_lbl, ALG_STYLE_TEXT_COLOR,
            typing ? (lt ? alg_color{176, 108, 0, 255} : alg_color{242, 201, 125, 255})
                   : (lt ? alg_color{196, 36, 48, 255} : alg_color{244, 139, 168, 255}));
    } else if (d.dirty) {
        alg_widget_set_text(d.status_lbl, "● 未应用");
        alg_widget_set_style_color_all(
            d.status_lbl, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{176, 108, 0, 255} : alg_color{242, 201, 125, 255});
    } else {
        alg_widget_set_text(d.status_lbl, "● 已同步");
        alg_widget_set_style_color_all(
            d.status_lbl, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{24, 128, 68, 255} : alg_color{118, 216, 144, 255});
    }
    if (d.btn_revert) alg_widget_set_enabled(d.btn_revert, d.dirty ? 1 : 0);
}

void apply_dsl_collapse_layout(IdeApp& app, Win32DslPanel& d) {
    if (!d.host) return;
    const bool exp = !d.collapsed;
    algui::layout_item(d.host).width(exp ? kDslExpandedW : kDslCollapsedW);
    // 展开态保持与初始布局一致（上 0、右 6、下 8、左 6），不能在收起/展开后把顶部内边距又加回来
    if (exp) algui::Column(d.host).padding(0.0f, 6.0f, 8.0f, 6.0f);
    else algui::Column(d.host).padding(4.0f, 6.0f);
    if (d.title_lbl) alg_widget_set_visible(d.title_lbl, exp ? 1 : 0);
    if (d.status_lbl) alg_widget_set_visible(d.status_lbl, exp ? 1 : 0);
    if (d.btn_apply) alg_widget_set_visible(d.btn_apply, exp ? 1 : 0);
    if (d.btn_revert) alg_widget_set_visible(d.btn_revert, exp ? 1 : 0);
    if (d.header_sep) alg_widget_set_visible(d.header_sep, exp ? 1 : 0);
    if (d.editor) alg_widget_set_visible(d.editor, exp ? 1 : 0);
    if (d.btn_toggle) {
        alg_widget_set_text(d.btn_toggle, exp ? "›" : "‹");
        algui_tooltip_attach(d.btn_toggle, exp ? "收起 .ui.ez 源码栏" : "展开 .ui.ez 源码栏");
    }
    if (d.page) {
        algui_layout_apply(d.page);
        alg_widget_invalidate(d.page);
    }
    if (alg_widget c = active_designer_canvas(app)) {
        sync_designer_scrollbars(c);
        alg_widget_invalidate(c);
    }
}

// 从实时 FNE 宿主采集每个控件最有用的可读属性，让 .ui.ez 与左侧属性表保持同名同值
bool should_emit_fne_prop(const FnePropertyItem& p) {
    if (p.index < 8) return false; // 0..7 是左边/顶边/宽度/高度/标记/可视/禁止/鼠标指针
    if (p.is_readonly) return false;
    if (p.value_utf8.empty()) return false;
    using PK = edk::abi::PropertyKind;
    switch (p.kind) {
        case PK::Text:
        case PK::EditPickText:
            return true;
        case PK::Bool:
            return p.name == "是否允许多行" || p.name == "选中" || p.name == "默认按钮" ||
                   p.name == "文件必须存在" || p.name == "文件覆盖提示" ||
                   p.name == "最大化按钮" || p.name == "最小化按钮";
        case PK::PickInt:
        case PK::PickText:
            return p.name == "边框" || p.name == "位置" || p.name == "滚动条" ||
                   p.name == "对齐方式" || p.name == "输入方式" || p.name == "类型";
        default:
            return false;
    }
}

std::vector<core::Win32UnitPropList> collect_live_fne_props(IdeApp& app, size_t unit_count) {
    std::vector<core::Win32UnitPropList> out(unit_count);
    if (!app.fne_host.core_loaded()) return out;
    const auto& lu = app.fne_host.live_units();
    const size_t n = std::min(unit_count, lu.size());
    if (n == 0u) return out;
    if (app.fne_host.is_bridged()) {
        std::vector<size_t> indices(n);
        for (size_t ui = 0; ui < n; ++ui) indices[ui] = ui;
        std::vector<std::vector<FnePropertyItem>> batch;
        if (app.fne_host.read_units_properties_batch(indices, batch) && batch.size() == n) {
            for (size_t ui = 0; ui < n; ++ui) {
                for (const auto& p : batch[ui]) {
                    if (!should_emit_fne_prop(p)) continue;
                    out[ui].emplace_back(p.name, p.value_utf8);
                }
            }
            return out;
        }
    }
    for (size_t ui = 0; ui < n; ++ui) {
        std::vector<FnePropertyItem> props;
        if (!app.fne_host.read_unit_properties(ui, props)) continue;
        for (const auto& p : props) {
            if (!should_emit_fne_prop(p)) continue;
            out[ui].emplace_back(p.name, p.value_utf8);
        }
    }
    return out;
}

void apply_editor_dsl_to_form(IdeApp& app, Win32DslPanel& d, bool silent_auto) {
    if (!d.editor || !app.project_doc.loaded) return;
    if (app.safe_view_only || is_debug_readonly(app)) {
        if (!silent_auto) show_ide_toast(app, "当前工程处于只读或调试状态，无法修改窗体源码", 1);
        return;
    }
    const auto fi = static_cast<size_t>(std::max(0, app.active_form_index));
    if (fi >= app.project_doc.raw.resource.forms.size()) return;

    const char* raw = alg_widget_get_text(d.editor);
    const std::string text = raw ? raw : "";

    // 先把当前设计器里未提交的拖拽/属性同步到文档，保证未改动的控件保留原始二进制属性
    (void)active_designer(app).flush_to_doc(app);
    core::DesignerFormState before_st;
    const bool has_before = !silent_auto && capture_current_designer_state(app, "应用 .ui.ez 源码", before_st);

    const auto backup_form = app.project_doc.raw.resource.forms[fi];
    std::vector<std::pair<std::string, core::Win32UnitPropList>> fne_props;
    std::string err;
    if (!core::apply_win32_form_ui_dsl(app.project_doc, fi, text, app.sdk_meta, err, &fne_props)) {
        app.project_doc.raw.resource.forms[fi] = backup_form;
        update_dsl_status_ui(app, d, err, silent_auto);
        if (!silent_auto) show_ide_toast(app, "应用 .ui.ez 失败: " + err, 2);
        return;
    }

    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);

    const auto& form = app.project_doc.raw.resource.forms[fi];
    if (!form.units.empty()) {
        app.form_w = std::max<int32_t>(120, form.units.front().width);
        app.form_h = std::max<int32_t>(100, form.units.front().height);
    }
    app.form_title = form.name;

    if (app.fne_host.core_loaded()) {
        const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
        std::string ferr;
        app.fne_host.set_grid_options(app.show_grid,
                                      std::clamp(app.general_settings.grid_width, 2, 64),
                                      std::clamp(app.general_settings.grid_height, 2, 64));
        if (app.fne_host.load_form_from_project(nh, form, ferr) && !fne_props.empty()) {
            const auto& units = app.fne_host.live_units();
            std::unordered_map<std::string, size_t> name_to_idx;
            name_to_idx.reserve(units.size());
            for (size_t ui = 0; ui < units.size(); ++ui) {
                name_to_idx.try_emplace(units[ui].name, ui);
            }
            std::vector<std::pair<size_t, size_t>> matched_targets;
            std::vector<size_t> batch_indices;
            matched_targets.reserve(fne_props.size());
            batch_indices.reserve(fne_props.size());
            for (size_t pi = 0; pi < fne_props.size(); ++pi) {
                const auto& uname = fne_props[pi].first;
                size_t uidx = std::string::npos;
                if (auto it = name_to_idx.find(uname); it != name_to_idx.end()) {
                    uidx = it->second;
                } else if (!units.empty() && uname == form.name) {
                    uidx = 0;
                }
                if (uidx != std::string::npos) {
                    matched_targets.emplace_back(pi, uidx);
                    batch_indices.push_back(uidx);
                }
            }
            std::vector<std::vector<FnePropertyItem>> batch_props;
            const bool have_batch = !batch_indices.empty() && app.fne_host.is_bridged() &&
                                    app.fne_host.read_units_properties_batch(batch_indices, batch_props) &&
                                    batch_props.size() == batch_indices.size();

            size_t applied_cnt = 0;
            for (size_t mi = 0; mi < matched_targets.size(); ++mi) {
                const auto& kv_list = fne_props[matched_targets[mi].first].second;
                const size_t uidx = matched_targets[mi].second;
                std::vector<FnePropertyItem> fallback_props;
                const std::vector<FnePropertyItem>* props_ptr = nullptr;
                if (have_batch) {
                    props_ptr = &batch_props[mi];
                } else {
                    if (!app.fne_host.read_unit_properties(uidx, fallback_props)) continue;
                    props_ptr = &fallback_props;
                }
                const auto& props = *props_ptr;
                for (const auto& [pk, pv] : kv_list) {
                    auto find_p = [&](const std::string& want) -> const FnePropertyItem* {
                        for (const auto& p : props) {
                            if (p.name == want) return &p;
                        }
                        return nullptr;
                    };
                    const FnePropertyItem* target = find_p(pk);
                    if (!target && pk == "内容") target = find_p("标题");
                    if (!target && pk == "标题") target = find_p("内容");
                    if (!target || target->value_utf8 == pv) continue;
                    std::string tip;
                    bool rec = false;
                    if (app.fne_host.set_unit_property(uidx, target->index, pv, 0u, &tip, &rec)) {
                        ++applied_cnt;
                    }
                }
            }
            if (applied_cnt > 0) {
                std::vector<core::FormUnitSnapshot> snaps;
                if (app.fne_host.export_form_snapshot(snaps) && !snaps.empty()) {
                    std::string serr;
                    (void)core::sync_form_units_to_project(app.project_doc, fi, snaps, serr);
                }
            }
        }
    }

    if (silent_auto) {
        // 自动实时同步保留用户正在输入的文本与光标，只更新画布与状态徽章
        cancel_dsl_refresh_timer(app, d.page);
        d.last_dsl = text;
        d.dirty = false;
        d.syncing = true;
        sync_native_form(app);
        populate_program_tree(app);
        refresh_prop_target_combo(app, app.selected_live_unit);
        d.syncing = false;
        auto& meta = g_dsl_sync_meta[d.page];
        meta.last_form_id = app.fne_host.is_bridged() ? app.fne_host.active_form_id() : 0u;
        meta.last_form_index = app.active_form_index;
        meta.last_content_rev = app.fne_host.active_form_content_revision();
        meta.has_synced = true;
        update_dsl_status_ui(app, d);
    } else {
        cancel_dsl_refresh_timer(app, d.page);
        d.dirty = false;
        sync_native_form(app);
        populate_program_tree(app);
        refresh_prop_target_combo(app, 0);
        sync_win32_dsl_panel(app, true);
        show_ide_toast(app, "已将 .ui.ez 源码同步到窗体设计器", 0);
    }
}

void ALG_CALL dsl_auto_sync_cb(alg_engine, alg_timer tid, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    auto* ds = find_designer_subsystem(*app);
    if (!ds) return;
    for (auto& [_, d] : ds->win32_dsl_panels) {
        if (d.sync_timer == tid) {
            d.sync_timer = 0;
            if (d.dirty && !d.collapsed && active_dsl_panel(*app) == &d) {
                apply_editor_dsl_to_form(*app, d, true);
            }
            return;
        }
    }
}

void schedule_dsl_auto_sync(IdeApp& app, Win32DslPanel& d) {
    cancel_dsl_sync_timer(app, d);
    if (!app.engine) return;
    // 500ms 防抖：类似 XAML 实时预览，输入停顿后自动应用有效改动，不拖慢打字
    d.sync_timer = alg_timer_start(app.engine, 500, 0, &dsl_auto_sync_cb, &app);
}

bool build_live_form_preview_and_props(IdeApp& app, size_t form_idx,
                                       eobjparse::sections::Form& out_form,
                                       std::vector<core::Win32UnitPropList>& out_props) {
    out_props.clear();
    if (!app.project_doc.loaded || form_idx >= app.project_doc.raw.resource.forms.size()) return false;
    out_form = app.project_doc.raw.resource.forms[form_idx];

    if (app.fne_host.core_loaded() && !app.fne_host.live_units().empty()) {
        const uint32_t expect_fid = out_form.id ? out_form.id : (0x52010001u + static_cast<uint32_t>(form_idx));
        if (!app.fne_host.is_bridged() || app.fne_host.active_form_id() == expect_fid) {
            std::vector<core::FormUnitSnapshot> snaps;
            std::vector<core::Win32UnitPropList> raw_props;
            bool got_batched = false;
            if (app.fne_host.is_bridged() &&
                app.fne_host.export_dsl_snapshot(snaps, raw_props) &&
                !snaps.empty() && snaps.size() == raw_props.size()) {
                got_batched = true;
            } else if (!app.fne_host.export_form_snapshot(snaps) || snaps.empty()) {
                snaps.clear();
            }

            if (!snaps.empty()) {
                if (snaps[0].width <= 0) snaps[0].width = app.form_w;
                if (snaps[0].height <= 0) snaps[0].height = app.form_h;
                std::unordered_map<uint32_t, size_t> snap_idx_by_id;
                if (got_batched) {
                    snap_idx_by_id.reserve(snaps.size());
                    for (size_t i = 0; i < snaps.size(); ++i) {
                        snap_idx_by_id.try_emplace(snaps[i].id, i);
                    }
                }
                core::IdeProjectDoc tmp_doc;
                tmp_doc.loaded = true;
                tmp_doc.raw.resource.forms.push_back(out_form);
                std::string serr;
                if (core::sync_form_units_to_project(tmp_doc, 0, snaps, serr)) {
                    out_form = std::move(tmp_doc.raw.resource.forms[0]);
                }
                if (got_batched) {
                    out_props.resize(out_form.units.size());
                    for (size_t ui = 0; ui < out_form.units.size(); ++ui) {
                        if (auto it = snap_idx_by_id.find(out_form.units[ui].id); it != snap_idx_by_id.end()) {
                            out_props[ui] = std::move(raw_props[it->second]);
                        }
                    }
                    return true;
                }
            }
        }
    }
    out_props = collect_live_fne_props(app, out_form.units.size());
    return true;
}

void run_sync_win32_dsl_panel_now(IdeApp& app, Win32DslPanel& d, DslPanelSyncMeta& meta, bool force) {
    if (!d.host || !d.editor || d.syncing) return;
    if ((d.collapsed || d.dirty) && !force) return;

    const auto fi = static_cast<size_t>(std::max(0, app.active_form_index));
    eobjparse::sections::Form preview_form;
    std::vector<core::Win32UnitPropList> live_props;
    if (!build_live_form_preview_and_props(app, fi, preview_form, live_props)) return;

    std::string dsl, err;
    if (!core::format_win32_form_to_ui_dsl(preview_form, app.sdk_meta, dsl, err, &live_props)) return;

    meta.last_form_id = app.fne_host.is_bridged() ? app.fne_host.active_form_id() : 0u;
    meta.last_form_index = app.active_form_index;
    meta.last_content_rev = app.fne_host.active_form_content_revision();
    meta.has_synced = true;

    if (force || dsl != d.last_dsl) {
        d.syncing = true;
        d.last_dsl = std::move(dsl);
        alg_widget_set_text(d.editor, d.last_dsl.c_str());
        d.syncing = false;
        d.dirty = false;
        update_dsl_status_ui(app, d);
    }
}

void ALG_CALL dsl_refresh_debounce_cb(alg_engine, alg_timer tid, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    alg_widget target_page = 0;
    for (auto& [pg, meta] : g_dsl_sync_meta) {
        if (meta.refresh_timer == tid) {
            meta.refresh_timer = 0;
            target_page = pg;
            break;
        }
    }
    if (!target_page || app->empty_workspace || !app->project_doc.loaded || !is_active_tab_form(*app)) return;
    auto* dp = active_dsl_panel(*app);
    if (!dp || dp->page != target_page || dp->collapsed || dp->dirty || dp->syncing) return;
    auto it = g_dsl_sync_meta.find(target_page);
    if (it == g_dsl_sync_meta.end()) return;
    const uint32_t cur_fid = app->fne_host.is_bridged() ? app->fne_host.active_form_id() : 0u;
    const uint64_t cur_rev = app->fne_host.active_form_content_revision();
    if (cur_rev != 0 && it->second.has_synced && it->second.last_form_id == cur_fid &&
        it->second.last_form_index == app->active_form_index &&
        it->second.last_content_rev == cur_rev && !dp->last_dsl.empty()) {
        return;
    }
    run_sync_win32_dsl_panel_now(*app, *dp, it->second, false);
}

void style_single_dsl_panel(IdeApp& app, Win32DslPanel& d) {
    if (!d.host) return;
    const bool lt = app.light_theme;
    d.has_styled = true;
    d.styled_light = lt;

    const alg_color host_bg = lt ? alg_color{243, 246, 251, 255} : alg_color{36, 37, 42, 255};
    const alg_color host_bd = lt ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255};
    const alg_color edit_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{26, 27, 31, 255};
    const alg_color edit_bd = lt ? alg_color{204, 212, 226, 255} : alg_color{68, 70, 80, 255};
    const alg_color edit_fb = lt ? alg_color{96, 84, 186, 255}   : alg_color{125, 112, 222, 255};
    const alg_color text_c  = lt ? alg_color{30, 30, 36, 255}    : alg_color{226, 228, 234, 255};
    const alg_color none_c{0, 0, 0, 0};

    alg_widget_set_style_color_all(d.host, ALG_STYLE_BACKGROUND, host_bg);
    alg_widget_set_style_color_all(d.host, ALG_STYLE_BORDER_COLOR, host_bd);
    alg_widget_set_style_number(d.host, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(d.host, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);

    if (d.header) {
        alg_widget_set_style_color_all(d.header, ALG_STYLE_BACKGROUND, none_c);
        alg_widget_set_style_color_all(d.header, ALG_STYLE_BORDER_COLOR, none_c);
        alg_widget_set_style_number(d.header, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    }
    if (d.header_sep) {
        alg_widget_set_style_color_all(d.header_sep, ALG_STYLE_BACKGROUND, host_bd);
        alg_widget_set_style_color_all(d.header_sep, ALG_STYLE_BORDER_COLOR, none_c);
        alg_widget_set_style_number(d.header_sep, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(d.header_sep, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(d.header_sep, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
    }
    if (d.title_lbl) alg_widget_set_style_color_all(d.title_lbl, ALG_STYLE_TEXT_COLOR, text_c);
    style_dsl_btn(d.btn_apply, lt, true);
    style_dsl_btn(d.btn_revert, lt, false);
    style_dsl_btn(d.btn_toggle, lt, false);

    if (d.editor) {
        alg_widget_set_style_color_all(d.editor, ALG_STYLE_BACKGROUND, edit_bg);
        alg_widget_set_style_color_all(d.editor, ALG_STYLE_TEXT_COLOR, text_c);
        alg_widget_set_style_color_all(d.editor, ALG_STYLE_BORDER_COLOR, edit_bd);
        alg_widget_set_style_color(d.editor, ALG_STYLE_BORDER_COLOR, edit_fb, ALG_STATE_FOCUSED);
        alg_widget_set_style_color_all(
            d.editor, ALGUI_STYLE_CARET_COLOR,
            lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(
            d.editor, ALGUI_STYLE_SELECTION_COLOR,
            lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_number(d.editor, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(d.editor, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(d.editor, ALG_STYLE_PADDING_X, 10.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(d.editor, ALG_STYLE_PADDING_Y, 8.0f, ALG_STYLE_ANY_STATE);
    }
    update_dsl_status_ui(app, d);
    alg_widget_invalidate(d.host);
}

} // namespace

void refresh_win32_dsl_panel_theme(IdeApp& app) {
    prune_closed_dsl_panels(app);
    auto* ds = find_designer_subsystem(app);
    if (!ds) return;
    for (auto& [_, d] : ds->win32_dsl_panels) {
        style_single_dsl_panel(app, d);
    }
}

void mount_win32_dsl_panel(IdeApp& app, alg_widget page, alg_widget parent_row) {
    if (!page || !parent_row) return;
    cancel_dsl_refresh_timer(app, page);
    g_dsl_sync_meta[page] = DslPanelSyncMeta{};
    auto& ds = ensure_designer_subsystem(app);
    auto& d = ds.win32_dsl_panels[page];
    d = Win32DslPanel{};
    d.page = page;
    d.collapsed = ds.win32_dsl_default_collapsed;

    // 统一风格：源码侧栏占满设计页右侧（顶部与文档导航条对齐），和全平台面板保持一致
    auto host = algui::column(algui::Ui(parent_row)).gap(0.0f).padding(0.0f, 6.0f, 8.0f, 6.0f);
    d.host = host.handle();
    alg_widget_set_clip_children(d.host, 1);
    algui::layout_item(d.host).width(kDslExpandedW);

    auto hdr = algui::row(algui::Ui(d.host)).gap(8.0f);
    d.header = hdr.handle();
    algui::layout_item(d.header).height(20.0f);

    d.btn_toggle = alg_button_create(d.header, &kZeroRect, "›");
    alg_widget_set_font_size(d.btn_toggle, 12.0f);
    alg_widget_set_focusable(d.btn_toggle, 0);
    algui::layout_item(d.btn_toggle).width(20.0f).height(18.0f);
    algui_tooltip_attach(d.btn_toggle, "收起 .ui.ez 源码栏");
    alg_widget_on_click(d.btn_toggle, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto* p = find_dsl_panel_by_widget(a, w);
        if (!p) return;
        p->collapsed = !p->collapsed;
        ensure_designer_subsystem(a).win32_dsl_default_collapsed = p->collapsed;
        a.general_settings.dsl_source_collapsed = p->collapsed;
        apply_dsl_collapse_layout(a, *p);
        if (!p->collapsed) {
            const auto mit = g_dsl_sync_meta.find(p->page);
            const bool need_immediate = (mit == g_dsl_sync_meta.end() || !mit->second.has_synced);
            sync_win32_dsl_panel(a, need_immediate);
        }
        save_ide_ui_state(a);
    }, &app);

    d.title_lbl = alg_label_create(d.header, &kZeroRect, ".ui.ez 源码");
    alg_widget_set_font_size(d.title_lbl, 11.0f);
    alg_widget_set_font_weight(d.title_lbl, 600);
    alg_widget_set_text_align(d.title_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    algui::layout_item(d.title_lbl).width(90.0f).height(20.0f);

    d.status_lbl = alg_label_create(d.header, &kZeroRect, "● 已同步");
    alg_widget_set_font_size(d.status_lbl, 10.0f);
    alg_widget_set_text_align(d.status_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    algui::layout_item(d.status_lbl).flex_grow(1.0f).height(20.0f);

    d.btn_revert = alg_button_create(d.header, &kZeroRect, "重置");
    alg_widget_set_font_size(d.btn_revert, 10.5f);
    alg_widget_set_focusable(d.btn_revert, 0);
    alg_widget_set_enabled(d.btn_revert, 0);
    algui::layout_item(d.btn_revert).width(46.0f).height(18.0f);
    alg_widget_on_click(d.btn_revert, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto* p = find_dsl_panel_by_widget(a, w);
        if (!p) return;
        cancel_dsl_sync_timer(a, *p);
        p->dirty = false;
        sync_win32_dsl_panel(a, true);
    }, &app);

    d.btn_apply = alg_button_create(d.header, &kZeroRect, "应用");
    alg_widget_set_font_size(d.btn_apply, 11.0f);
    alg_widget_set_font_weight(d.btn_apply, 600);
    alg_widget_set_focusable(d.btn_apply, 0);
    algui::layout_item(d.btn_apply).width(46.0f).height(18.0f);
    algui_tooltip_attach(d.btn_apply, "立即将 .ui.ez 同步到窗体设计器 (Ctrl+Enter)");
    alg_widget_on_click(d.btn_apply, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto* p = find_dsl_panel_by_widget(a, w);
        if (!p) return;
        cancel_dsl_sync_timer(a, *p);
        apply_editor_dsl_to_form(a, *p, false);
    }, &app);

    // 页眉下边线：algui.row（会绘制背景）与左侧定位头栏、停靠面板页眉下边线同高对齐
    d.header_sep = algui::row(algui::Ui(d.host)).handle();
    alg_widget_set_style_number(d.header_sep, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(d.header_sep, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(d.header_sep, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_string(d.header_sep, ALGUI_STYLE_ALIGN_SELF, "stretch", ALG_STYLE_ANY_STATE);
    algui::layout_item(d.header_sep).height(1.0f);

    d.editor = alg_widget_create_ex(d.host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_family(d.editor, "Consolas");
    alg_widget_set_font_size(d.editor, 12.0f);
    algui_edit_box_set_multiline(d.editor, 1);
    alg_widget_set_style_number(d.editor, ALGUI_STYLE_WORD_WRAP, 0.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(d.editor).flex_grow(1.0f);

    algui_edit_box_on_change(d.editor, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto* p = find_dsl_panel_by_widget(a, w);
        if (!p || p->syncing) return;
        const char* cur = alg_widget_get_text(w);
        p->dirty = (p->last_dsl != (cur ? cur : ""));
        update_dsl_status_ui(a, *p);
        if (p->dirty) {
            schedule_dsl_auto_sync(a, *p);
        } else {
            cancel_dsl_sync_timer(a, *p);
        }
    }, &app);

    alg_widget_on_key(d.editor, [](alg_widget w, int32_t key, int32_t, int32_t ctrl,
                                   int32_t alt, void* u) -> int32_t {
        if (key == ALG_KEY_ENTER && ctrl && !alt) {
            auto& a = *static_cast<IdeApp*>(u);
            auto* p = find_dsl_panel_by_widget(a, w);
            if (!p) return 0;
            cancel_dsl_sync_timer(a, *p);
            apply_editor_dsl_to_form(a, *p, false);
            return 1;
        }
        return 0;
    }, &app);

    style_single_dsl_panel(app, d);
    if (d.collapsed) apply_dsl_collapse_layout(app, d);
    const bool show = !app.empty_workspace &&
                      app.project_doc.loaded &&
                      !is_project_windowless(app) &&
                      active_designer(app).kind() == DesignerKind::Win32 &&
                      !app.project_doc.raw.resource.forms.empty();
    if (!show && d.host) {
        alg_widget_set_visible(d.host, 0);
        if (d.page) algui_layout_apply(d.page);
    }
}

void sync_win32_dsl_panel(IdeApp& app, bool force) {
    prune_closed_dsl_panels(app);
    const bool show = !app.empty_workspace &&
                      app.project_doc.loaded &&
                      !is_project_windowless(app) &&
                      active_designer(app).kind() == DesignerKind::Win32 &&
                      !app.project_doc.raw.resource.forms.empty();
    if (!show) {
        if (auto* ds = find_designer_subsystem(app)) {
            for (auto& [pg, d] : ds->win32_dsl_panels) {
                cancel_dsl_sync_timer(app, d);
                cancel_dsl_refresh_timer(app, pg);
                if (auto mit = g_dsl_sync_meta.find(pg); mit != g_dsl_sync_meta.end()) {
                    mit->second.has_synced = false;
                    mit->second.last_form_id = 0;
                    mit->second.last_form_index = -1;
                    mit->second.last_content_rev = 0;
                }
                d.dirty = false;
                if (!d.last_dsl.empty()) {
                    d.last_dsl.clear();
                    if (d.editor) {
                        d.syncing = true;
                        alg_widget_set_text(d.editor, "");
                        d.syncing = false;
                    }
                }
                if (d.host && alg_widget_is_visible(d.host) != 0) {
                    alg_widget_set_visible(d.host, 0);
                    if (d.page) {
                        algui_layout_apply(d.page);
                        alg_widget_invalidate(d.page);
                    }
                }
            }
        }
        return;
    }

    auto* dp = active_dsl_panel(app);
    if (!dp) return;
    auto& d = *dp;
    if (!d.host || !d.editor || d.syncing) return;

    const bool was_vis = (alg_widget_is_visible(d.host) != 0);
    if (!was_vis) {
        alg_widget_set_visible(d.host, 1);
        if (d.page) algui_layout_apply(d.page);
    }

    if (!d.has_styled || d.styled_light != app.light_theme) {
        style_single_dsl_panel(app, d);
    }
    if ((d.collapsed || d.dirty || !is_active_tab_form(app)) && !force) {
        cancel_dsl_refresh_timer(app, d.page);
        return;
    }

    auto& meta = g_dsl_sync_meta[d.page];
    const uint32_t cur_fid = app.fne_host.is_bridged() ? app.fne_host.active_form_id() : 0u;
    const uint64_t cur_rev = app.fne_host.active_form_content_revision();
    if (!force && cur_rev != 0 && meta.has_synced && meta.last_form_id == cur_fid &&
        meta.last_form_index == app.active_form_index &&
        meta.last_content_rev == cur_rev && !d.last_dsl.empty()) {
        cancel_dsl_refresh_timer(app, d.page);
        return;
    }

    if (force || !app.engine) {
        cancel_dsl_refresh_timer(app, d.page);
        run_sync_win32_dsl_panel_now(app, d, meta, force);
        return;
    }

    // Coalesce rapid sync/repaint bursts into a single batched 1-IPC .ui.ez refresh
    // after the canvas paints so tab switches and edits never stall the UI thread.
    cancel_dsl_refresh_timer(app, d.page);
    meta.refresh_timer = alg_timer_start(app.engine, 90, 0, &dsl_refresh_debounce_cb, &app);
}

} // namespace easycore_ide
