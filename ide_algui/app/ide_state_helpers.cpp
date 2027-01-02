#include "../../branding/product.h"
#include "ide_app.hpp"
#include "ide_designer_provider.hpp"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"

namespace easycore_ide {

void log_out(IdeApp& app, int32_t lvl, const std::string& msg) {
    if (app.out_console) algui::Console(app.out_console).add(lvl, msg.c_str());
}


bool is_project_windowless(const IdeApp& app) {
    if (using_mobile_native(app)) {
        return app.project_doc.raw.resource.forms.empty();
    }
#ifndef _WIN32
    if (active_designer(app).kind() != DesignerKind::Universal) return true;
#endif
    return app.empty_workspace || win32_design_inactive(app) ||
        (app.has_loaded_project && app.project_doc.raw.resource.forms.empty());
}


bool is_doc_tab_hidden(const IdeApp& app, int32_t idx) {
    if (!app.doc_tabs || idx < 0 || idx >= algui_tab_count(app.doc_tabs)) return true;
    return (algui_tab_page_flags(app.doc_tabs, idx) & ALGUI_TAB_ITEM_HIDDEN) != 0u;
}


void set_doc_tab_hidden(IdeApp& app, int32_t idx, bool hidden) {
    if (!app.doc_tabs || idx < 0 || idx >= algui_tab_count(app.doc_tabs)) return;
    const uint32_t cur = algui_tab_page_flags(app.doc_tabs, idx);
    const uint32_t next = hidden ? (cur | ALGUI_TAB_ITEM_HIDDEN)
                                 : (cur & ~ALGUI_TAB_ITEM_HIDDEN);
    if (next != cur) {
        algui_tab_set_page_flags(app.doc_tabs, idx, next);
    }
}


int32_t count_visible_doc_tabs(const IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    const int32_t n = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
    int32_t cnt = 0;
    for (int32_t i = 0; i < n; ++i) {
        if (!is_doc_tab_hidden(app, i)) ++cnt;
    }
    return cnt;
}


void set_form0_tab_visible(IdeApp& app, bool show_form) {
    if (!app.doc_tabs) return;
    int32_t form0_idx = -1;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].page == app.form_page || app.doc_list[i].key == "form:0") {
            form0_idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (form0_idx < 0 || form0_idx >= algui_tab_count(app.doc_tabs)) return;
    set_doc_tab_hidden(app, form0_idx, !show_form);
}


void sync_docs_empty_view(IdeApp& app) {
    const bool show_welcome = app.empty_workspace;
    const bool show_no_doc = !app.empty_workspace && (count_visible_doc_tabs(app) == 0);
    const bool show_tabs = !show_welcome && !show_no_doc;
    if (app.welcome_panel) alg_widget_set_visible(app.welcome_panel, show_welcome ? 1 : 0);
    if (app.no_doc_panel)  alg_widget_set_visible(app.no_doc_panel, show_no_doc ? 1 : 0);
    if (app.doc_tabs)      alg_widget_set_visible(app.doc_tabs, show_tabs ? 1 : 0);
    if (app.docs_host) algui_layout_apply(app.docs_host);
    if (app.window) {
        if (auto r = alg_window_root(app.window)) {
            algui_layout_apply(r);
            alg_widget_invalidate(r);
        }
    }
}


bool is_ide_project_dirty(const IdeApp& app) {
    if (!app.project_doc.loaded || app.safe_view_only) return false;
    if (app.project_doc.dirty) return true;
    for (const auto& d : app.doc_list) {
        if (d.dirty || d.unsaved) return true;
    }
    return false;
}


