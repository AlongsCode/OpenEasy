#include "ide_app.hpp"
#include "ide_ai_panel.hpp"
#include "ec_core/ec_formatter.h"
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide {


// ---- 工具箱刷新（核心组件 + 已加载第三方支持库窗口组件 + 实时搜索 + 三视图） ---
void rebuild_toolbox(IdeApp& app) {
    app.toolbox_items.clear();
    app.toolbox_items.reserve(std::size(kComponents) + 32);
    if (using_mobile_native(app)) {
        const char* group_core = "液态玻璃组件";
        const char* group_pro  = "布局与仪表组件";
        app.toolbox_items.push_back({"指针", group_core, 0u, kComponents[0].icon, 0});
        app.toolbox_items.push_back({"主操作按钮", group_core, 0x71000001u, CompIcon::Button, 0});
        app.toolbox_items.push_back({"文本", group_core, 0x71000002u, CompIcon::Label, 0});
        app.toolbox_items.push_back({"胶囊标签", group_core, 0x71000003u, CompIcon::Radio, 0});
        app.toolbox_items.push_back({"输入框", group_core, 0x71000004u, CompIcon::EditBox, 0});
        app.toolbox_items.push_back({"开关", group_core, 0x71000005u, CompIcon::CheckBox, 0});
        app.toolbox_items.push_back({"滑块", group_core, 0x71000006u, CompIcon::Slider, 0});
        app.toolbox_items.push_back({"进度条", group_core, 0x71000007u, CompIcon::Progress, 0});
        app.toolbox_items.push_back({"液态玻璃卡片", group_core, 0x71000008u, CompIcon::GroupBox, 0});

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
    const std::string q = app.tb_search ? alg_widget_get_text(app.tb_search) : "";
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
        const int32_t g = (item.group == 0) ? app.tb_group_basic : app.tb_group_extra;
        app.visible_toolbox_indices.push_back(i);
        lv.add_item(item.name.c_str(), app.icon(item.icon), g);
    }
}


void apply_toolbox_mode(IdeApp& app, alg_list_view_mode mode) {
    app.toolbox_mode = mode;
    if (!app.tb_list) return;
    algui::ListView lv(app.tb_list);
    if (mode == ALG_LIST_VIEW_LIST) {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_LIST).row_height(24.0f).icon_size(16.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 0.0f);
        if (app.tb_mode_btn) alg_widget_set_text(app.tb_mode_btn, "⊞ 列表");
    } else if (mode == ALG_LIST_VIEW_ICON) {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_ICON).tile_size(72.0f, 56.0f).icon_size(20.0f).item_gap(4.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 1.0f);
        if (app.tb_mode_btn) alg_widget_set_text(app.tb_mode_btn, "⊞ 图标");
    } else {
        alg_widget_set_font_size(app.tb_list, 12.0f);
        lv.view_mode(ALG_LIST_VIEW_TILE).tile_size(106.0f, 26.0f).icon_size(16.0f).item_gap(4.0f);
        lv.style_number(ALGUI_STYLE_LIST_GRID_STRETCH, 1.0f);
        if (app.tb_mode_btn) alg_widget_set_text(app.tb_mode_btn, "⊞ 平铺");
    }
    sync_status_and_title(app);
}


