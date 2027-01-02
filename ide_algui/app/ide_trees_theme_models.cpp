#include "debug/debug_subsystem.hpp"
#include "ide_app.hpp"
#include "ide_ai_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide {

// ---- 工具箱刷新（核心组件 + 已加载第三方支持库窗口组件 + 实时搜索 + 三视图） ---
void rebuild_toolbox(IdeApp& app) {
    app.toolbox_items.clear();
    app.toolbox_items.reserve(std::size(kComponents) + 32);
    if (using_mobile_native(app)) {
        const char* group_core = "毛玻璃组件";
        const char* group_pro  = "布局与仪表组件";
        app.toolbox_items.push_back({"指针", group_core, 0u, kComponents[0].icon, 0});
        app.toolbox_items.push_back({"主操作按钮", group_core, 0x71000001u, CompIcon::Button, 0});
        app.toolbox_items.push_back({"文本", group_core, 0x71000002u, CompIcon::Label, 0});
        app.toolbox_items.push_back({"胶囊标签", group_core, 0x71000003u, CompIcon::Radio, 0});
        app.toolbox_items.push_back({"输入框", group_core, 0x71000004u, CompIcon::EditBox, 0});
        app.toolbox_items.push_back({"开关", group_core, 0x71000005u, CompIcon::CheckBox, 0});
        app.toolbox_items.push_back({"滑块", group_core, 0x71000006u, CompIcon::Slider, 0});
        app.toolbox_items.push_back({"进度条", group_core, 0x71000007u, CompIcon::Progress, 0});
        app.toolbox_items.push_back({"毛玻璃卡片", group_core, 0x71000008u, CompIcon::GroupBox, 0});

        app.toolbox_items.push_back({"纵向布局", group_pro, 0x71000011u, CompIcon::GroupBox, 1});
        app.toolbox_items.push_back({"横向布局", group_pro, 0x71000012u, CompIcon::GroupBox, 1});
        app.toolbox_items.push_back({"呼吸光晕评分", group_pro, 0x71000013u, CompIcon::Progress, 1});
        app.toolbox_items.push_back({"评分环", group_pro, 0x71000014u, CompIcon::Progress, 1});
        app.toolbox_items.push_back({"香槟洞察卡", group_pro, 0x71000015u, CompIcon::Label, 1});
        app.toolbox_items.push_back({"临床三色条", group_pro, 0x71000016u, CompIcon::Slider, 1});
        app.toolbox_items.push_back({"长按确认表盘", group_pro, 0x71000017u, CompIcon::Canvas, 1});
        app.toolbox_items.push_back({"底部悬浮玻璃导航栏", group_pro, 0x71000018u, CompIcon::Tab, 1});
        app.toolbox_items.push_back({"间距", group_pro, 0x71000019u, CompIcon::Shape, 1});
    } else {
        const auto ui = app.sdk_meta.ui_kind();
        if (ui == edk::runtime::UiKind::AlGui) {
            app.toolbox_items.push_back({"指针", "AlGUI", 0u, kComponents[0].icon, 0});
            for (const auto& t : app.sdk_meta.types()) {
                if (!t.is_window_unit || !edk::runtime::is_universal_unit(t.state) ||
                    t.hidden || t.ui_unavailable) continue;
                const auto* lib = app.sdk_meta.find_library_info(t.library_slot);
                const bool is_builtin_algui = lib && edk::runtime::same_id(lib->guid, edk::abi::kAlGuiLibraryGuid);
                std::string group_label = (lib && !lib->name.empty()) ? lib->name : "全平台组件";
                int group_idx = is_builtin_algui ? 0 : 1;
                alg_widget_class_meta rmeta{};
                if ((app.engine && alg_widget_meta_find(app.engine, t.english.c_str(), &rmeta)) ||
                    alg_widget_meta_builtin_find(t.english.c_str(), &rmeta)) {
                    if (rmeta.category_utf8 && *rmeta.category_utf8) {
                        const std::string_view cat(rmeta.category_utf8);
                        group_label = std::string("AlGUI · ") + rmeta.category_utf8;
                        if (is_builtin_algui && (cat == "导航" || cat == "数据" || cat == "图表")) {
                            group_idx = 1;
                        }
                    }
                }
                app.toolbox_items.push_back({t.name, group_label, t.type_id, guess_extra_unit_icon(t.name), group_idx});
            }
        }
        if (ui == edk::runtime::UiKind::Win32) {
            const auto active_libs = app.fne_host.active_libraries();
            app.toolbox_items.push_back({"指针", "系统核心支持库", 0u, kComponents[0].icon, 0});
            auto available = [&](const FneUnitTypeInfo& unit) {
                if (unit.is_window || unit.name.empty() || !unit.data_type) return false;
                const auto* t = app.sdk_meta.find_type_by_id(unit.data_type);
                return t && t->is_window_unit && !t->hidden && !t->ui_unavailable;
            };
            for (const auto& [slot, summary] : active_libs) {
                if (summary.win_units.empty()) continue;
                const auto& name = summary.name.empty() ? summary.file_name : summary.name;
                const bool primary = slot == 0u || edk::runtime::same_id(summary.guid, edk::abi::kWin32LibraryGuid);
                // Keep the familiar order and icons, but only add controls supplied by this provider.
                std::unordered_set<uint32_t> ordered;
                if (primary) {
                    for (const auto& c : kComponents) {
                        const auto it = std::ranges::find(summary.win_units, c.name, &FneUnitTypeInfo::name);
                        if (it == summary.win_units.end() || !available(*it)) continue;
                        ordered.insert(it->data_type);
                        app.toolbox_items.push_back({it->name, name, it->data_type, c.icon, c.group});
                    }
                }
                for (const auto& u : summary.win_units) {
                    if (ordered.contains(u.data_type) || !available(u)) continue;
                    app.toolbox_items.push_back({u.name, name, u.data_type, guess_extra_unit_icon(u.name), primary ? 0 : 1});
                }
            }
        }
    }

    std::stable_sort(app.toolbox_items.begin(), app.toolbox_items.end(),
                     [](const ToolboxItemDef& a, const ToolboxItemDef& b) { return a.group < b.group; });

    if (!app.tb_list) return;
    auto& ds = ensure_designer_subsystem(app);
    const std::string q = ds.tb_search ? alg_widget_get_text(ds.tb_search) : "";
    app.visible_toolbox_indices.clear();
    algui::ListView lv(app.tb_list);
    lv.clear_rows();
    for (int32_t i = 0; i < static_cast<int32_t>(app.toolbox_items.size()); ++i) {
        const auto& item = app.toolbox_items[static_cast<size_t>(i)];
        if (!q.empty() &&
            !CheckedListModel::contains_icase(item.name, q) &&
            !CheckedListModel::contains_icase(item.lib_name, q)) {
            continue;
        }
        const int32_t g = (item.group == 0) ? ds.tb_group_basic : ds.tb_group_extra;
        app.visible_toolbox_indices.push_back(i);
        lv.add_item(item.name.c_str(), app.icon(item.icon), g);
    }
}