void sync_doc_tab_dirty_ui(IdeApp& app, size_t idx) {
    if (!app.doc_tabs || idx >= app.doc_list.size()) return;
    const int32_t tab_i = static_cast<int32_t>(idx);
    if (tab_i >= algui_tab_count(app.doc_tabs)) return;
    const auto& d = app.doc_list[idx];
    const uint32_t cur_flags = algui_tab_page_flags(app.doc_tabs, tab_i);
    const uint32_t next_flags = d.unsaved ? (cur_flags | ALGUI_TAB_ITEM_MODIFIED)
                                          : (cur_flags & ~ALGUI_TAB_ITEM_MODIFIED);
    if (next_flags != cur_flags) {
        algui_tab_set_page_flags(app.doc_tabs, tab_i, next_flags);
    }
    const std::string disp = d.unsaved ? (d.title + " *") : d.title;
    algui_tab_set_page_title(app.doc_tabs, tab_i, disp.c_str());
}


void sync_all_doc_tabs_dirty_ui(IdeApp& app) {
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        sync_doc_tab_dirty_ui(app, i);
    }
}


void mark_doc_tab_unsaved(IdeApp& app, size_t idx) {
    if (app.safe_view_only || is_debug_readonly(app)) return;
    if (idx < app.doc_list.size()) {
        app.doc_list[idx].unsaved = true;
        if (app.doc_list[idx].kind == DocTabInfo::Kind::Code) {
            app.doc_list[idx].dirty = true;
        }
        sync_doc_tab_dirty_ui(app, idx);
    }
    if (app.project_doc.loaded) app.project_doc.dirty = true;
}


void mark_code_editor_unsaved(IdeApp& app, alg_widget ed) {
    if (app.safe_view_only || is_debug_readonly(app)) return;
    if (ed) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].editor == ed) {
                mark_doc_tab_unsaved(app, i);
                return;
            }
        }
    }
    if (app.project_doc.loaded) app.project_doc.dirty = true;
}


void mark_active_form_tab_unsaved(IdeApp& app) {
    if (app.safe_view_only || is_debug_readonly(app)) return;
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form &&
        (active_designer(app).kind() != DesignerKind::Universal ||
         app.doc_list[sel].form_index == app.active_form_index)) {
        mark_doc_tab_unsaved(app, static_cast<size_t>(sel));
        return;
    }
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Form &&
            app.doc_list[i].form_index == app.active_form_index) {
            mark_doc_tab_unsaved(app, i);
            return;
        }
    }
    if (!app.doc_list.empty() && app.doc_list[0].kind == DocTabInfo::Kind::Form) {
        mark_doc_tab_unsaved(app, 0);
        return;
    }
    if (app.project_doc.loaded) app.project_doc.dirty = true;
}


void clear_all_doc_tabs_unsaved(IdeApp& app) {
    for (auto& d : app.doc_list) {
        d.unsaved = false;
    }
    sync_all_doc_tabs_dirty_ui(app);
}