void cycle_toolbox_mode(IdeApp& app) {
    const alg_list_view_mode next =
        (app.toolbox_mode == ALG_LIST_VIEW_LIST) ? ALG_LIST_VIEW_ICON :
        (app.toolbox_mode == ALG_LIST_VIEW_ICON) ? ALG_LIST_VIEW_TILE : ALG_LIST_VIEW_LIST;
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
    app.general_settings.dsl_source_collapsed = app.win32_dsl_default_collapsed;
    app.general_settings.toolbox_view_mode =
        (app.toolbox_mode == ALG_LIST_VIEW_ICON) ? "icon" :
        (app.toolbox_mode == ALG_LIST_VIEW_TILE) ? "tile" : "list";
    if (app.dock) {
        if (const char* layout = algui_dock_export_layout(app.dock); layout && *layout) {
            app.general_settings.dock_layout = layout;
        }
        alg_rect rr{};
        bool have_right = false;
        if (app.slot_toolbox) have_right = algui_dock_pane_rect(app.dock, app.slot_toolbox, &rr) != 0;
        if (!have_right && app.slot_ai)
            have_right = algui_dock_pane_rect(app.dock, app.slot_ai, &rr) != 0;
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
    if (!app.debug_ticker) {
        fn();
        return;
    }
    app.deferred_ui_tasks.push_back(std::move(fn));
    alg_widget_request_frame(app.debug_ticker, 1.0f);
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
        if (app.debug_session.has_pending_events()) {
            alg_widget_request_frame(self, 16.0f);
            return 1;
        }
        if (app.debug_session.is_active() || app.debug_readonly || app.android_build.active()) {
            alg_widget_request_frame(self, 35.0f);
            return 1;
        }
        app.debug_ticker_armed = false;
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


bool diag_file_matches_doc_title(const std::string& diag_file, const std::string& doc_title) {
    if (doc_title.empty() || diag_file.empty()) return false;
    if (diag_file == doc_title) return true;
    if (diag_file.size() > doc_title.size() && diag_file.compare(0, doc_title.size(), doc_title) == 0) {
        const std::string_view tail(diag_file.data() + doc_title.size(), diag_file.size() - doc_title.size());
        if (tail.starts_with(" › ") || tail.starts_with(" > ") || tail.starts_with(" [")) return true;
    }
    return false;
}


bool parse_diag_statement_ordinal(std::string_view text, int32_t& ordinal) {
    ordinal = 0;
    constexpr std::string_view kPrefix = "第 ";
    constexpr std::string_view kSuffix = " 条语句";
    for (size_t p = 0; (p = text.find(kPrefix, p)) != std::string_view::npos; p += kPrefix.size()) {
        const size_t q = text.find(kSuffix, p + kPrefix.size());
        if (q == std::string_view::npos) continue;
        size_t a = p + kPrefix.size(), b = q;
        while (a < b && (text[a] == ' ' || text[a] == '\t')) ++a;
        while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t')) --b;
        if (a >= b || b - a > 6) continue;
        int32_t v = 0;
        bool ok = true;
        for (size_t i = a; i < b; ++i) {
            const char c = text[i];
            if (c < '0' || c > '9') { ok = false; break; }
            v = v * 10 + (c - '0');
        }
        if (ok && v > 0) { ordinal = v; return true; }
    }
    return false;
}


int32_t resolve_statement_ordinal_editor_row(const IdeApp& app, const DocTabInfo& tab,
                                             const eobjparse::sections::Handler& h, int32_t ordinal,
                                             bool exclude_masked_in_ordinal,
                                             uint32_t* out_stmt_offset) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor || ordinal <= 0) {
        return -1;
    }
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    if (rc <= 0) {
        return -1;
    }
    const auto charset = app.project_doc.raw.Charset();
    auto decoded = eobjparse::program::DecodeHandlerCode(h.code, charset);
    std::vector<eobjparse::program::Statement> all_stmts;
    const bool has_folded = std::any_of(decoded.statements.begin(), decoded.statements.end(),
                                        [](const eobjparse::program::Statement& row) {
                                            return row.hasCall && (row.flags & 8u) != 0u;
                                        });
    const std::span<const uint8_t> stream(h.code.statements.data(), h.code.statements.size());
    if (has_folded) {
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(stream, charset)) {
            all_stmts = std::move(*expanded);
        } else {
            all_stmts = std::move(decoded.statements);
        }
    } else {
        all_stmts = std::move(decoded.statements);
    }
    auto is_displayed_stmt = [](const eobjparse::program::Statement& st) -> bool {
        const uint8_t tag = st.tag;
        if ((tag >= 0x51u && tag <= 0x55u) || tag == 0x75u || tag == 0x50u ||
            tag == 0x72u || tag == 0x73u || tag == 0x6Du || tag == 0x6Fu || tag == 0x74u) {
            return false;
        }
        if (!st.hasCall) {
            const bool pending = (st.flags & 0x60u) == 0x40u && !st.firstText.empty();
            if (!pending) return false;
        }
        if (st.library == 0xFFFFu && st.firstText.empty() && st.secondText.empty()) return false;
        return true;
    };

    int32_t kept_idx = -1;
    uint32_t matched_offset = 0;
    if (exclude_masked_in_ordinal) {
        // easycl 语义检查会先执行 RemoveCommentedStatements 再按 index+1 编号“第 N 条语句”，
        // 而代码编辑器保留屏蔽行与待编译行；先在未屏蔽流取原始偏移，再映射回完整显示流。
        std::vector<eobjparse::program::Statement> unmasked = all_stmts;
        eobjparse::program::RemoveCommentedStatements(unmasked, stream);
        const eobjparse::program::Statement* target = nullptr;
        if (static_cast<size_t>(ordinal) <= unmasked.size()) {
            target = &unmasked[static_cast<size_t>(ordinal - 1)];
        } else if (static_cast<size_t>(ordinal) <= all_stmts.size()) {
            target = &all_stmts[static_cast<size_t>(ordinal - 1)];
        }
        if (!target || !is_displayed_stmt(*target)) return -1;
        int32_t kept_count = 0;
        for (const auto& st : all_stmts) {
            const bool keep = is_displayed_stmt(st);
            if (keep && st.offset == target->offset && st.tag == target->tag) {
                kept_idx = kept_count;
                matched_offset = st.offset;
                break;
            }
            if (keep) ++kept_count;
        }
    } else {
        if (static_cast<size_t>(ordinal) > all_stmts.size()) {
            return -1;
        }
        int32_t kept_count = 0;
        for (size_t i = 0; i < all_stmts.size(); ++i) {
            const bool keep = is_displayed_stmt(all_stmts[i]);
            if (static_cast<int32_t>(i) == ordinal - 1) {
                if (keep) {
                    kept_idx = kept_count;
                    matched_offset = all_stmts[i].offset;
                }
                break;
            }
            if (keep) ++kept_count;
        }
    }
    if (kept_idx < 0) return -1;

    auto trim_ws = [](std::string_view v) {
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r')) v.remove_prefix(1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.remove_suffix(1);
        return v;
    };
    int32_t sub_row = -1;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* nm = algui_code_editor_cell_text(ce, r, 0);
        if (!nm) continue;
        const std::string_view nv = trim_ws(nm);
        if (nv == h.name || (nv.size() > h.name.size() && nv.rfind(h.name, 0) == 0 &&
            (nv[h.name.size()] == ',' || nv[h.name.size()] == ' ' ||
             nv.compare(h.name.size(), 3, "，") == 0))) {
            sub_row = r;
            break;
        }
    }
    if (sub_row < 0) return -1;
    int32_t cur = 0;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
        if (dk == ALGUI_CODE_DECL_SUB) break;
        if (dk != ALGUI_CODE_DECL_NONE) continue;
        const char* txt = algui_code_editor_cell_text(ce, r, 0);
        if (!txt) continue;
        const std::string_view tv = trim_ws(txt);
        if (tv.empty()) continue;
        if (cur == kept_idx) {
            if (out_stmt_offset) *out_stmt_offset = matched_offset;
            return r;
        }
        ++cur;
    }
    return -1;
}


// 错误列表“行”列显示：已打开代码页实时按当前编辑器物理行解析；未打开页沿用重映射后的整页行号。
int32_t error_diag_display_line(const IdeApp& app, const core::BuildDiagnostic& diag) {
    const int32_t line = diag.line;
    if (diag.file.empty()) return line;
    const DocTabInfo* dtab = nullptr;
    for (const auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.editor &&
            diag_file_matches_doc_title(diag.file, tab.title)) {
            dtab = &tab;
            break;
        }
    }
    if (!dtab) return line;
    const int32_t r = resolve_diagnostic_editor_row(app, *dtab, diag);
    if (r >= 0) return r + 1;
    // 兜底：commit 阶段只有“第 N 条语句”且行号缺失时，按“程序集 › 子程序”名定位
    if (line <= 0) {
        int32_t ordinal = 0;
        if (parse_diag_statement_ordinal(diag.message, ordinal)) {
            const std::string_view fv(diag.file);
            constexpr std::string_view kSepU8 = " › ";
            constexpr std::string_view kSepAscii = " > ";
            size_t sep_len = 0;
            size_t sp = fv.find(kSepU8);
            if (sp != std::string_view::npos) {
                sep_len = kSepU8.size();
            } else {
                sp = fv.find(kSepAscii);
                if (sp != std::string_view::npos) sep_len = kSepAscii.size();
            }
            if (sp != std::string_view::npos) {
                std::string_view sub_v = fv.substr(sp + sep_len);
                while (!sub_v.empty() && (sub_v.front() == ' ' || sub_v.front() == '\t')) sub_v.remove_prefix(1);
                while (!sub_v.empty() && (sub_v.back() == ' ' || sub_v.back() == '\t')) sub_v.remove_suffix(1);
                const auto& prog = app.project_doc.raw.program;
                if (dtab->asm_index >= 0 && static_cast<size_t>(dtab->asm_index) < prog.assemblies.size()) {
                    const auto aid = prog.assemblies[static_cast<size_t>(dtab->asm_index)].id;
                    for (const auto& h : prog.handlers) {
                        if (h.assembly == aid && h.name == sub_v) {
                            const int32_t rr = resolve_statement_ordinal_editor_row(
                                app, *dtab, h, ordinal, true, nullptr);
                            if (rr >= 0) return rr + 1;
                        }
                    }
                }
            }
        }
    }
    return line;
}