void apply_toolbox_mode(IdeApp& app, alg_list_view_mode mode) {
    auto& ds = ensure_designer_subsystem(app);
    ds.toolbox_mode = mode;
    if (!app.tb_list) return;
    algui::ListView lv(app.tb_list);
    if (mode == ALG_LIST_VIEW_LIST) {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_LIST).row_height(24.0f).icon_size(16.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 0.0f);
        if (ds.tb_mode_btn) alg_widget_set_text(ds.tb_mode_btn, "⊞ 列表");
    } else if (mode == ALG_LIST_VIEW_ICON) {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_ICON).tile_size(72.0f, 56.0f).icon_size(20.0f).item_gap(4.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 1.0f);
        if (ds.tb_mode_btn) alg_widget_set_text(ds.tb_mode_btn, "⊞ 图标");
    } else {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_TILE).tile_size(106.0f, 26.0f).icon_size(16.0f).item_gap(4.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 1.0f);
        if (ds.tb_mode_btn) alg_widget_set_text(ds.tb_mode_btn, "⊞ 平铺");
    }
    sync_status_and_title(app);
}


void cycle_toolbox_mode(IdeApp& app) {
    const auto cur_mode = ensure_designer_subsystem(app).toolbox_mode;
    const alg_list_view_mode next =
        (cur_mode == ALG_LIST_VIEW_LIST) ? ALG_LIST_VIEW_ICON :
        (cur_mode == ALG_LIST_VIEW_ICON) ? ALG_LIST_VIEW_TILE : ALG_LIST_VIEW_LIST;
    apply_toolbox_mode(app, next);
    log_out(app, ALG_CONSOLE_INFO,
            std::string("窗口组件箱视图已切换为: ") +
                (next == ALG_LIST_VIEW_LIST ? "LIST 列表模式" :
                 next == ALG_LIST_VIEW_ICON ? "ICON 图标网格模式" : "TILE 平铺网格模式"));
    save_ide_ui_state(app);
}