std::string format_statusbar_context_info(const IdeApp& app, bool is_form) {
    if (is_form) {
        if (using_mobile_native(app)) {
            const auto& units = active_designer(app).units(app);
            if (app.selected_live_unit > 0 && app.selected_live_unit < units.size()) {
                const auto& u = units[app.selected_live_unit];
                return "\t" + u.name + " (" + u.type_name + ") · 390×844 dp";
            }
            const std::string pn = !app.form_title.empty() ? app.form_title : "主页面";
            return "\t移动页面: " + pn + " · 390×844 dp";
        }
        const auto& designer = active_designer(app);
        if (designer.is_ready(app)) {
            const auto& units = designer.units(app);
            std::vector<size_t> child_sel;
            for (size_t idx : app.selected_live_units) {
                if (idx > 0 && idx < units.size() &&
                    std::find(child_sel.begin(), child_sel.end(), idx) == child_sel.end()) {
                    child_sel.push_back(idx);
                }
            }
            if (child_sel.empty() && app.selected_live_unit > 0 && app.selected_live_unit < units.size()) {
                child_sel.push_back(app.selected_live_unit);
            }
            if (child_sel.size() == 1u) {
                const auto& u = units[child_sel.front()];
                const bool locked = (u.id != 0u && app.locked_unit_ids.count(u.id) != 0u);
                return "\t" + u.name + "  (" + std::to_string(u.left) + ", " + std::to_string(u.top) +
                       ")  " + std::to_string(u.width) + "×" + std::to_string(u.height) +
                       (locked ? " [锁]" : "");
            }
            if (child_sel.size() > 1u) {
                const auto& u = units[child_sel.front()];
                return "\t已选 " + std::to_string(child_sel.size()) + " 项 · " + u.name + " (" +
                       std::to_string(u.left) + ", " + std::to_string(u.top) + ") " +
                       std::to_string(u.width) + "×" + std::to_string(u.height);
            }
            const auto& root = units.front();
            const std::string fn = !root.name.empty() ? root.name
                                                      : (!app.form_title.empty() ? app.form_title : "_启动窗口");
            return "\t" + fn + "  " + std::to_string(app.form_w) + "×" + std::to_string(app.form_h);
        }
        const std::string fn = !app.form_title.empty() ? app.form_title : "_启动窗口";
        return "\t" + fn + "  " + std::to_string(app.form_w) + "×" + std::to_string(app.form_h);
    }

    alg_widget ce = app.active_code_editor();
    if (ce) {
        int32_t r = -1, c = 0;
        if (!algui_code_editor_active_cell(ce, &r, &c) || r < 0) {
            r = app.last_caret_row;
            c = std::max(0, app.last_caret_col);
        }
        const int32_t nsel = algui_code_editor_selected_row_count(ce);
        if (r >= 0) {
            std::string s = "\t行 " + std::to_string(r + 1) + ", 列 " + std::to_string(std::max(0, c) + 1);
            if (const auto reason = inactive_condition(app, ce, r); !reason.empty())
                return "\t未启用 · " + std::string(reason);
            if (nsel > 1) s += " · 选中 " + std::to_string(nsel) + " 行";
            return s;
        }
        return "\t代码页 (" + std::to_string(algui_code_editor_row_count(ce)) + " 行)";
    }
    return "\t代码页";
}


void sync_statusbar_context_only(IdeApp& app, const char* override_text) {
    if (!app.statusbar) return;
    if (app.empty_workspace || count_visible_doc_tabs(app) == 0) {
        std::string ctx = (override_text && override_text[0])
            ? (override_text[0] == '\t' ? std::string(override_text) : (std::string("\t") + override_text))
            : std::string(app.empty_workspace ? "\t无活动工程" : "\t无已打开文档");
        algui::StatusBar(app.statusbar).panel_text(1, ctx.c_str());
        return;
    }
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0;
    const bool is_form = !is_project_windowless(app) &&
                         ((sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size())
                              ? (app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form)
                              : (sel == 0));
    std::string ctx = (override_text && override_text[0])
        ? (override_text[0] == '\t' ? std::string(override_text) : (std::string("\t") + override_text))
        : format_statusbar_context_info(app, is_form);
    algui::StatusBar(app.statusbar).panel_text(1, ctx.c_str());
}


void sync_statusbar_drag_preview(IdeApp& app, const char* msg, const char* ctx) {
    if (!app.statusbar) return;
    algui::StatusBar sb(app.statusbar);
    if (msg && msg[0] != '\0') sb.panel_text(0, msg);
    if (ctx && ctx[0] != '\0') {
        if (ctx[0] == '\t') {
            sb.panel_text(1, ctx);
        } else {
            std::string t = "\t";
            t += ctx;
            sb.panel_text(1, t.c_str());
        }
    }
}


core::BuildArch active_build_arch(const IdeApp& app) noexcept {
    return core::parse_build_arch_key(app.general_settings.target_arch);
}


core::BuildArch effective_build_arch(const IdeApp& app) noexcept {
    if (!app.empty_workspace && app.project_doc.loaded &&
        (app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::LinuxConsole ||
         app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::LinuxModule)) {
        return core::BuildArch::LinuxX64;
    }
    const auto arch = active_build_arch(app);
    if (core::is_android_arch(arch) && app.project_doc.loaded &&
        app.project_doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp)
        return core::BuildArch::X86;
    return arch;
}