void sync_diag_message_editor_line(std::string& message, int32_t editor_line) {
    if (editor_line <= 0 || message.empty()) return;
    // 将编译器无 sourceMap 时按底层二进制语句流打印的 “第 N 条语句” 同步为编辑器真实整页行号 “第 <editor_line> 行”，
    // 消除编辑器红点、错误列表“行”列与错误说明文字三套数字打架的问题。
    constexpr std::string_view kSuffix = " 条语句";
    const std::string replacement = "第 " + std::to_string(editor_line) + " 行";
    const auto replace_pattern = [&](std::string_view prefix) {
        size_t pos = 0;
        while ((pos = message.find(prefix, pos)) != std::string::npos) {
            const size_t digits_start = pos + prefix.size();
            size_t q = digits_start;
            while (q < message.size() && message[q] >= '0' && message[q] <= '9') ++q;
            if (q > digits_start && message.compare(q, kSuffix.size(), kSuffix) == 0) {
                const size_t lead = prefix.size() - std::string_view("第 ").size();
                message.replace(pos + lead, (q + kSuffix.size()) - (pos + lead), replacement);
                pos += lead + replacement.size();
            } else {
                pos = digits_start;
            }
        }
    };
    replace_pattern(" 第 ");
    replace_pattern("（第 ");
}


int32_t resolve_diagnostic_editor_row(const IdeApp& app, const DocTabInfo& tab,
                                      const core::BuildDiagnostic& diag) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return -1;
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    if (rc <= 0) return -1;

    auto is_nonblank_stmt = [&](int32_t r) -> bool {
        if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_NONE) return false;
        const char* txt = algui_code_editor_cell_text(ce, r, 0);
        if (!txt) return false;
        while (*txt == ' ' || *txt == '\t' || *txt == '\r' || *txt == '\n') ++txt;
        return *txt != '\0';
    };
    auto find_sub_row = [&](std::string_view sub_name) -> int32_t {
        for (int32_t r = 0; r < rc; ++r) {
            if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
                const char* nm = algui_code_editor_cell_text(ce, r, 0);
                if (nm && sub_name == nm) return r;
            }
        }
        return -1;
    };
    auto find_nth_in_section = [&](int32_t start_row, int32_t stop_dk,
                                   int32_t want_dk, int32_t nth) -> int32_t {
        if (nth < 0) return start_row;
        int32_t seen = 0;
        for (int32_t r = start_row + 1; r < rc; ++r) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            if (stop_dk != ALGUI_CODE_DECL_NONE && dk == stop_dk) break;
            if (dk == want_dk) {
                if (seen == nth) return r;
                ++seen;
            }
        }
        return start_row;
    };

    using TK = core::BuildDiagTargetKind;
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        switch (diag.target_kind) {
            case TK::GlobalVariable: {
                if (tab.key != "code:globals") return -1;
                if (diag.item_index >= 0) {
                    int32_t seen = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_GLOBAL) {
                            if (seen == diag.item_index) return r;
                            ++seen;
                        }
                    }
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::DataType:
            case TK::DataTypeMember: {
                if (tab.key != "code:datatypes") return -1;
                std::string dt_name;
                int32_t dt_visible_ordinal = -1;
                int32_t visible_seen = 0;
                for (const auto& dt : prog.dataTypes) {
                    if (dt.flags & 0x02u) continue;
                    if (dt.id == diag.owner_id) {
                        dt_name = dt.name;
                        dt_visible_ordinal = visible_seen;
                        break;
                    }
                    ++visible_seen;
                }
                int32_t dt_row = -1;
                if (dt_visible_ordinal >= 0) {
                    int32_t seen_rows = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DATA_TYPE) {
                            if (seen_rows == dt_visible_ordinal) {
                                const char* nm = algui_code_editor_cell_text(ce, r, 0);
                                if (dt_name.empty() || (nm && dt_name == nm)) {
                                    dt_row = r;
                                }
                                break;
                            }
                            ++seen_rows;
                        }
                    }
                }
                if (dt_row < 0 && !dt_name.empty()) {
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DATA_TYPE) {
                            const char* nm = algui_code_editor_cell_text(ce, r, 0);
                            if (nm && dt_name == nm) { dt_row = r; break; }
                        }
                    }
                }
                if (dt_row >= 0) {
                    if (diag.target_kind == TK::DataType) return dt_row;
                    return find_nth_in_section(dt_row, ALGUI_CODE_DECL_DATA_TYPE,
                                               ALGUI_CODE_DECL_MEMBER, diag.item_index);
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::DllParameter: {
                if (tab.key != "code:dll") return -1;
                std::string dll_name;
                for (const auto& dll : prog.dllCommands) {
                    if (dll.id == diag.owner_id) { dll_name = dll.name; break; }
                }
                int32_t dll_row = -1;
                if (!dll_name.empty()) {
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DLL_CMD) {
                            const char* nm = algui_code_editor_cell_text(ce, r, 0);
                            if (nm && dll_name == nm) { dll_row = r; break; }
                        }
                    }
                }
                if (dll_row >= 0) {
                    return find_nth_in_section(dll_row, ALGUI_CODE_DECL_DLL_CMD,
                                               ALGUI_CODE_DECL_DLL_PARAM, diag.item_index);
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::AssemblyVariable: {
                if (tab.asm_index < 0 ||
                    static_cast<size_t>(tab.asm_index) >= prog.assemblies.size()) return -1;
                if (prog.assemblies[static_cast<size_t>(tab.asm_index)].id != diag.owner_id) return -1;
                if (diag.item_index >= 0) {
                    int32_t seen = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_ASSEMBLY_VAR) {
                            if (seen == diag.item_index) return r;
                            ++seen;
                        }
                    }
                }
                return 0;
            }
            case TK::Subroutine:
            case TK::Parameter:
            case TK::LocalVariable:
            case TK::Statement:
            case TK::None: {
                if (diag.handler_id != 0) {
                    if (tab.asm_index < 0 ||
                        static_cast<size_t>(tab.asm_index) >= prog.assemblies.size()) return -1;
                    const auto* h = prog.FindHandler(diag.handler_id);
                    if (!h || prog.assemblies[static_cast<size_t>(tab.asm_index)].id != h->assembly) {
                        return -1;
                    }
                    const int32_t sub_row = find_sub_row(h->name);
                    if (sub_row < 0) return -1;
                    if (diag.target_kind == TK::Subroutine) return sub_row;
                    if (diag.target_kind == TK::Statement) {
                        // easycl 在快照 .e 上恢复待编译语句后会改变后续语句的字节偏移，
                        // 但语句序号保持不变；优先用“第 N 条语句”定位，避免错行。
                        int32_t ordinal = 0;
                        if (parse_diag_statement_ordinal(diag.message, ordinal)) {
                            const int32_t r = resolve_statement_ordinal_editor_row(
                                app, tab, *h, ordinal, true, nullptr);
                            if (r >= 0) return r;
                        }
                    }
                    if (diag.target_kind == TK::Parameter) {
                        return find_nth_in_section(sub_row, ALGUI_CODE_DECL_SUB,
                                                   ALGUI_CODE_DECL_PARAM, diag.item_index);
                    }
                    if (diag.target_kind == TK::LocalVariable) {
                        return find_nth_in_section(sub_row, ALGUI_CODE_DECL_SUB,
                                                   ALGUI_CODE_DECL_LOCAL, diag.item_index);
                    }
                    // Statement（按 stmt_offset 精准映射至非空语句行；与调试器 1:1 对齐）
                    const auto stmt_rows = core::collect_handler_statement_rows(
                        *h, app.project_doc.raw.Charset());
                    int32_t stmt_idx = -1;
                    for (size_t i = 0; i < stmt_rows.size(); ++i) {
                        if (stmt_rows[i].offset == diag.stmt_offset) {
                            stmt_idx = static_cast<int32_t>(i);
                            break;
                        }
                        if (stmt_rows[i].offset <= diag.stmt_offset) {
                            stmt_idx = static_cast<int32_t>(i);
                        }
                    }
                    if (stmt_idx < 0 && diag.line > 0) stmt_idx = diag.line - 1;
                    if (stmt_idx < 0) return sub_row;
                    int32_t cur_body = 0;
                    int32_t last_body = sub_row;
                    for (int32_t r = sub_row + 1; r < rc; ++r) {
                        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
                        if (dk == ALGUI_CODE_DECL_SUB) break;
                        if (is_nonblank_stmt(r)) {
                            last_body = r;
                            if (cur_body == stmt_idx) return r;
                            ++cur_body;
                        }
                    }
                    return last_body;
                }
                break;
            }
        }
    }

    // 兜底：代码页实时语法错误或合成诊断（无 handler_id，按标签名 + 1 基整页行号匹配）
    if (diag.target_kind == TK::None && diag.handler_id == 0 && !diag.file.empty() &&
        diag_file_matches_doc_title(diag.file, tab.title) && diag.line > 0) {
        return std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
    }
    return -1;
}