void save_ide_ui_state(IdeApp& app) {
    app.general_settings.light_theme = app.light_theme;
    app.general_settings.light_theme_explicit = true;
    const auto* ds = find_designer_subsystem(app);
    const alg_list_view_mode tb_mode = ds ? ds->toolbox_mode : ALG_LIST_VIEW_LIST;
    app.general_settings.dsl_source_collapsed = ds ? ds->win32_dsl_default_collapsed : false;
    app.general_settings.toolbox_view_mode =
        (tb_mode == ALG_LIST_VIEW_ICON) ? "icon" :
        (tb_mode == ALG_LIST_VIEW_TILE) ? "tile" : "list";
    if (app.dock) {
        if (const char* layout = algui_dock_export_layout(app.dock); layout && *layout) {
            app.general_settings.dock_layout = layout;
        }
        alg_rect rr{};
        bool have_right = false;
        if (app.slot_toolbox) have_right = algui_dock_pane_rect(app.dock, app.slot_toolbox, &rr) != 0;
        if (!have_right) {
            if (const alg_widget slot_ai = ai_panel_slot(app))
                have_right = algui_dock_pane_rect(app.dock, slot_ai, &rr) != 0;
        }
        alg_rect rd{};
        if (have_right && algui_dock_pane_rect(app.dock, app.slot_docs, &rd) != 0 &&
            rr.w > 1.0f && rd.w > 1.0f) {
            const double share = static_cast<double>(rr.w) / (rr.w + rd.w);
            app.general_settings.right_dock_share = std::clamp(share, 0.05, 0.60);
        }
    }
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}


// ---- 树模型回调（程序树与支持库树共用） ------------------------------------
struct TreeRootCacheEntry {
    const TreeNode*      data_ptr = nullptr;
    size_t               node_count = 0;
    std::string          first_label;
    std::string          last_label;
    std::vector<int32_t> roots;
};
static std::unordered_map<const TreeModelData*, TreeRootCacheEntry> s_tree_root_cache;

static const std::vector<int32_t>& ensure_tree_roots(const TreeModelData* md, bool force_rebuild = false) {
    static const std::vector<int32_t> kEmpty;
    if (!md) return kEmpty;
    const auto& ns = md->nodes;
    auto& entry = s_tree_root_cache[md];
    const bool same = !force_rebuild &&
                      entry.data_ptr == ns.data() &&
                      entry.node_count == ns.size() &&
                      (ns.empty() ||
                       (entry.first_label == ns.front().label &&
                        entry.last_label == ns.back().label));
    if (!same) {
        entry.data_ptr = ns.data();
        entry.node_count = ns.size();
        entry.first_label = ns.empty() ? std::string{} : ns.front().label;
        entry.last_label = ns.empty() ? std::string{} : ns.back().label;
        entry.roots.clear();
        for (int32_t i = 0; i < static_cast<int32_t>(ns.size()); ++i) {
            if (ns[static_cast<size_t>(i)].parent < 0) {
                entry.roots.push_back(i);
            }
        }
    }
    return entry.roots;
}

int32_t ALG_CALL tm_rows(void* u) { return static_cast<int32_t>(static_cast<TreeModelData*>(u)->nodes.size()); }

int32_t ALG_CALL tm_text(void* u, int32_t id, int32_t, char* out, int32_t cap) {
    const auto& ns = static_cast<TreeModelData*>(u)->nodes;
    if (id < 0 || id >= static_cast<int32_t>(ns.size())) return 0;
    const auto& s = ns[static_cast<size_t>(id)].label;
    if (out && cap > static_cast<int32_t>(s.size())) std::memcpy(out, s.c_str(), s.size() + 1);
    return static_cast<int32_t>(s.size());
}