const char* format_build_arch_statusbar(core::BuildArch arch) noexcept {
    switch (arch) {
        case core::BuildArch::X64:      return "\t目标: x64";
        case core::BuildArch::LinuxX64: return "\t目标: Linux x64";
        case core::BuildArch::AndroidX64:    return "\t目标: Android x64";
        case core::BuildArch::AndroidArm64:  return "\t目标: Android ARM64";
        case core::BuildArch::AndroidArmv7a: return "\t目标: Android ARMv7a";
        default:                        return "\t目标: Win32";
    }
}


void sync_build_toolbar(IdeApp& app) {
    if (app.build_bar_syncing) return;
    app.build_bar_syncing = true;
    sync_condition_preview(app);
    const core::BuildArch eff_arch = effective_build_arch(app);
    if (app.build_cfg_cb) {
        const int32_t cfg_idx = (app.build_toolbar_mode == core::BuildMode::Dynamic) ? 1
                              : (app.build_toolbar_mode == core::BuildMode::Static)  ? 2 : 0;
        if (algui_combo_box_selected(app.build_cfg_cb) != cfg_idx) {
            algui_combo_box_set_selected(app.build_cfg_cb, cfg_idx);
        }
    }
    if (app.build_arch_cb) {
        const auto arch_idx = static_cast<int32_t>(eff_arch);
        if (algui_combo_box_selected(app.build_arch_cb) != arch_idx) {
            algui_combo_box_set_selected(app.build_arch_cb, arch_idx);
        }
    }
    if (app.build_run_btn) {
        const char* lbl = nullptr;
        if (core::is_android_arch(eff_arch)) {
            lbl = "ADB 调试";
        } else if (eff_arch == core::BuildArch::LinuxX64) {
#ifdef _WIN32
            lbl = app.build_toolbar_mode == core::BuildMode::Debug ? "WSL 调试" : "交叉编译";
#else
            lbl = app.build_toolbar_mode == core::BuildMode::Debug ? "本地调试" : "运行 ELF";
#endif
        } else {
            lbl = (app.build_toolbar_mode == core::BuildMode::Static)  ? "静态运行"
                : (app.build_toolbar_mode == core::BuildMode::Dynamic) ? "编译运行"
                                                                       : "本地调试";
        }
        alg_widget_set_text(app.build_run_btn, lbl);
    }
    app.build_bar_syncing = false;
}


static std::string project_title_label(const IdeApp& app) {
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) return {};
    const auto p = core::utf8_to_fs_path(app.project_doc.path_utf8);
    if (easy_lang::is_eproj_path(p)) {
        const std::string stem = core::fs_path_to_utf8(p.stem());
        return (stem.empty() ? core::fs_path_to_utf8(p.filename()) : stem) + " [Easy]";
    }
    if (core::is_ez_project_path(p)) {
        const auto manifest = core::resolve_ez_manifest_path(p);
        if (!manifest.empty()) {
            const std::string stem = core::fs_path_to_utf8(manifest.stem());
            if (!stem.empty()) return stem + " [Easy]";
        }
        const auto root = core::resolve_ez_project_root(p);
        const std::string dir_name = core::fs_path_to_utf8(root.filename());
        return (dir_name.empty() ? core::fs_path_to_utf8(p.filename()) : dir_name) + " [Easy]";
    }
    return core::fs_path_to_utf8(p.filename());
}

std::string format_project_title_tooltip(const IdeApp& app) {
    if (app.empty_workspace) {
        return "当前未打开工程";
    }
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) {
        return "内存工程，暂未保存（定时自动保存未生效，按 Ctrl+S 保存到本地）";
    }
    return app.project_doc.path_utf8;
}

static void sync_title_label_tooltip(const IdeApp& app, alg_widget lbl) {
    if (!lbl) return;
    const std::string tip = format_project_title_tooltip(app);
    const char* cur = algui_tooltip_text(lbl);
    if (cur && tip == cur) return;
    if (cur) {
        (void)algui_tooltip_set_text(lbl, tip.c_str());
    } else if (alg_widget tip_w = algui_tooltip_attach(lbl, tip.c_str())) {
        alg_widget_set_style_number(tip_w, ALGUI_STYLE_TOOLTIP_MAX_W, 540.0f, ALG_STYLE_ANY_STATE);
    }
}