void remap_build_diagnostics_to_editor_lines(IdeApp& app, std::vector<core::BuildDiagnostic>& diags) {
    if (diags.empty() || !app.has_loaded_project) return;
    using TK = core::BuildDiagTargetKind;
    const auto& prog = app.project_doc.raw.program;

    auto find_asm_index_by_id = [&](uint32_t asm_id) -> int32_t {
        for (size_t i = 0; i < prog.assemblies.size(); ++i) {
            if (prog.assemblies[i].id == asm_id) return static_cast<int32_t>(i);
        }
        return -1;
    };

    struct TargetPage {
        std::string key;
        int32_t     asm_index = -1;
    };
    auto resolve_target_page = [&](const core::BuildDiagnostic& d) -> TargetPage {
        switch (d.target_kind) {
            case TK::GlobalVariable:
                return {"code:globals", -1};
            case TK::DataType:
            case TK::DataTypeMember:
                return {"code:datatypes", -1};
            case TK::DllParameter:
                return {"code:dll", -1};
            case TK::AssemblyVariable:
                if (d.owner_id != 0) {
                    const int32_t ai = find_asm_index_by_id(d.owner_id);
                    if (ai >= 0) return {ai == 0 ? "code:main" : ("code:asm:" + std::to_string(ai)), ai};
                }
                return {};
            case TK::Subroutine:
            case TK::Parameter:
            case TK::LocalVariable:
            case TK::Statement:
            case TK::None:
                if (d.handler_id != 0) {
                    if (const auto* h = prog.FindHandler(d.handler_id)) {
                        const int32_t ai = find_asm_index_by_id(h->assembly);
                        if (ai >= 0) return {ai == 0 ? "code:main" : ("code:asm:" + std::to_string(ai)), ai};
                    }
                }
                return {};
        }
        return {};
    };

    // 1) 优先用已打开的实时代码页签重映射（保留未保存编辑后的精确行号）；
    //    未打开的目标页收集下来，按页签分组通过隐藏的临时代码编辑器一次性按同源排版换算。
    std::unordered_map<std::string, std::pair<TargetPage, std::vector<size_t>>> closed_groups;
    for (size_t idx = 0; idx < diags.size(); ++idx) {
        auto& diag = diags[idx];
        const TargetPage tp = resolve_target_page(diag);
        if (tp.key.empty()) continue;

        int32_t mapped_row = -1;
        bool found_open_tab = false;
        for (const auto& tab : app.doc_list) {
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
            const bool tab_match = (tp.asm_index >= 0)
                ? (tab.asm_index == tp.asm_index)
                : (tab.key == tp.key);
            if (!tab_match) continue;
            found_open_tab = true;
            mapped_row = resolve_diagnostic_editor_row(app, tab, diag);
            break;
        }
        if (found_open_tab) {
            if (mapped_row >= 0) {
                if (diag.target_kind == TK::Statement && diag.handler_id != 0) {
                    int32_t ord = 0;
                    if (parse_diag_statement_ordinal(diag.message, ord)) {
                        if (const auto* h = prog.FindHandler(diag.handler_id)) {
                            uint32_t pre_off = 0;
                            for (const auto& tab : app.doc_list) {
                                if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
                                const bool tab_match = (tp.asm_index >= 0)
                                    ? (tab.asm_index == tp.asm_index)
                                    : (tab.key == tp.key);
                                if (!tab_match) continue;
                                if (resolve_statement_ordinal_editor_row(
                                        app, tab, *h, ord, true, &pre_off) >= 0) {
                                    diag.stmt_offset = pre_off;
                                }
                                break;
                            }
                        }
                    }
                }
                diag.line = mapped_row + 1;
                sync_diag_message_editor_line(diag.message, diag.line);
            }
        } else {
            auto& entry = closed_groups[tp.key];
            entry.first = tp;
            entry.second.push_back(idx);
        }
    }

    // 2) 对尚未打开的代码页签：直接从内存工程模型格式化并交由隐藏临时代码编辑器按 1:1 规则算出行号，
    //    确保“页签没打开直接编译”也能显示与代码编辑器完全一致的整页行号。
    if (!closed_groups.empty() && app.window) {
        alg_widget root = alg_window_root(app.window);
        if (root) {
            const alg_rect zero{0, 0, 0, 0};
            alg_widget scratch_ce = alg_widget_create_ex(root, ALGUI_CLASS_CODE_EDITOR, &zero);
            if (scratch_ce) {
                alg_widget_set_visible(scratch_ce, 0);
                alg_widget_set_focusable(scratch_ce, 0);
                for (const auto& [key, grp] : closed_groups) {
                    const TargetPage& tp = grp.first;
                    std::string src;
                    if (tp.asm_index >= 0) {
                        src = ec::core::format_assembly_source(
                            app.project_doc.raw, static_cast<size_t>(tp.asm_index), &app.sdk_meta);
                    } else if (tp.key == "code:globals") {
                        src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
                    } else if (tp.key == "code:datatypes") {
                        src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
                    } else if (tp.key == "code:dll") {
                        src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
                    }
                    if (src.empty()) continue;
                    int32_t err_ln = 0;
                    if (!algui_code_editor_load_source(scratch_ce, src.c_str(), &err_ln)) continue;

                    DocTabInfo temp_tab{};
                    temp_tab.kind = DocTabInfo::Kind::Code;
                    temp_tab.key = tp.key;
                    temp_tab.asm_index = tp.asm_index;
                    temp_tab.editor = scratch_ce;
                    for (size_t idx : grp.second) {
                        auto& diag = diags[idx];
                        const int32_t row = resolve_diagnostic_editor_row(app, temp_tab, diag);
                        if (row >= 0) {
                            if (diag.target_kind == TK::Statement && diag.handler_id != 0) {
                                int32_t ord = 0;
                                if (parse_diag_statement_ordinal(diag.message, ord)) {
                                    if (const auto* h = prog.FindHandler(diag.handler_id)) {
                                        uint32_t pre_off = 0;
                                        if (resolve_statement_ordinal_editor_row(
                                                app, temp_tab, *h, ord, true, &pre_off) >= 0) {
                                            diag.stmt_offset = pre_off;
                                        }
                                    }
                                }
                            }
                            diag.line = row + 1;
                            sync_diag_message_editor_line(diag.message, diag.line);
                        }
                    }
                }
                alg_widget_destroy(scratch_ce);
            }
        }
    }

    // 3) 重映射完成后去重，防止同一错误因来源不同产生重复行
    std::unordered_set<std::string> seen;
    std::vector<core::BuildDiagnostic> deduped;
    deduped.reserve(diags.size());
    for (auto& d : diags) {
        const std::string key = std::to_string(d.kind) + "|" + d.code + "|" + d.file + "|" +
                                d.message + "|" + std::to_string(d.line);
        if (seen.insert(key).second) {
            deduped.push_back(std::move(d));
        }
    }
    diags = std::move(deduped);
}


