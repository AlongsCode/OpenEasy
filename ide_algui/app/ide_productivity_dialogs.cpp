#include "ide_app.hpp"
#include "ide_diff_view.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_text_utils.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

namespace {

std::string format_size_human(uint64_t bytes) {
    char buf[48]{};
    if (bytes < 1024u) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024u * 1024u) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

void insert_text_into_active_editor(IdeApp& app, const std::string& snippet) {
    alg_widget ed = app.active_code_editor();
    if (!ed || snippet.empty()) return;
    const char* active = algui_code_editor_active_text(ed);
    if (active != nullptr) {
        std::string cur(active);
        const int32_t caret = std::clamp<int32_t>(algui_code_editor_active_caret_byte(ed), 0, static_cast<int32_t>(cur.size()));
        cur.insert(static_cast<size_t>(caret), snippet);
        algui_code_editor_set_active_text_ex(ed, cur.c_str(), caret + static_cast<int32_t>(snippet.size()));
    } else if (app.window) {
        alg_clipboard_set_text(app.window, snippet.c_str());
        show_ide_toast(app, "已复制到剪贴板：" + snippet);
    }
}

} // namespace

//  1) 自动滚动历史备份（创建 + 恢复界面）

bool maybe_create_rolling_backup(IdeApp& app, std::string_view reason_tag) {
    if (!app.has_loaded_project || app.safe_view_only || is_debug_readonly(app)) return false;
    if (!app.general_settings.auto_backup_enabled && reason_tag != "manual") return false;
    if (reason_tag == "prebuild" && !app.general_settings.auto_backup_on_build) return false;

    std::string out_path, err;
    if (core::create_rolling_project_backup(
            app.project_doc,
            app.general_settings.auto_backup_keep_count, reason_tag, out_path, &err)) {
        log_out(app, ALG_CONSOLE_INFO, "[历史备份] 已创建快照：" + out_path);
        return true;
    } else if (!err.empty()) {
        log_out(app, ALG_CONSOLE_WARN, "[历史备份] " + err);
    }
    return false;
}