int32_t ALG_CALL tm_child_count(void* u, int32_t parent) {
    const auto* md = static_cast<TreeModelData*>(u);
    if (!md) return 0;
    if (parent < 0) {
        return static_cast<int32_t>(ensure_tree_roots(md).size());
    }
    if (parent >= static_cast<int32_t>(md->nodes.size())) return 0;
    return static_cast<int32_t>(md->nodes[static_cast<size_t>(parent)].kids.size());
}

int32_t ALG_CALL tm_child_at(void* u, int32_t parent, int32_t idx) {
    const auto* md = static_cast<TreeModelData*>(u);
    if (!md) return -1;
    if (parent < 0) {
        const auto& roots = ensure_tree_roots(md);
        return (idx >= 0 && idx < static_cast<int32_t>(roots.size())) ? roots[static_cast<size_t>(idx)] : -1;
    }
    if (parent >= static_cast<int32_t>(md->nodes.size())) return -1;
    const auto& kids = md->nodes[static_cast<size_t>(parent)].kids;
    return (idx >= 0 && idx < static_cast<int32_t>(kids.size())) ? kids[static_cast<size_t>(idx)] : -1;
}


void defer_ui_task(IdeApp& app, std::function<void()> fn) {
    if (!fn) return;
    if (!debug_ticker_widget(app)) {
        fn();
        return;
    }
    app.deferred_ui_tasks.push_back(std::move(fn));
    request_debug_ticker_frame(app, 1.0f);
}


int32_t ALG_CALL debug_ticker_proc(alg_widget self, int32_t ev,
                                   const alg_widget_event_info* info, void*) {
    auto* st = static_cast<DebugTickerState*>(alg_widget_user_data(self));
    if (ev == ALG_WE_TICK && st && st->app) {
        IdeApp& app = *st->app;
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        if (!app.deferred_ui_tasks.empty()) {
            auto tasks = std::move(app.deferred_ui_tasks);
            app.deferred_ui_tasks.clear();
            for (auto& task : tasks) {
                if (task) task();
            }
        }
        bool ui_anim_active = false;
        if (app.err_search && alg_spring_is_active(&app.err_search_w) != 0) {
            const int32_t still = alg_spring_step(&app.err_search_w, dt);
            alg_widget_set_style_number(app.err_search, ALGUI_STYLE_WIDTH,
                                        std::round(app.err_search_w.value), ALG_STYLE_ANY_STATE);
            if (alg_widget p = alg_widget_parent(app.err_search)) {
                algui_layout_apply(p);
                alg_widget_invalidate(p);
            }
            if (still != 0) ui_anim_active = true;
        }
        if (app.err_btn_e && alg_spring_is_active(&app.err_badge_pulse) != 0) {
            const int32_t still = alg_spring_step(&app.err_badge_pulse, dt);
            const float t = std::clamp(app.err_badge_pulse.value, 0.0f, 1.0f);
            const alg_color base_bd = app.light_theme ? alg_color{214, 92, 98, 255}
                                                      : alg_color{168, 72, 78, 255};
            const alg_color hi_bd   = app.light_theme ? alg_color{228, 38, 52, 255}
                                                      : alg_color{255, 118, 124, 255};
            auto mix_u8 = [t](uint8_t a, uint8_t b) -> uint8_t {
                return static_cast<uint8_t>(std::lround(
                    static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t));
            };
            const alg_color cur_bd{mix_u8(base_bd.r, hi_bd.r), mix_u8(base_bd.g, hi_bd.g),
                                   mix_u8(base_bd.b, hi_bd.b), 255};
            alg_widget_set_style_color_all(app.err_btn_e, ALG_STYLE_BORDER_COLOR, cur_bd);
            alg_widget_invalidate(app.err_btn_e);
            if (still != 0) ui_anim_active = true;
        }
        poll_debug_session_events(app);
        poll_debug_telemetry(app, dt);
        sync_toolbar_state(app);
        if (!app.deferred_ui_tasks.empty()) {
            alg_widget_request_frame(self, 1.0f);
            return 1;
        }
        if (ui_anim_active) {
            alg_widget_request_frame(self, 16.0f);
            return 1;
        }
        if (debug_session_has_pending_events(app)) {
            alg_widget_request_frame(self, 16.0f);
            return 1;
        }
        if (is_debug_session_active(app) || is_debug_readonly(app) || app.android_build.active()) {
            alg_widget_request_frame(self, 35.0f);
            return 1;
        }
        clear_debug_ticker_armed(app);
        return 0;
    }
    return 0;
}