void sync_status_and_title(IdeApp& app, const char* msg, const char* ctx_override) {
    sync_toolbar_state(app);
    sync_build_toolbar(app);
    static const char* kModeNames[] = {"报表", "列表", "图标", "平铺"};
    char mode_buf[48];
    const auto* ds = find_designer_subsystem(app);
    const alg_list_view_mode tb_mode = ds ? ds->toolbox_mode : ALG_LIST_VIEW_LIST;
    std::snprintf(mode_buf, sizeof(mode_buf), "\t组件箱: %s",
                  kModeNames[static_cast<int>(tb_mode) & 3]);
    const char* arch_panel = format_build_arch_statusbar(effective_build_arch(app));
    if (using_mobile_native(app)) {
        arch_panel = (app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp)
                         ? "\t目标: HarmonyOS ArkTS (.ets)"
                         : "\t目标: Android Compose (.kt)";
    }
    const std::string git_sum = git_panel_statusbar_summary(app);
    const std::string git_panel = git_sum.empty() ? std::string("\tGit") : ("\t" + git_sum);

    if (app.empty_workspace) {
        if (auto lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL)) {
            alg_widget_set_text(lbl, OE_PRODUCT);
            sync_title_label_tooltip(app, lbl);
        }
        if (!app.statusbar) return;
        const std::string ctx = (ctx_override && ctx_override[0])
            ? (ctx_override[0] == '\t' ? std::string(ctx_override) : (std::string("\t") + ctx_override))
            : std::string("\t无活动工程");
        algui::StatusBar sb(app.statusbar);
        sb.panel_text(0, (msg && msg[0] != '\0')
                             ? msg
                             : "就绪  |  未打开工程（按 Ctrl+Shift+N 新建工程 · Ctrl+O 打开 .e 工程）")
          .panel_text(1, ctx.c_str())
          .panel_text(2, mode_buf)
          .panel_text(3, app.enc_gb18030 ? "\tGB18030" : "\tUTF-8")
          .panel_text(4, app.eol_crlf ? "\tCRLF" : "\tLF")
          .panel_text(5, arch_panel)
          .panel_text(6, git_panel.c_str());
        return;
    }

    if (count_visible_doc_tabs(app) == 0) {
        if (auto lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL)) {
            std::string full = OE_PRODUCT;
            const std::string plabel = project_title_label(app);
            if (!plabel.empty()) {
                full += " - " + plabel;
            }
            if (is_ide_project_dirty(app)) full += " *";
            if (app.project_doc.loaded && app.project_doc.raw.wasEncrypted) full += " [加密]";
            if (app.has_loaded_project && app.safe_view_only) full += " [安全查看]";
            if (is_debug_readonly(app)) full += " [调试只读]";
            alg_widget_set_text(lbl, full.c_str());
            sync_title_label_tooltip(app, lbl);
        }
        if (!app.statusbar) return;
        const std::string ctx = (ctx_override && ctx_override[0])
            ? (ctx_override[0] == '\t' ? std::string(ctx_override) : (std::string("\t") + ctx_override))
            : std::string("\t无已打开文档");
        algui::StatusBar sb(app.statusbar);
        sb.panel_text(0, (msg && msg[0] != '\0')
                             ? msg
                             : "就绪  |  已关闭全部文档页签（在左侧「程序」树双击窗口或程序集即可重新打开）")
          .panel_text(1, ctx.c_str())
          .panel_text(2, mode_buf)
          .panel_text(3, app.enc_gb18030 ? "\tGB18030" : "\tUTF-8")
          .panel_text(4, app.eol_crlf ? "\tCRLF" : "\tLF")
          .panel_text(5, arch_panel)
          .panel_text(6, git_panel.c_str());
        return;
    }

    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0;
    const bool is_diff = (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
                          app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Diff);
    const bool is_form = !is_diff && !is_project_windowless(app) &&
                         ((sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size())
                              ? (app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form)
                              : (sel == 0));
    std::string active_title = is_form ? "_启动窗口" : (is_diff ? "差异对比" : "窗口程序集_启动窗口");
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        !app.doc_list[static_cast<size_t>(sel)].title.empty()) {
        active_title = app.doc_list[static_cast<size_t>(sel)].title;
    }
    if (auto lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL)) {
        std::string full = OE_IDE " - ";
        const std::string plabel = project_title_label(app);
        if (!plabel.empty()) {
            full += plabel + " - ";
        }
        full += active_title;
        if (is_ide_project_dirty(app)) full += " *";
        if (app.project_doc.loaded && app.project_doc.raw.wasEncrypted) full += " [加密]";
        if (app.has_loaded_project && app.safe_view_only) full += " [安全查看]";
        if (is_debug_readonly(app)) full += " [调试只读]";
        alg_widget_set_text(lbl, full.c_str());
        sync_title_label_tooltip(app, lbl);
    }
    if (!app.statusbar) return;
    const std::string ctx = (ctx_override && ctx_override[0])
        ? (ctx_override[0] == '\t' ? std::string(ctx_override) : (std::string("\t") + ctx_override))
        : (is_diff ? std::string("\t差异对比") : format_statusbar_context_info(app, is_form));
    algui::StatusBar sb(app.statusbar);
    if (msg && msg[0] != '\0') sb.panel_text(0, msg);
    else if (is_diff) {
        std::string st = "就绪  |  差异对比: " + active_title +
                         "（F7 下一差异 · Shift+F7 上一差异 · 滚轮纵向滚动 · Shift+滚轮横向滚动）";
        sb.panel_text(0, st.c_str());
    } else if (is_form) {
        std::string st = using_mobile_native(app)
            ? ("就绪  |  移动原生设计视图: " + active_title +
               "（单击选中改属性 · 双击跳 .win.ez 事件 · 右侧组件箱双击插入 · Delete 删除）")
            : ("就绪  |  设计视图: " + active_title +
               "（Tab 切换组件 · 虚线拖拉 · Alt 自由微调 · Enter/双击编辑事件）");
        sb.panel_text(0, st.c_str());
    } else {
        std::string st = "就绪  |  代码视图: " + active_title +
                         "（Ctrl+左键/Ctrl+B 转到定义 · Alt+←/→ 导航 · Ctrl+Space 补全 · Ctrl+L 插局部变量）";
        sb.panel_text(0, st.c_str());
    }
    sb.panel_text(1, ctx.c_str())
      .panel_text(2, mode_buf)
      .panel_text(3, app.enc_gb18030 ? "\tGB18030" : "\tUTF-8")
      .panel_text(4, app.eol_crlf ? "\tCRLF" : "\tLF")
      .panel_text(5, arch_panel)
      .panel_text(6, git_panel.c_str());
}