std::unique_ptr<DialogSession> open_backup_history_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "id": "bh_dir", "class": "dlg-label", "text": "备份目录：", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "立即备份当前工程", "command": "backup_now", "style": { "width": "128px" } },
            { "type": "button", "class": "dlg-btn", "text": "打开目录", "command": "open_dir", "style": { "width": "78px" } }
          ]
        },
        { "type": "list_view", "id": "bh_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "bh_info", "class": "dlg-hint", "text": "自动保存与编译前会按时间戳滚动备份，支持选中快照对比代码差异或直接恢复", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "对比差异", "command": "diff_snap", "style": { "width": "86px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "打开/恢复选中备份", "command": "restore", "style": { "width": "134px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget dir_lbl = 0;
        alg_widget list = 0;
        alg_widget info_lbl = 0;
        std::vector<core::BackupSnapshotInfo> items;

        static const char* reason_zh(const std::string& r) {
            if (r == "autosave") return "定时自动保存";
            if (r == "prebuild") return "编译前自动快照";
            if (r == "manual") return "手动备份";
            return r.c_str();
        }

        void reload() {
            if (!app) return;
            const std::string dir = core::resolve_project_backup_dir(app->project_doc.path_utf8);
            if (dir_lbl) {
                const std::string txt = "备份目录：" + dir + "（滚动保留最近 " +
                                        std::to_string(app->general_settings.auto_backup_keep_count) + " 份）";
                alg_widget_set_text(dir_lbl, txt.c_str());
            }
            items = core::list_project_backups(app->project_doc.path_utf8);
            if (list) {
                algui::ListView lv(list);
                lv.clear_rows();
                for (const auto& it : items) {
                    const std::string sz = format_size_human(it.size_bytes);
                    const char* cells[4] = {
                        it.timestamp_label.c_str(),
                        reason_zh(it.reason),
                        sz.c_str(),
                        it.file_name.c_str(),
                    };
                    algui_list_view_add_row(list, cells, 4);
                }
                if (!items.empty()) algui_list_view_set_selected(list, 0);
            }
            if (info_lbl) {
                const std::string s = items.empty()
                    ? "当前工程尚无历史备份，点击「立即备份当前工程」可马上创建首份快照。"
                    : ("共找到 " + std::to_string(items.size()) + " 份滚动历史备份（最新在最上方）");
                alg_widget_set_text(info_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "工程历史备份恢复", 760, 440, true, kJson,
        [st](DialogSession& sess) {
            st->dir_lbl = sess.find("bh_dir");
            st->list = sess.find("bh_list");
            st->info_lbl = sess.find("bh_info");
            if (st->list) {
                const float widths[4] = {154.0f, 112.0f, 82.0f, 0.0f};
                const char* titles[4] = {"备份时间", "来源", "大小", "快照文件名"};
                algui_list_view_set_columns(st->list, widths, titles, 4);
                algui_list_view_set_column_align(st->list, 1, ALG_ALIGN_CENTER);
                algui_list_view_set_column_align(st->list, 2, ALG_ALIGN_RIGHT);
                algui_list_view_set_view_mode(st->list, ALG_LIST_VIEW_REPORT);
            }
            st->reload();
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "backup_now") == 0 && st->app) {
                if (!sync_all_code_editors_to_doc(*st->app, CodeSync::Save) ||
                    !maybe_create_rolling_backup(*st->app, "manual")) {
                    show_ide_toast(*st->app, "未能创建快照，请检查工程状态和输出", 2);
                    return;
                }
                st->reload();
                show_ide_toast(*st->app, "已创建当前工程历史快照");
            } else if (std::strcmp(cmd, "open_dir") == 0 && st->app) {
                const std::string dir = core::resolve_project_backup_dir(st->app->project_doc.path_utf8);
                std::error_code ec;
                std::filesystem::create_directories(core::utf8_to_fs_path(dir), ec);
#ifdef _WIN32
                const auto wp = core::utf8_to_fs_path(dir).wstring();
                ::ShellExecuteW(nullptr, L"open", wp.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
            } else if (std::strcmp(cmd, "diff_snap") == 0 && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel < 0 || static_cast<size_t>(sel) >= st->items.size()) {
                    show_ide_toast(*st->app, "请先选择一份历史快照", 1);
                    return;
                }
                IdeApp* a = st->app;
                const auto snap = st->items[static_cast<size_t>(sel)];
                (void)sync_all_code_editors_to_doc(*a, CodeSync::Changes);
                core::IdeProjectDoc bak_doc;
                std::string err;
                if (!core::load_project_from_file(snap.path_utf8, {}, bak_doc, err)) {
                    show_ide_toast(*a, "无法读取历史快照进行对比：" + err, 2);
                    return;
                }
                auto build_project_text = [&](const eobjparse::Project& raw) {
                    std::string out;
                    const std::string g = ec::core::format_globals_source(raw);
                    if (!g.empty()) out += "// === 全局变量 ===\n" + g + "\n";
                    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
                        out += "// === " + raw.program.assemblies[i].name + " ===\n";
                        out += ec::core::format_assembly_source(raw, i, &a->sdk_meta);
                        if (!out.empty() && out.back() != '\n') out.push_back('\n');
                        out.push_back('\n');
                    }
                    return out;
                };
                DiffTabRequest req;
                req.key = "diff:backup:" + snap.file_name;
                req.tab_title = "备份对比 · " + snap.timestamp_label;
                req.left_label = "历史快照: " + snap.file_name + " (" + snap.timestamp_label + ")";
                req.right_label = "当前工程工作区";
                req.left_text = build_project_text(bak_doc.raw);
                req.right_text = build_project_text(a->project_doc.raw);
                req.side_by_side = true;
                sess.request_close();
                defer_ui_task(*a, [a, req = std::move(req)]() mutable {
                    open_or_update_diff_tab(*a, std::move(req));
                });
            } else if ((std::strcmp(cmd, "restore") == 0 || std::strcmp(cmd, "ok") == 0) && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->items.size()) {
                    const std::string snap_path = st->items[static_cast<size_t>(sel)].path_utf8;
                    IdeApp* a = st->app;
                    sess.request_close();
                    defer_ui_task(*a, [a, snap_path] {
                        (void)confirm_project_change(*a, "恢复历史备份", [a, snap_path] {
                            request_open_eproject(*a, snap_path, /*prompt_trust=*/true);
                        });
                    });
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  2) 组件模板收藏箱（保存选中组件 + 浏览/一键置入）

std::unique_ptr<DialogSession> open_save_widget_preset_dialog(IdeApp& app, bool show) {
    core::WidgetPresetItem captured;
    std::string err;
    if (!universal::capture_selected_preset(app, captured, err)) {
        show_ide_toast(app, err, 2);
        return nullptr;
    }

    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "模板名称：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "wp_name", "class": "dlg-input", "style": { "flex": "1" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "所属分类：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "wp_cat", "class": "dlg-input", "style": { "flex": "1" } }
          ]
        },
        { "type": "label", "id": "wp_meta", "class": "dlg-hint", "text": "" },
        { "type": "box", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "class": "dlg-hint", "text": "保存到本地 widget_presets.json，所有全平台工程可复用", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "保存模板", "command": "ok", "style": { "width": "84px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        core::WidgetPresetItem item;
        alg_widget name_edit = 0;
        alg_widget cat_edit = 0;
    };
    auto* st = new State{&app, std::move(captured)};

    return open_inline_decl_dialog(
        app, "收藏组件为可复用模板", 460, 210, false, kJson,
        [st](DialogSession& sess) {
            st->name_edit = sess.find("wp_name");
            st->cat_edit = sess.find("wp_cat");
            if (st->name_edit) {
                alg_widget_set_text(st->name_edit, st->item.name.c_str());
                alg_widget_set_focus(st->name_edit);
            }
            if (st->cat_edit) alg_widget_set_text(st->cat_edit, st->item.category.c_str());
            if (alg_widget meta = sess.find("wp_meta")) {
                const std::string m = "组件类型：" + st->item.widget_type + "   尺寸：" +
                                      std::to_string(st->item.width) + " × " + std::to_string(st->item.height);
                alg_widget_set_text(meta, m.c_str());
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (st->name_edit) st->item.name = alg_widget_get_text(st->name_edit);
                if (st->cat_edit) st->item.category = alg_widget_get_text(st->cat_edit);
                if (st->item.name.empty()) {
                    show_ide_toast(*st->app, "模板名称不能为空", 2);
                    return;
                }
                if (st->item.category.empty()) st->item.category = "我的收藏";
                auto presets = core::load_widget_presets();
                st->item.id = "user_" + std::to_string(presets.size() + 1);
                presets.push_back(st->item);
                std::string serr;
                if (core::save_widget_presets(presets, &serr)) {
                    show_ide_toast(*st->app, "已收藏组件模板：" + st->item.name);
                    log_out(*st->app, ALG_CONSOLE_INFO, "已收藏组件模板「" + st->item.name + "」(" + st->item.widget_type + ")");
                    sess.request_close();
                } else {
                    show_ide_toast(*st->app, "保存模板失败：" + serr, 2);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

std::unique_ptr<DialogSession> open_widget_preset_box_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "筛选模板：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "wb_filter", "class": "dlg-input", "style": { "flex": "1", "placeholder": "按名称、分类或组件类型筛选..." } },
            { "type": "button", "class": "dlg-btn", "text": "收藏当前选中组件", "command": "capture_cur", "style": { "width": "128px" } }
          ]
        },
        { "type": "list_view", "id": "wb_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "wb_info", "class": "dlg-hint", "text": "双击或点击「置入当前窗体」一键投放预设组件", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "删除模板", "command": "delete", "style": { "width": "78px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "置入当前窗体", "command": "insert", "style": { "width": "106px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "64px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget filter_edit = 0;
        alg_widget list = 0;
        alg_widget info_lbl = 0;
        std::vector<core::WidgetPresetItem> all;
        std::vector<size_t> visible;

        void reload_from_disk() {
            all = core::load_widget_presets();
            apply_filter();
        }

        void apply_filter() {
            const std::string q = filter_edit ? alg_widget_get_text(filter_edit) : "";
            visible.clear();
            if (list) algui::ListView(list).clear_rows();
            for (size_t i = 0; i < all.size(); ++i) {
                const auto& p = all[i];
                if (!q.empty() &&
                    !CheckedListModel::contains_icase(p.name, q) &&
                    !CheckedListModel::contains_icase(p.category, q) &&
                    !CheckedListModel::contains_icase(p.widget_type, q)) {
                    continue;
                }
                visible.push_back(i);
                if (list) {
                    const std::string dim = std::to_string(p.width) + "×" + std::to_string(p.height);
                    const char* cells[4] = {p.name.c_str(), p.category.c_str(), p.widget_type.c_str(), dim.c_str()};
                    algui_list_view_add_row(list, cells, 4);
                }
            }
            if (list && !visible.empty()) algui_list_view_set_selected(list, 0);
            if (info_lbl) {
                const std::string s = "共 " + std::to_string(visible.size()) + " / " + std::to_string(all.size()) +
                                      " 个可复用组件模板（支持全平台窗体设计器一键置入）";
                alg_widget_set_text(info_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "组件模板收藏箱 (DIY Component Box)", 680, 440, true, kJson,
        [st](DialogSession& sess) {
            st->filter_edit = sess.find("wb_filter");
            st->list = sess.find("wb_list");
            st->info_lbl = sess.find("wb_info");
            if (st->list) {
                const float widths[4] = {180.0f, 120.0f, 136.0f, 0.0f};
                const char* titles[4] = {"模板名称", "分类", "组件类型", "默认尺寸"};
                algui_list_view_set_columns(st->list, widths, titles, 4);
                algui_list_view_set_column_align(st->list, 3, ALG_ALIGN_CENTER);
                algui_list_view_set_view_mode(st->list, ALG_LIST_VIEW_REPORT);
            }
            if (st->filter_edit) {
                algui::EditBox(st->filter_edit).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_filter();
                    },
                    st);
            }
            st->reload_from_disk();
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "capture_cur") == 0 && st->app) {
                IdeApp* a = st->app;
                sess.request_close();
                (void)open_save_widget_preset_dialog(*a, true);
            } else if ((std::strcmp(cmd, "insert") == 0 || std::strcmp(cmd, "ok") == 0) && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->visible.size()) {
                    const auto& preset = st->all[st->visible[static_cast<size_t>(sel)]];
                    std::string err;
                    if (universal::insert_preset(*st->app, preset, err)) {
                        show_ide_toast(*st->app, "已置入组件模板：" + preset.name);
                        sess.request_close();
                    } else {
                        show_ide_toast(*st->app, err, 2);
                    }
                }
            } else if (std::strcmp(cmd, "delete") == 0 && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->visible.size()) {
                    const size_t real = st->visible[static_cast<size_t>(sel)];
                    const std::string rm = st->all[real].name;
                    st->all.erase(st->all.begin() + static_cast<ptrdiff_t>(real));
                    (void)core::save_widget_presets(st->all);
                    st->apply_filter();
                    show_ide_toast(*st->app, "已删除组件模板：" + rm);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  3) 屏幕吸管取色器（Ctrl+Alt+C）

std::unique_ptr<DialogSession> open_screen_color_picker_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "style": { "height": "76px", "gap": "12px" },
          "children": [
            { "type": "box", "id": "cp_swatch", "style": { "width": "96px", "height": "74px", "border-radius": "8px", "border-width": "1px", "border-color": "#64748B", "background-color": "#2563EB" } },
            {
              "type": "column",
              "style": { "flex": "1", "gap": "4px" },
              "children": [
                { "type": "label", "id": "cp_status", "class": "dlg-hint", "text": "实时取色中：移动鼠标到屏幕任意位置，按 空格 / 点击「锁定」定格颜色" },
                { "type": "label", "id": "cp_hex", "class": "dlg-label", "text": "HEX: #2563EB   RGB(37, 99, 235)" },
                { "type": "label", "id": "cp_easy", "class": "dlg-label", "text": "易语言: 取颜色值 (37, 99, 235)   整数值: 15426341" }
              ]
            }
          ]
        },
        { "type": "box", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "button", "id": "cp_lock", "class": "dlg-btn", "text": "锁定/继续 (空格)", "command": "toggle_lock", "style": { "width": "126px" } },
            { "type": "button", "class": "dlg-btn", "text": "复制 #HEX", "command": "copy_hex", "style": { "width": "88px" } },
            { "type": "button", "class": "dlg-btn", "text": "复制 取颜色值()", "command": "copy_easy", "style": { "width": "116px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "插入编辑器", "command": "insert_easy", "style": { "width": "92px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "62px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_engine eng = 0;
        alg_timer timer = 0;
        alg_widget swatch = 0;
        alg_widget status_lbl = 0;
        alg_widget hex_lbl = 0;
        alg_widget easy_lbl = 0;
        bool locked = false;
        uint8_t r = 37, g = 99, b = 235;
        int32_t sx = 0, sy = 0;

        std::string hex_str() const {
            return core::format_ide_hex_color(r, g, b);
        }
        std::string easy_expr() const {
            return "取颜色值 (" + std::to_string(r) + ", " + std::to_string(g) + ", " + std::to_string(b) + ")";
        }

        void render_labels() {
            if (swatch) {
                alg_widget_set_style_color_all(swatch, ALG_STYLE_BACKGROUND, alg_color{r, g, b, 255});
                alg_widget_invalidate(swatch);
            }
            if (hex_lbl) {
                const std::string s = "HEX: " + hex_str() + "   RGB(" + std::to_string(r) + ", " +
                                      std::to_string(g) + ", " + std::to_string(b) + ")   坐标(" +
                                      std::to_string(sx) + ", " + std::to_string(sy) + ")";
                alg_widget_set_text(hex_lbl, s.c_str());
            }
            if (easy_lbl) {
                const uint32_t cref = static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8u) | (static_cast<uint32_t>(b) << 16u);
                const std::string s = "易语言: " + easy_expr() + "   整数值: " + std::to_string(cref);
                alg_widget_set_text(easy_lbl, s.c_str());
            }
            if (status_lbl) {
                alg_widget_set_text(status_lbl, locked
                    ? "已锁定当前取色（点击「锁定/继续」或按空格恢复实时吸管）"
                    : "实时取色中：移动鼠标到屏幕任意像素，按空格或点击「锁定」定格颜色");
            }
        }
    };
    auto* st = new State{&app, app.engine};

    return open_inline_decl_dialog(
        app, "屏幕吸管取色器", 548, 174, false, kJson,
        [st, show](DialogSession& sess) {
            st->swatch = sess.find("cp_swatch");
            st->status_lbl = sess.find("cp_status");
            st->hex_lbl = sess.find("cp_hex");
            st->easy_lbl = sess.find("cp_easy");
            st->render_labels();

            alg_widget root = alg_window_root(sess.win);
            alg_widget_on_key(
                root,
                [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
                    auto* s = static_cast<State*>(u);
                    if (!s) return 0;
                    if (key == ALG_KEY_SPACE) {
                        s->locked = !s->locked;
                        s->render_labels();
                        return 1;
                    }
                    return 0;
                },
                st);

#ifdef _WIN32
            if (show && st->eng) {
                st->timer = alg_timer_start(
                    st->eng, 45, 45,
                    [](alg_engine, alg_timer, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || s->locked) return;
                        POINT pt{};
                        if (!::GetCursorPos(&pt)) return;
                        HDC hdc = ::GetDC(nullptr);
                        if (!hdc) return;
                        const COLORREF c = ::GetPixel(hdc, pt.x, pt.y);
                        ::ReleaseDC(nullptr, hdc);
                        if (c == CLR_INVALID) return;
                        const uint8_t nr = static_cast<uint8_t>(GetRValue(c));
                        const uint8_t ng = static_cast<uint8_t>(GetGValue(c));
                        const uint8_t nb = static_cast<uint8_t>(GetBValue(c));
                        if (nr != s->r || ng != s->g || nb != s->b || pt.x != s->sx || pt.y != s->sy) {
                            s->r = nr; s->g = ng; s->b = nb;
                            s->sx = pt.x; s->sy = pt.y;
                            s->render_labels();
                        }
                    },
                    st);
            }
#else
            (void)show;
#endif
            sess.cleanup = [st] {
                if (st->timer && st->eng) {
                    alg_timer_cancel(st->eng, st->timer);
                    st->timer = 0;
                }
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "toggle_lock") == 0) {
                st->locked = !st->locked;
                st->render_labels();
            } else if (std::strcmp(cmd, "copy_hex") == 0 && st->app) {
                const std::string h = st->hex_str();
                alg_clipboard_set_text(sess.win, h.c_str());
                show_ide_toast(*st->app, "已复制颜色值：" + h);
            } else if (std::strcmp(cmd, "copy_easy") == 0 && st->app) {
                const std::string e = st->easy_expr();
                alg_clipboard_set_text(sess.win, e.c_str());
                show_ide_toast(*st->app, "已复制易语言表达式：" + e);
            } else if ((std::strcmp(cmd, "insert_easy") == 0 || std::strcmp(cmd, "ok") == 0) && st->app) {
                const std::string e = st->easy_expr();
                IdeApp* a = st->app;
                sess.request_close();
                insert_text_into_active_editor(*a, e);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

} // namespace easycore_ide