void bind_tree_model(alg_widget tree_w, TreeModelData& data, const IdeApp& app, bool expand_all) {
    ensure_tree_roots(&data, /*force_rebuild=*/true);
    alg_item_model m{};
    m.struct_size = sizeof(m);
    m.user = &data;
    m.row_count = &tm_rows;
    m.cell_text = &tm_text;
    m.child_count = &tm_child_count;
    m.child_at = &tm_child_at;
    algui::Tree t(tree_w);
    algui_tree_begin_update(tree_w);
    t.model(&m);
    const int32_t count = static_cast<int32_t>(data.nodes.size());
    for (int32_t i = 0; i < count; ++i) {
        const auto& node = data.nodes[static_cast<size_t>(i)];
        t.node_icon(i, app.icon(node.icon));
        if (node.icon == CompIcon::Folder) {
            algui_tree_set_node_icon_state(tree_w, i, ALGUI_TREE_ICON_EXPANDED, app.icon(CompIcon::FolderOpen));
        }
        if (node.dim) algui_tree_set_node_flags(tree_w, i, ALGUI_TREE_NODE_DIM);
        if (expand_all && !node.kids.empty() && node.initial_expanded) {
            algui_tree_expand(tree_w, i, 1);
        }
    }
    algui_tree_end_update(tree_w);
}