void set_default_build_arch(IdeApp& app, core::BuildArch arch) {
    if (core::is_android_arch(arch) && app.project_doc.loaded &&
        app.project_doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp) {
        sync_status_and_title(app, "Android 界面构建需要全平台程序");
        return;
    }
    const bool was_inactive = win32_design_inactive(app);
    const auto previous_os = active_project_target_os(app);
    app.general_settings.target_arch = core::build_arch_key(arch);
    sync_condition_preview(app);
    if (was_inactive != win32_design_inactive(app)) {
        sync_target_designer_visibility(app);
        rebuild_toolbox(app);
    }
    if (previous_os != active_project_target_os(app)) {
        app.intellisense.hide();
        app.sig_help.hide();
        app.hover_tip.hide();
        populate_library_tree(app);
    }
    refresh_all_code_editor_syntax_words(app);
    (void)core::save_ide_general_settings(app.general_settings);
    if (core::is_android_arch(arch)) {
        const auto message = std::string("Android ") + core::android_abi(arch) + "，F7 打包，F5 源码调试，F9 设置断点，F8 单步，Ctrl+F5 停止";
        sync_status_and_title(app, message.c_str());
        log_out(app, ALG_CONSOLE_INFO, message);
        return;
    }
    const bool locked_linux = !app.empty_workspace && app.project_doc.loaded &&
        core::project_target_os(app.project_doc.raw.systemInfo.target) == edk::abi::OsFlag::Linux;
    const char* status_msg =
        (arch == core::BuildArch::X64)      ? "已切换默认编译目标架构：x64 (Windows 64位)"
      : (arch == core::BuildArch::LinuxX64) ? "已切换默认编译目标架构：Linux x64 (glibc 2.28 静态交叉编译 ELF)"
                                            : "已切换默认编译目标架构：Win32 (x86 32位)";
    const char* log_msg =
        (arch == core::BuildArch::X64)
            ? "默认编译目标架构已切换为 x64（普通编译输出到 win64 目录，静态编译使用 --static --x64）"
      : (arch == core::BuildArch::LinuxX64)
            ? "默认编译目标架构已切换为 Linux x64（编译控制台工程将使用 easycl --static --linux-x64 产出静态 ELF，已持久化到 settings.json）"
            : "默认编译目标架构已切换为 Win32 / x86（已持久化到 settings.json）";
    sync_status_and_title(app, status_msg);
    log_out(app, ALG_CONSOLE_INFO, log_msg);
    if (locked_linux && arch != core::BuildArch::LinuxX64) {
        log_out(app, ALG_CONSOLE_INFO,
                "当前工程为 Linux 目标。如需输出 Windows 程序，请先在「程序配置」切换程序类型。");
    }
}