void apply_build_diagnostics_to_editor(const IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return;
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    const uint32_t diag_mask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    for (int32_t r = 0; r < rc; ++r) {
        const uint32_t fl = algui_code_editor_row_flags(ce, r);
        if (fl & diag_mask) {
            algui_code_editor_set_row_flags(ce, r, fl & ~diag_mask);
        }
    }
    for (const auto& d : app.build_diagnostics) {
        if (d.kind != 0 && d.kind != 1) continue;
        const int32_t r = resolve_diagnostic_editor_row(app, tab, d);
        if (r < 0 || r >= rc) continue;
        const uint32_t fl = algui_code_editor_row_flags(ce, r);
        const uint32_t add = (d.kind == 0) ? ALGUI_CODE_ROW_ERROR : ALGUI_CODE_ROW_WARNING;
        algui_code_editor_set_row_flags(ce, r, fl | add);
    }
}


void apply_build_diagnostics_to_all_editors(const IdeApp& app) {
    for (const auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.editor) {
            apply_build_diagnostics_to_editor(app, tab);
        }
    }
}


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
                if (app.debug_ticker) alg_widget_request_frame(app.debug_ticker, 16.0f);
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



void sync_context_for_active_tab(IdeApp& app, int32_t tab_idx) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    app.last_caret_row = -1;
    app.last_caret_col = -1;
    bind_active_locate_bar(app, tab_idx);
    // 悬浮到独立窗口的面板保持用户放置，不随页面切换自动隐藏
    const bool toolbox_floating =
        app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
    const bool align_tb_floating =
        app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
    if (app.empty_workspace) {
        if (app.dock && app.slot_toolbox && !toolbox_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
        }
        if (app.dock && app.slot_align_tb && !align_tb_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
        }
        if (app.dock && app.slot_prog) {
            algui::DockPane(app.dock).select(app.slot_prog);
        }
        sync_toolbar_state(app);
        refresh_locate_toolbar(app);
        sync_status_and_title(app);
        return;
    }
    const bool valid_tab = tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size();
    const bool is_designer = !is_project_windowless(app) &&
                             (valid_tab ? (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Form)
                                        : (tab_idx == 0));
    if (valid_tab && !is_designer) {
        // 补全和成员查找直接读取工程中的组件表，切到代码页时也要包含刚拖入的控件。
        if (std::any_of(app.doc_list.begin(), app.doc_list.end(), [&](const auto& tab) {
                return tab.kind == DocTabInfo::Kind::Form && tab.form_index == app.active_form_index &&
                       tab.unsaved;
            })) {
            (void)sync_active_form_to_doc(app);
        }
        if (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Code) {
            app.last_code_tab_index = tab_idx;
        }
    }
    // 窗口组件箱：设计页显示、代码页隐藏；对齐工具条与设计器页面绑定显示/隐藏（悬浮窗不自动隐藏）
    if (app.dock && app.slot_toolbox && !toolbox_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, is_designer && app.toolbox_visible_pref);
    }
    if (app.dock && app.slot_align_tb && !align_tb_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, is_designer && !using_mobile_native(app));
    }
    // 左侧停靠页自动切换：切到设计器页时显示「属性」，切到代码页时仅在当前停在「属性」页才切回「程序」（不打断正在查看「支持库」）
    if (app.dock) {
        if (is_designer) {
            if (app.slot_prop) algui::DockPane(app.dock).select(app.slot_prop);
        } else if (app.slot_prog && app.slot_prop &&
                   algui_dock_selected(app.dock, app.slot_prop) == app.slot_prop) {
            algui::DockPane(app.dock).select(app.slot_prog);
        }
    }
    sync_toolbar_state(app);
    if (is_designer) {
        if (using_universal(app)) {
            universal::activate(app, tab_idx);
        } else if (using_mobile_native(app)) {
            mobile_designer::activate(app, tab_idx);
        } else if (valid_tab) {
            const auto& tab = app.doc_list[static_cast<size_t>(tab_idx)];
            const bool switching_form = (tab.form_index >= 0 && tab.form_index != app.active_form_index);
            if (app.fne_host.core_loaded() && !app.safe_view_only) {
                if (switching_form &&
                    std::any_of(app.doc_list.begin(), app.doc_list.end(), [&](const auto& prev_tab) {
                        return prev_tab.kind == DocTabInfo::Kind::Form &&
                               prev_tab.form_index == app.active_form_index &&
                               prev_tab.unsaved;
                    })) {
                    (void)sync_active_form_to_doc(app);
                }
                if (app.fne_host.is_bridged()) {
                    if (tab.form_id != 0) {
                        if (!app.fne_host.has_form(tab.form_id) && tab.form_index >= 0 &&
                            static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                            std::string ferr;
                            app.fne_host.set_grid_options(app.show_grid, 8, 8);
                            (void)app.fne_host.load_form_from_project(
                                alg_native_handle{},
                                app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)], ferr);
                        }
                        if (app.fne_host.has_form(tab.form_id)) {
                            const bool same_form = (app.fne_host.active_form_id() == tab.form_id);
                            app.fne_host.set_active_form(tab.form_id);
                            if (tab.form_index >= 0) app.active_form_index = tab.form_index;
                            if (!app.fne_host.live_units().empty()) {
                                app.form_w = std::max<int32_t>(120, app.fne_host.live_units().front().width);
                                app.form_h = std::max<int32_t>(100, app.fne_host.live_units().front().height);
                                app.form_title = app.fne_host.live_units().front().name;
                            }
                            if (!same_form) {
                                app.selected_live_unit = 0u;
                                app.selected_live_units.clear();
                            }
                            const size_t keep_sel = (same_form && app.selected_live_unit < app.fne_host.live_units().size())
                                                        ? app.selected_live_unit
                                                        : 0u;
                            refresh_prop_target_combo(app, keep_sel);
                        }
                    }
                } else if (switching_form && tab.form_index >= 0 &&
                           static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                    std::string ferr;
                    const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
                    app.active_form_index = tab.form_index;
                    if (app.fne_host.load_form_from_project(
                            nh, app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)], ferr)) {
                        if (!app.fne_host.live_units().empty()) {
                            app.form_w = std::max<int32_t>(120, app.fne_host.live_units().front().width);
                            app.form_h = std::max<int32_t>(100, app.fne_host.live_units().front().height);
                            app.form_title = app.fne_host.live_units().front().name;
                        }
                        app.selected_live_unit = 0u;
                        app.selected_live_units.clear();
                        refresh_prop_target_combo(app, 0u);
                    }
                }
            } else if (tab.form_index >= 0) {
                // Linux（无 32 位 Win32 FNE 宿主）或安全只读模式下，同步更新活动窗体索引与基础几何
                app.active_form_index = tab.form_index;
                if (app.project_doc.loaded &&
                    static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                    const auto& f = app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)];
                    app.form_title = f.name.empty() ? ("窗口" + std::to_string(tab.form_index)) : f.name;
                    if (!f.units.empty()) {
                        app.form_w = std::clamp(f.units.front().width > 0 ? f.units.front().width : 380, 140, 4096);
                        app.form_h = std::clamp(f.units.front().height > 0 ? f.units.front().height : 250, 100, 4096);
                    }
                }
            }
        }
        alg_widget page = valid_tab ? app.doc_list[static_cast<size_t>(tab_idx)].page : app.form_page;
        if (page) algui_layout_apply(page);
        sync_native_form(app);
        if (using_universal(app) && app.universal.overlay && !app.universal.preview)
            alg_widget_set_focus(app.universal.overlay);
        else if (alg_widget c = active_designer_canvas(app)) alg_widget_set_focus(c);
    }
    if (!is_designer) {
        if (alg_widget ce = app.active_code_editor()) alg_widget_set_focus(ce);
    }
    refresh_locate_toolbar(app);
    sync_toolbar_state(app);
    if (app.err_scope_mode == 1) rebuild_error_list(app);
    sync_status_and_title(app);
}