// ---- 错误列表列宽自适应与表格重建 ------------------------------------------
void update_error_list_column_widths(IdeApp& app) {
    if (!app.err_list) return;
    std::string active_doc_title;
    if (app.err_scope_mode == 1 && app.doc_tabs) {
        const int32_t sel = algui_tab_selected(app.doc_tabs);
        if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
            active_doc_title = app.doc_list[static_cast<size_t>(sel)].title;
        }
    }

    auto text_units = [](const std::string& s) -> float {
        float units = 0.0f;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            uint32_t cp = c;
            size_t n = 1;
            if ((c & 0xE0u) == 0xC0u && i + 1 < s.size()) { cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu); n = 2; }
            else if ((c & 0xF0u) == 0xE0u && i + 2 < s.size()) { cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 2]) & 0x3Fu); n = 3; }
            else if ((c & 0xF8u) == 0xF0u && i + 3 < s.size()) { cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) | ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 3]) & 0x3Fu); n = 4; }
            i += n;
            units += (cp >= 0x2E80u) ? 2.0f : 1.0f;
        }
        return units;
    };
    if (app.err_col_metrics_dirty) {
        float max_units = text_units("文件");
        float max_px = 0.0f;
        float max_msg_px = 0.0f;
        auto consider_file = [&](const std::string& f) {
            max_units = std::max(max_units, text_units(f));
            if (app.window) {
                const float w = alg_window_measure_text(app.window, app.err_list, f.c_str(), 0.0f).w;
                max_px = std::max(max_px, w);
            }
        };
        auto consider_msg = [&](const std::string& m) {
            if (app.window) {
                const float w = alg_window_measure_text(app.window, app.err_list, m.c_str(), 0.0f).w;
                max_msg_px = std::max(max_msg_px, w);
            }
        };
        consider_msg("说明");
        consider_file("文件");
        for (size_t i = 0; i < app.build_diagnostics.size(); ++i) {
            const auto& r = app.build_diagnostics[i];
            if (app.err_scope_mode == 1 && !active_doc_title.empty() && !r.file.empty() &&
                !diag_file_matches_doc_title(r.file, active_doc_title)) continue;
            if ((r.kind == 0 && !app.filter_err) || (r.kind == 1 && !app.filter_warn) ||
                (r.kind == 2 && !app.filter_msg)) continue;
            consider_file(r.file);
            consider_msg(r.message);
        }
        app.err_file_natural_w = max_px > 0.0f ? (max_px + 44.0f) : (34.0f + max_units * 8.0f);
        app.err_file_natural_w = std::max(168.0f, app.err_file_natural_w);
        app.err_msg_natural_w = max_msg_px > 0.0f ? std::max(200.0f, max_msg_px + 44.0f) : 0.0f;
        app.err_col_metrics_dirty = false;
    }
    float file_w = app.err_file_natural_w;
    float msg_w = app.err_msg_natural_w;
    const float w_code = algui_list_view_column_width(app.err_list, 0);
    const float w_msg = algui_list_view_column_width(app.err_list, 1);
    const float w_proj = algui_list_view_column_width(app.err_list, 2);
    const float w_line = algui_list_view_column_width(app.err_list, 4);
    const alg_rect err_bounds = alg_widget_get_bounds(app.err_list);
    // 列表内容可用宽度 = 控件宽 - 左右内边距(24) - 竖向滚动条预留(14)。
    float avail_w = err_bounds.w > 60.0f ? err_bounds.w - 38.0f : 0.0f;
    if (avail_w > 0.0f) {
        const float min_msg = 150.0f;
        const float min_file = 120.0f;
        const float fixed = (w_code > 0.0f ? w_code : 96.0f) + (w_proj > 0.0f ? w_proj : 132.0f) + (w_line > 0.0f ? w_line : 64.0f);
        float rest = avail_w - fixed;
        if (rest < min_msg + min_file) {
            // 极窄时按比例压缩说明/文件列，仍保证所有列可见。
            const float scale = rest > 40.0f ? rest / (min_msg + min_file) : 0.3f;
            msg_w = std::max(60.0f, min_msg * scale);
            file_w = std::max(60.0f, min_file * scale);
        } else {
            // 文件列按内容宽，但不超过剩余空间；说明列吃满剩余宽度，列总和刚好等于面板可用宽。
            const float max_file = std::max(min_file, rest - min_msg);
            file_w = std::min(std::max(min_file, file_w), max_file);
            msg_w = rest - file_w;
            if (msg_w < min_msg) { msg_w = min_msg; file_w = std::max(min_file, rest - msg_w); msg_w = rest - file_w; }
        }
    }
    const float cur_msg_w = algui_list_view_column_width(app.err_list, 1);
    const float cur_file_w = algui_list_view_column_width(app.err_list, 3);
    if (std::fabs(cur_msg_w - msg_w) < 0.5f && std::fabs(cur_file_w - file_w) < 0.5f) {
        return;
    }
    const alg_list_column cols[5] = {
        {"代码", w_code > 0.0f ? w_code : 96.0f, 64, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"说明", msg_w > 0.0f ? msg_w : (w_msg > 0.0f ? w_msg : 0.0f), 140, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"项目", w_proj > 0.0f ? w_proj : 132.0f, 80, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"文件", file_w, 90, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"行",   w_line > 0.0f ? w_line : 64.0f, 44, ALG_ALIGN_RIGHT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui_list_view_set_column_defs(app.err_list, cols, 5);
}

void rebuild_error_list(IdeApp& app) {
    app.err_col_metrics_dirty = true;
    if (!app.err_list) return;
    const std::string q = app.err_search ? alg_widget_get_text(app.err_search) : "";
    std::string active_doc_title;
    if (app.err_scope_mode == 1 && app.doc_tabs) {
        const int32_t sel = algui_tab_selected(app.doc_tabs);
        if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
            active_doc_title = app.doc_list[static_cast<size_t>(sel)].title;
        }
    }

    const alg_color err_code_c = app.light_theme ? alg_color{204, 36, 48, 255} : alg_color{255, 118, 124, 255};
    const alg_color err_msg_c  = app.light_theme ? alg_color{166, 28, 38, 255} : alg_color{255, 174, 178, 255};
    const alg_color wrn_code_c = app.light_theme ? alg_color{176, 108, 0, 255} : alg_color{246, 194, 72, 255};
    const alg_color wrn_msg_c  = app.light_theme ? alg_color{138, 86, 0, 255}  : alg_color{248, 214, 134, 255};
    const alg_color inf_code_c = app.light_theme ? alg_color{26, 106, 198, 255} : alg_color{112, 188, 255, 255};

    size_t cnt_e = 0, cnt_w = 0, cnt_m = 0;
    app.visible_diag_indices.clear();
    algui::ListView lv(app.err_list);
    lv.clear_rows();
    for (size_t i = 0; i < app.build_diagnostics.size(); ++i) {
        const auto& r = app.build_diagnostics[i];
        if (app.err_scope_mode == 1 && !active_doc_title.empty() && !r.file.empty() &&
            !diag_file_matches_doc_title(r.file, active_doc_title)) {
            continue;
        }
        if (r.kind == 0) ++cnt_e;
        else if (r.kind == 1) ++cnt_w;
        else ++cnt_m;

        if (r.kind == 0 && !app.filter_err) continue;
        if (r.kind == 1 && !app.filter_warn) continue;
        if (r.kind == 2 && !app.filter_msg) continue;
        if (!q.empty() &&
            r.message.find(q) == std::string::npos &&
            r.code.find(q) == std::string::npos &&
            r.file.find(q) == std::string::npos) {
            continue;
        }
        const std::string code_badge = (r.kind == 0 ? "● " : (r.kind == 1 ? "▲ " : "ⓘ ")) +
                                       (r.code.empty() ? (r.kind == 0 ? "ERR" : (r.kind == 1 ? "WARN" : "INFO")) : r.code);
        const std::string line_s = [&]() {
            const int32_t dl = error_diag_display_line(app, r);
            return dl > 0 ? std::to_string(dl) : std::string();
        }();
        const char* cells[5] = {code_badge.c_str(), r.message.c_str(), r.project.c_str(),
                                r.file.c_str(), line_s.c_str()};
        const int32_t row_idx = static_cast<int32_t>(app.visible_diag_indices.size());
        app.visible_diag_indices.push_back(i);
        lv.add_row(cells, 5);
        if (r.kind == 0) {
            algui_list_view_set_cell_color(app.err_list, row_idx, 0, err_code_c);
            algui_list_view_set_cell_color(app.err_list, row_idx, 1, err_msg_c);
        } else if (r.kind == 1) {
            algui_list_view_set_cell_color(app.err_list, row_idx, 0, wrn_code_c);
            algui_list_view_set_cell_color(app.err_list, row_idx, 1, wrn_msg_c);
        } else {
            algui_list_view_set_cell_color(app.err_list, row_idx, 0, inf_code_c);
        }
    }
    update_error_list_column_widths(app);
    if (app.err_btn_e) {
        const std::string t = "● 错误 " + std::to_string(cnt_e);
        alg_widget_set_text(app.err_btn_e, t.c_str());
        if (cnt_e > 0u) {
            alg_widget_set_style_color_all(app.err_btn_e, ALG_STYLE_TEXT_COLOR, err_code_c);
            alg_widget_set_style_color_all(app.err_btn_e, ALG_STYLE_BORDER_COLOR,
                                           app.light_theme ? alg_color{214, 92, 98, 255}
                                                           : alg_color{168, 72, 78, 255});
            if (cnt_e > app.last_err_count) {
                alg_spring_snap(&app.err_badge_pulse, 1.0f);
                alg_spring_set_target(&app.err_badge_pulse, 0.0f);
                request_debug_ticker_frame(app, 16.0f);
            }
        } else {
            alg_widget_set_style_color_all(app.err_btn_e, ALG_STYLE_TEXT_COLOR,
                                           app.light_theme ? alg_color{30, 30, 36, 255}
                                                           : alg_color{228, 228, 230, 255});
            alg_widget_set_style_color_all(app.err_btn_e, ALG_STYLE_BORDER_COLOR,
                                           app.light_theme ? alg_color{210, 210, 220, 255}
                                                           : alg_color{56, 56, 62, 255});
        }
    }
    app.last_err_count = cnt_e;
    if (app.err_btn_w) {
        const std::string t = "▲ 警告 " + std::to_string(cnt_w);
        alg_widget_set_text(app.err_btn_w, t.c_str());
        alg_widget_set_style_color_all(app.err_btn_w, ALG_STYLE_TEXT_COLOR,
                                       cnt_w > 0u ? wrn_code_c
                                                  : (app.light_theme ? alg_color{30, 30, 36, 255}
                                                                     : alg_color{228, 228, 230, 255}));
    }
    if (app.err_btn_m) {
        const std::string t = "ⓘ 消息 " + std::to_string(cnt_m);
        alg_widget_set_text(app.err_btn_m, t.c_str());
    }
    apply_build_diagnostics_to_all_editors(app);
}

} // namespace easycore_ide