void toggle_default_build_arch(IdeApp& app) {
    const bool universal = app.project_doc.loaded &&
        app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const auto next = static_cast<core::BuildArch>((static_cast<int>(effective_build_arch(app)) + 1) % (universal ? 6 : 3));
    set_default_build_arch(app, next);
}


alg_widget active_designer_canvas(const IdeApp& app) {
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form &&
        app.doc_list[static_cast<size_t>(sel)].canvas != 0) {
        return app.doc_list[static_cast<size_t>(sel)].canvas;
    }
    return app.designer_canvas;
}


void refresh_designer_frame(IdeApp& app) {
    auto& designer = active_designer(app);
    if (designer.kind() == DesignerKind::Universal ||
        designer.kind() == DesignerKind::MobileNative) {
        designer.sync(app);
        sync_win32_dsl_panel(app);
        return;
    }
    if (!app.fne_host.is_bridged()) {
        sync_win32_dsl_panel(app);
        return;
    }
    if (designer.is_ready(app)) {
        const auto& lu = app.fne_host.live_units();
        if (!lu.empty() && lu.front().width > 0 && lu.front().height > 0) {
            app.form_w = std::max<int32_t>(120, lu.front().width);
            app.form_h = std::max<int32_t>(100, lu.front().height);
        }
        app.fne_host.render_active_form(app.engine, app.designer_frame_img, false,
                                        app.general_settings.nonvisual_component_tray);
    } else if (app.designer_frame_img) {
        alg_image_destroy(app.designer_frame_img);
        app.designer_frame_img = 0;
    }
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    sync_win32_dsl_panel(app);
}


void sync_native_form(IdeApp& app) {
    active_designer(app).sync(app);
}


void sync_props_from_form(IdeApp& app) {
    if (!app.prop_grid) return;
    algui_prop_grid_set_value(app.prop_grid, 3, std::to_string(app.form_x).c_str());
    algui_prop_grid_set_value(app.prop_grid, 4, std::to_string(app.form_y).c_str());
    algui_prop_grid_set_value(app.prop_grid, 5, std::to_string(app.form_w).c_str());
    algui_prop_grid_set_value(app.prop_grid, 6, std::to_string(app.form_h).c_str());
}


} // namespace easycore_ide