void select_doc_tab(IdeApp& app, int32_t tab_idx) {
    if (!app.doc_tabs || app.empty_workspace) return;
    const int32_t n = algui_tab_count(app.doc_tabs);
    if (n <= 0) return;
    if (tab_idx < 0 || tab_idx >= n || is_doc_tab_hidden(app, tab_idx)) {
        int32_t fallback = -1;
        for (int32_t i = 0; i < n; ++i) {
            if (!is_doc_tab_hidden(app, i)) {
                fallback = i;
                break;
            }
        }
        if (fallback < 0) return;
        tab_idx = fallback;
    }
    // 编程切页不触发 on_change，由调用方统一同步上下文
    algui_tab_set_selected(app.doc_tabs, tab_idx);
    sync_context_for_active_tab(app, tab_idx);
}


void reveal_and_select_doc_tab(IdeApp& app, int32_t tab_idx) {
    if (!app.doc_tabs || app.empty_workspace) return;
    if (tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size() ||
        tab_idx >= algui_tab_count(app.doc_tabs)) {
        return;
    }
    if (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Form &&
        is_project_windowless(app)) {
        return;
    }
    set_doc_tab_hidden(app, tab_idx, false);
    sync_docs_empty_view(app);
    select_doc_tab(app, tab_idx);
    persist_ide_workspace_state(app);
}


// ---- 暗色 / 亮色主题一键全局同步（主窗 + 标题栏 + 菜单 + 停靠 + 面板 + 对话框） --
void apply_ide_theme(IdeApp& app) {
    const bool lt = app.light_theme;
    active_light_theme() = lt;

    // 1) 主窗与顶层容器背景
    const alg_color win_bg = lt ? alg_color{234, 234, 240, 255} : alg_color{30, 30, 30, 255};
    alg_window_set_background_color(app.window, win_bg);
    if (app.root_col) alg_widget_set_style_color_all(app.root_col, ALG_STYLE_BACKGROUND, win_bg);

    // 2) 主窗自定义标题栏（与 VS 2026 Dark / Light 保持一致）
    if (auto bar = alg_window_title_part(app.window, ALG_TITLE_BAR)) {
        alg_widget_set_style_color_all(bar, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{236, 236, 242, 255} : alg_color{30, 30, 30, 255});
        alg_widget_set_style_color_all(bar, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{54, 54, 54, 255});
    }
    const alg_color title_ink = lt ? alg_color{30, 30, 36, 255} : alg_color{238, 238, 238, 255};
    if (auto lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL)) {
        alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, title_ink);
        alg_widget_set_style_color_all(lbl, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
        alg_widget_set_style_color_all(lbl, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{204, 204, 214, 255} : alg_color{62, 62, 62, 255});
    }
    for (int part = ALG_TITLE_MINIMIZE; part <= ALG_TITLE_CLOSE; ++part) {
        if (auto btn = alg_window_title_part(app.window, part)) {
            const alg_color hv = (part == ALG_TITLE_CLOSE)
                                     ? alg_color{196, 43, 28, 255}
                                     : (lt ? alg_color{218, 218, 228, 255} : alg_color{54, 54, 54, 255});
            alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, title_ink);
            if (part == ALG_TITLE_CLOSE) {
                alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_HOVER);
                alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_PRESSED);
            }
            alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, hv);
        }
    }

    // 3) 标题栏菜单条与弹出菜单
    if (app.theme_switch) {
        const int32_t want_night = lt ? 0 : 1;
        if (algui_switch_is_on(app.theme_switch) != want_night) {
            algui_switch_set_on(app.theme_switch, want_night);
        }
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BACKGROUND,
                                   {184, 188, 198, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BACKGROUND,
                                   {22, 23, 28, 255}, ALG_STATE_CHECKED);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{154, 158, 170, 255} : alg_color{66, 68, 78, 255},
                                   ALG_STATE_NORMAL);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{154, 158, 170, 255} : alg_color{66, 68, 78, 255},
                                   ALG_STATE_CHECKED);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255},
                                   ALG_STATE_HOVER);
    }
    sync_title_theme_switcher(app);
    if (app.menu_bar) {
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_TEXT,
                                       lt ? alg_color{32, 32, 38, 255} : alg_color{236, 236, 236, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_FG,
                                       lt ? alg_color{20, 20, 24, 255} : alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER,
                                       lt ? alg_color{222, 222, 232, 255} : alg_color{54, 54, 54, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_BG,
                                       lt ? alg_color{214, 214, 226, 255} : alg_color{64, 64, 64, 255});
    }
    style_title_module_quick_button(app);
    for (alg_widget m : app.popup_menus) {
        if (!m) continue;
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BG,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BORDER,
                                       lt ? alg_color{204, 204, 214, 255} : alg_color{68, 68, 68, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_TEXT,
                                       lt ? alg_color{30, 30, 36, 255} : alg_color{234, 234, 234, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_HOVER,
                                       lt ? alg_color{232, 228, 250, 255} : alg_color{59, 59, 64, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_DISABLED,
                                       lt ? alg_color{160, 160, 172, 255} : alg_color{118, 118, 124, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SHORTCUT,
                                       lt ? alg_color{116, 116, 128, 255} : alg_color{154, 154, 162, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SEP,
                                       lt ? alg_color{224, 224, 232, 255} : alg_color{64, 64, 68, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_ARROW,
                                       lt ? alg_color{108, 108, 122, 255} : alg_color{176, 176, 184, 255});
        alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_CHECK,
                                       lt ? alg_color{86, 73, 176, 255} : alg_color{138, 126, 224, 255});
    }

    // Dock 停靠系统与工具条配色
    if (app.dock) {
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_BG, win_bg);
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_SELECTED,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{38, 38, 38, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_HOVER,
                                       lt ? alg_color{224, 224, 234, 255} : alg_color{50, 50, 54, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_TEXT,
                                       lt ? alg_color{86, 86, 98, 255} : alg_color{164, 164, 164, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACTIVE_TEXT,
                                       lt ? alg_color{24, 24, 30, 255} : alg_color{242, 242, 242, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACCENT,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_BORDER,
                                       lt ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
        for (auto& d : app.doc_list) {
            if (d.nav_bottom_line) {
                alg_widget_set_style_color_all(d.nav_bottom_line, ALG_STYLE_BACKGROUND,
                    lt ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
            }
        }
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_ACTIVE_BORDER,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, "dock-card-bg",
                                       lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_CLOSE_HOVER, {196, 43, 28, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_COLOR,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_BG,
                                       lt ? alg_color{250, 250, 254, 244} : alg_color{38, 38, 38, 244});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_PREVIEW_COLOR,
                                       lt ? alg_color{99, 82, 220, 48} : alg_color{145, 132, 238, 62});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_SPLITTER_HANDLE_COLOR, win_bg);
    }
    for (alg_widget slot : {app.slot_hint, app.slot_output}) {
        if (!slot) continue;
        alg_widget_set_style_color_all(slot, "dock-card-bg",
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{31, 31, 33, 255});
    }
    for (alg_widget slot : {app.slot_std_tb, app.slot_build_tb, app.slot_align_tb}) {
        if (!slot) continue;
        alg_widget_set_style_color_all(slot, ALGUI_STYLE_BAR_BG,
                                       lt ? alg_color{247, 247, 250, 255} : alg_color{37, 37, 39, 255});
        alg_widget_set_style_color_all(slot, "dock-strip-background", win_bg);
        alg_widget_set_style_color_all(slot, "dock-strip-border",
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{52, 52, 56, 255});
        alg_widget_set_style_color(slot, "dock-grip-color",
                                   lt ? alg_color{154, 154, 166, 255} : alg_color{96, 96, 104, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(slot, "dock-grip-color",
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_HOVER);
    }
    for (alg_widget bar : {app.std_toolbar, app.align_toolbar}) {
        if (!bar) continue;
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_LINE,
                                       lt ? alg_color{208, 208, 218, 255} : alg_color{62, 62, 68, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_HOVER,
                                       lt ? alg_color{228, 228, 238, 255} : alg_color{53, 53, 59, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_CHECKED,
                                       lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_color_all(bar, "bar-checked-border",
                                       lt ? alg_color{154, 144, 218, 255} : alg_color{114, 102, 196, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_TEXT,
                                       lt ? alg_color{32, 32, 38, 255} : alg_color{228, 228, 230, 255});
    }
    if (app.std_toolbar) {
        const float y_std = lt ? 32.0f : 0.0f;
        for (const auto& [idx, col] : app.std_tb_icon_slots) {
            const alg_rect reg{16.0f * col, y_std, 16.0f, 16.0f};
            algui_toolbar_set_item_icon_region(app.std_toolbar, idx, &reg);
        }
    }
    if (app.align_toolbar) {
        const float y_aln = lt ? 48.0f : 16.0f;
        for (const auto& [idx, col] : app.align_tb_icon_slots) {
            const alg_rect reg{16.0f * col, y_aln, 16.0f, 16.0f};
            algui_toolbar_set_item_icon_region(app.align_toolbar, idx, &reg);
        }
    }
    if (app.build_run_btn) {
        alg_image ico = lt ? app.build_run_icon_light : app.build_run_icon_dark;
        if (ico) algui_icon_button_set_icon(app.build_run_btn, ico);
    }
    if (app.build_compile_btn) {
        alg_image ico = lt ? app.build_comp_icon_light : app.build_comp_icon_dark;
        if (ico) algui_icon_button_set_icon(app.build_compile_btn, ico);
    }

    // 中央文档页签配色
    if (app.doc_tabs) {
        if (lt) {
            algui::Tab(app.doc_tabs)
                .palette({234, 234, 240, 255}, {255, 255, 255, 255}, {255, 255, 255, 255},
                         {244, 244, 248, 255}, {84, 84, 96, 255}, {24, 24, 30, 255},
                         {210, 210, 218, 255})
                .accent({99, 82, 220, 255}, {188, 188, 198, 255});
            alg_widget_set_style_color_all(app.doc_tabs, "tab-frame-color", {0, 0, 0, 0});
        } else {
            algui::Tab(app.doc_tabs)
                .palette({30, 30, 30, 255}, {40, 40, 41, 255}, {40, 40, 41, 255},
                         {53, 53, 53, 255}, {168, 168, 168, 255}, {245, 245, 245, 255},
                         {58, 58, 58, 255})
                .accent({145, 132, 238, 255}, {72, 72, 76, 255});
            alg_widget_set_style_color_all(app.doc_tabs, "tab-frame-color", {0, 0, 0, 0});
        }
    }

    // 6) 所有已打开代码编辑器标签同步 VS 2026 Dark / Light 语法配色（含用户自定义覆盖）+ 补全与参数签名浮层
    for (const auto& doc : app.doc_list) {
        if (doc.editor) apply_code_editor_appearance(app, doc.editor);
    }
    if (app.code_editor) apply_code_editor_appearance(app, app.code_editor);
    app.intellisense.apply_theme(lt);
    app.sig_help.apply_theme(lt);
    app.hover_tip.apply_theme(lt);

    // 7) 属性框内置 VS 2026 Light / Dark 主题
    if (app.prop_grid) {
        if (lt) algui::PropertyGrid(app.prop_grid).vs2026_light_theme();
        else    algui::PropertyGrid(app.prop_grid).vs2026_dark_theme();
    }

    // 8) 底部状态栏
    if (app.statusbar) {
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_BG,
                                       lt ? alg_color{240, 240, 246, 255} : alg_color{36, 36, 36, 255});
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_LINE,
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{56, 56, 56, 255});
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_TEXT,
                                       lt ? alg_color{42, 42, 50, 255} : alg_color{220, 220, 220, 255});
        alg_widget_set_style_color(app.statusbar, ALGUI_STYLE_BAR_HOVER,
                                   lt ? alg_color{224, 224, 236, 255} : alg_color{56, 56, 56, 255}, ALG_STATE_HOVER);
        alg_widget_set_style_color(app.statusbar, ALGUI_STYLE_BAR_HOVER,
                                   lt ? alg_color{212, 212, 228, 255} : alg_color{70, 70, 70, 255}, ALG_STATE_PRESSED);
    }

    // 面板与导航条热换肤及双套图标同步
    const char* css = current_theme_css();
    for (auto& doc : app.decl_docs) {
        doc.reapply_css(css);
    }
    for (alg_widget sb : {app.prog_search, app.lib_search, app.tb_search, app.err_search}) {
        if (sb) alg_widget_set_style_number(sb, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (app.err_search && app.err_search_w.value > 1.0f) {
        alg_widget_set_style_number(app.err_search, ALGUI_STYLE_WIDTH,
                                    std::round(app.err_search_w.value), ALG_STYLE_ANY_STATE);
    }
    for (auto& d : app.doc_list) {
        if (d.nav_doc) d.nav_doc->reapply_css(css);
    }
    if (app.prog_tree) {
        alg_widget_set_style_number(app.prog_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
        algui_tree_begin_update(app.prog_tree);
        algui::Tree t(app.prog_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.prog_model.nodes.size()); ++i) {
            const auto icon = app.prog_model.nodes[static_cast<size_t>(i)].icon;
            t.node_icon(i, app.icon(icon));
            if (icon == CompIcon::Folder) {
                algui_tree_set_node_icon_state(app.prog_tree, i, ALGUI_TREE_ICON_EXPANDED, app.icon(CompIcon::FolderOpen));
            }
        }
        algui_tree_end_update(app.prog_tree);
    }
    if (app.lib_tree) {
        alg_widget_set_style_number(app.lib_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
        algui_tree_begin_update(app.lib_tree);
        algui::Tree t(app.lib_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.lib_model.nodes.size()); ++i)
            t.node_icon(i, app.icon(app.lib_model.nodes[static_cast<size_t>(i)].icon));
        algui_tree_end_update(app.lib_tree);
    }
    if (app.tb_list) rebuild_toolbox(app);
    if (app.doc_tabs) {
        const int32_t tc = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < tc; ++i) {
            const auto& d = app.doc_list[static_cast<size_t>(i)];
            const CompIcon ck = (d.kind == DocTabInfo::Kind::Form) ? CompIcon::FormFile
                              : (d.kind == DocTabInfo::Kind::Code) ? CompIcon::CodeFile
                                                                   : CompIcon::ConstTable;
            algui_tab_set_page_icon(app.doc_tabs, i, app.icon(ck));
        }
    }
    if (app.statusbar) algui::StatusBar(app.statusbar).panel_icon(0, app.icon(CompIcon::ReadyDot));
    if (app.err_list && !app.build_diagnostics.empty()) rebuild_error_list(app);
    if (app.telemetry_view) alg_widget_invalidate(app.telemetry_view);
    if (app.designer_canvas) alg_widget_invalidate(app.designer_canvas);
    refresh_win32_dsl_panel_theme(app);
    universal::refresh_theme(app);
    mobile_designer::refresh_theme(app);
    refresh_ai_panel_theme(app);
    refresh_git_panel_theme(app);
    refresh_all_diff_tabs_theme(app);
    if (auto r = alg_window_root(app.window)) alg_widget_invalidate(r);
}


void rebuild_ide_icon_tables(IdeApp& app) {
    if (!app.engine) return;
    const bool use_phosphor = (app.general_settings.tree_icon_style == "phosphor");
    const size_t count = static_cast<size_t>(CompIcon::Count);
    std::vector<alg_image> new_dark(count, 0);
    std::vector<alg_image> new_light(count, 0);
    for (size_t i = 0; i < count; ++i) {
        new_dark[i]  = make_component_icon(app.engine, static_cast<CompIcon>(i), false, use_phosphor);
        new_light[i] = make_component_icon(app.engine, static_cast<CompIcon>(i), true,  use_phosphor);
    }

    std::vector<alg_image> old_dark = std::move(app.icons);
    std::vector<alg_image> old_light = std::move(app.icons_light);
    app.icons = std::move(new_dark);
    app.icons_light = std::move(new_light);

    // 先把所有持图控件切到新句柄，再释放旧图，确保零悬垂句柄与零泄漏
    if (app.prog_tree) {
        algui_tree_begin_update(app.prog_tree);
        algui::Tree t(app.prog_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.prog_model.nodes.size()); ++i) {
            const auto icon = app.prog_model.nodes[static_cast<size_t>(i)].icon;
            t.node_icon(i, app.icon(icon));
            if (icon == CompIcon::Folder) {
                algui_tree_set_node_icon_state(app.prog_tree, i, ALGUI_TREE_ICON_EXPANDED, app.icon(CompIcon::FolderOpen));
            }
        }
        algui_tree_end_update(app.prog_tree);
    }
    if (app.lib_tree) {
        algui_tree_begin_update(app.lib_tree);
        algui::Tree t(app.lib_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.lib_model.nodes.size()); ++i) {
            t.node_icon(i, app.icon(app.lib_model.nodes[static_cast<size_t>(i)].icon));
        }
        algui_tree_end_update(app.lib_tree);
    }
    if (app.tb_list) rebuild_toolbox(app);
    if (app.doc_tabs) {
        const int32_t tc = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < tc; ++i) {
            const auto& d = app.doc_list[static_cast<size_t>(i)];
            const CompIcon ck = (d.kind == DocTabInfo::Kind::Form) ? CompIcon::FormFile
                              : (d.kind == DocTabInfo::Kind::Code) ? CompIcon::CodeFile
                                                                   : CompIcon::ConstTable;
            algui_tab_set_page_icon(app.doc_tabs, i, app.icon(ck));
        }
    }
    if (app.statusbar) algui::StatusBar(app.statusbar).panel_icon(0, app.icon(CompIcon::ReadyDot));
    if (app.err_list && !app.build_diagnostics.empty()) rebuild_error_list(app);

    for (alg_image img : old_dark)  if (img) alg_image_destroy(img);
    for (alg_image img : old_light) if (img) alg_image_destroy(img);

    if (app.window) {
        if (auto r = alg_window_root(app.window)) alg_widget_invalidate(r);
    }
}

void toggle_ide_theme(IdeApp& app) {
    activate_ide_theme_choice(app, app.light_theme ? "__dark__" : "__light__", !app.suppress_mru_persist);
}


} // namespace easycore_ide
