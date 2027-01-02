#include "ide_module_quick_bar_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_core/ide_settings.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide::module_quick_bar_detail {

namespace fs = std::filesystem;

namespace {

void prompt_add_module_to_group(IdeApp& app, bool to_autoload, bool reopen_dropdown) {
    close_module_quick_dropdown(app);
    const char* title = to_autoload ? "选择新建自动加载模块" : "选择常用模块";
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_OPEN, title, "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*",
        [&app, to_autoload, reopen_dropdown](const std::string& chosen) {
            if (chosen.empty()) return;
            auto& target_list = to_autoload
                ? app.general_settings.auto_load_modules
                : app.general_settings.favorite_modules;
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(chosen).filename());
            const bool added = add_module_to_list_unique(target_list, chosen);
            if (added) {
                app.general_settings.modules_settings_explicit = true;
                if (!app.suppress_mru_persist) (void)core::save_ide_general_settings(app.general_settings);
                core::invalidate_local_ec_module_cache();
                show_ide_toast(app, std::string(to_autoload ? "已添加到自动加载: " : "已添加到常用模块: ") + fname);
            } else {
                show_ide_toast(app, std::string(to_autoload ? "该模块已在自动加载列表中: " : "该模块已在常用模块中: ") + fname);
            }
            if (reopen_dropdown && !module_quick_dropdown_is_open(app)) {
                toggle_module_quick_dropdown(app);
            }
        },
        true, app.window, {}, nullptr, init_dir.empty() ? nullptr : init_dir.c_str());
}

void prompt_add_module_search_dir(IdeApp& app, bool reopen_dropdown) {
    close_module_quick_dropdown(app);
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_FOLDER, "添加模块搜索目录", nullptr,
        [&app, reopen_dropdown](const std::string& chosen_dir) {
            if (chosen_dir.empty()) return;
            const std::string norm = core::fs_path_to_utf8(core::utf8_to_fs_path(chosen_dir).lexically_normal());
            const bool added = add_module_to_list_unique(app.general_settings.module_dirs, norm);
            if (added) {
                app.general_settings.module_dirs_explicit = true;
                if (!app.suppress_mru_persist) (void)core::save_ide_general_settings(app.general_settings);
                core::invalidate_local_ec_module_cache();
                show_ide_toast(app, "已添加模块目录: " + norm);
            } else {
                show_ide_toast(app, "该目录已在模块搜索目录列表中。");
            }
            if (reopen_dropdown && !module_quick_dropdown_is_open(app)) {
                toggle_module_quick_dropdown(app);
            }
        },
        true, app.window, {}, nullptr, init_dir.empty() ? nullptr : init_dir.c_str());
}

} // namespace

void style_flat_popup_button(alg_widget btn, bool light, bool align_left, bool accent) {
    if (!btn) return;
    alg_widget_set_focusable(btn, 0);
    alg_widget_set_font_size(btn, 12.0f);
    const alg_color fg = accent
        ? (light ? alg_color{86, 73, 176, 255} : alg_color{158, 146, 245, 255})
        : (light ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
    const alg_color hover_bg = light ? alg_color{230, 230, 238, 255} : alg_color{54, 54, 59, 255};
    const alg_color press_bg = light ? alg_color{216, 216, 228, 255} : alg_color{66, 66, 74, 255};
    alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0});
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hover_bg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, press_bg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, {0, 0, 0, 0});
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    if (align_left) {
        alg_widget_set_text_align(btn, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 10.0f, ALG_STYLE_ANY_STATE);
    }
}

void show_module_quick_context_menu(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                    int32_t node_id,
                                    float wx,
                                    float wy) {
    if (!st || !st->app || !st->popup) return;
    IdeApp& app = *st->app;
    if (st->ctx_popup) {
        algui_popup_close(st->ctx_popup);
        st->ctx_popup = 0;
    }

    const bool has_node = (node_id >= 0 && static_cast<size_t>(node_id) < st->model.nodes.size());
    if (has_node && st->tree) {
        algui_tree_set_selected(st->tree, node_id);
    }
    const bool is_mod = has_node &&
        st->model.nodes[static_cast<size_t>(node_id)].node_kind == TreeNodeKind::ModuleRef &&
        !st->model.nodes[static_cast<size_t>(node_id)].lib_path.empty();
    const std::string ec_path = is_mod ? st->model.nodes[static_cast<size_t>(node_id)].lib_path : std::string{};
    const std::string doc_key = has_node ? st->model.nodes[static_cast<size_t>(node_id)].doc_key : std::string{};

    struct MenuItemDef {
        std::string           text;
        bool                  is_sep = false;
        bool                  muted = false;
        std::function<void()> action;
    };
    std::vector<MenuItemDef> items;

    auto close_ctx_only = [st]() {
        if (st && st->ctx_popup) {
            algui_popup_close(st->ctx_popup);
            st->ctx_popup = 0;
        }
    };

    if (is_mod) {
        const int32_t ref_idx = find_referenced_module_index(app, ec_path);
        const bool is_ref = (ref_idx >= 0);
        const bool is_auto = list_contains_module_path(app.general_settings.auto_load_modules, ec_path);
        const bool is_fav = list_contains_module_path(app.general_settings.favorite_modules, ec_path);
        const bool has_saved_pw = !core::lookup_saved_module_password(
            app.general_settings.saved_module_passwords, ec_path).empty();

        items.push_back({"查看模块信息(E)...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            core::EcModuleSummary sum;
            std::string err;
            const std::string pw = lookup_ide_module_password(a, ec_path);
            (void)core::inspect_ec_module_file(ec_path, pw, sum, err);
            open_module_tree_info_dialog(a, true, nullptr, a.window, &sum);
        }});
        if (!is_ref) {
            items.push_back({
                app.has_loaded_project ? "引用到当前工程(T)" : "引用到当前工程 (需先打开工程)",
                false, !app.has_loaded_project,
                [st, ec_path, close_ctx_only]() {
                    if (!st || !st->app) return;
                    IdeApp& a = *st->app;
                    close_ctx_only();
                    reference_ec_module_interactive(a, ec_path, a.window, [st](bool ok) {
                        if (ok && st && st->app && st->popup && algui_popup_is_open(st->app->module_quick_btn)) {
                            st->rebuild_tree();
                        }
                    });
                }
            });
        } else {
            items.push_back({"从当前工程移除引用(T)", false, false, [st, ec_path, close_ctx_only]() {
                if (!st || !st->app) return;
                IdeApp& a = *st->app;
                close_ctx_only();
                const int32_t idx = find_referenced_module_index(a, ec_path);
                if (idx >= 0) {
                    std::string err;
                    if (core::remove_module_reference(a.project_doc.raw, static_cast<size_t>(idx), err)) {
                        a.project_doc.dirty = true;
                        populate_program_tree(a);
                        refresh_all_code_editor_syntax_words(a);
                        show_ide_toast(a, "已移除易模块引用");
                        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
                    } else {
                        show_ide_toast(a, "移除模块失败: " + err, 2);
                    }
                }
            }});
        }
        items.push_back({"复制模块文件(C)", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            (void)copy_module_file_to_clipboard(a, ec_path);
        }});
        items.push_back({"打开模块目录(D)", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, ec_path, true);
        }});
        items.push_back({"在 EasyLibView 中打开...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
            (void)open_in_easy_lib_view(a, ec_path, fname);
        }});
        items.push_back({"", true, false, {}});
        items.push_back({is_auto ? "✓ 取消新建自动加载" : "设为新建自动加载", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            const bool added = toggle_module_in_list(a.general_settings.auto_load_modules, ec_path);
            a.general_settings.modules_settings_explicit = true;
            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
            show_ide_toast(a, added ? "已设为新建工程自动加载" : "已取消新建自动加载");
            if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        }});
        items.push_back({is_fav ? "★ 从常用模块移除" : "添加到常用模块", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            const bool added = toggle_module_in_list(a.general_settings.favorite_modules, ec_path);
            a.general_settings.modules_settings_explicit = true;
            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
            show_ide_toast(a, added ? "已添加到常用模块" : "已从常用模块移除");
            if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        }});
        items.push_back({"设置模块加密密码...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
            open_password_input_dialog(
                a, true, nullptr,
                "为加密模块「" + fname + "」设置访问密码（保存后下次引用与搜索公开命令时自动解锁）：",
                [&a, ec_path, fname](const std::string& pw, bool ok) {
                    if (!ok || pw.empty()) return;
                    save_ide_module_password(a, ec_path, pw);
                    show_ide_toast(a, "已保存模块密码: " + fname);
                },
                a.window);
        }});
        if (has_saved_pw) {
            items.push_back({"清除已保存密码", false, false, [st, ec_path, close_ctx_only]() {
                if (!st || !st->app) return;
                IdeApp& a = *st->app;
                close_ctx_only();
                clear_ide_module_password(a, ec_path);
                show_ide_toast(a, "已清除保存的模块密码");
                st->scan_catalog(true);
                if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
            }});
        }
        items.push_back({"", true, false, {}});
    } else {
        const bool is_auto_area = (doc_key == "group:autoload" || doc_key == "placeholder:autoload");
        if (is_auto_area) {
            items.push_back({"添加自动加载模块(A)...", false, false, [st]() {
                if (!st || !st->app) return;
                prompt_add_module_to_group(*st->app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
            }});
        }
        items.push_back({"添加常用模块(A)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_to_group(*st->app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        }});
        if (!is_auto_area) {
            items.push_back({"添加自动加载模块...", false, false, [st]() {
                if (!st || !st->app) return;
                prompt_add_module_to_group(*st->app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
            }});
        }
        items.push_back({"添加模块目录(F)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_search_dir(*st->app, /*reopen_dropdown=*/true);
        }});
        items.push_back({"打开 ecom 模块目录(D)", false, false, [st]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, resolve_default_ecom_dir_utf8(), false);
        }});
        items.push_back({"", true, false, {}});
    }

    if (is_mod) {
        items.push_back({"添加常用模块(A)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_to_group(*st->app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        }});
        items.push_back({"添加模块目录(F)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_search_dir(*st->app, /*reopen_dropdown=*/true);
        }});
    }
    const bool hide_ecom = app.general_settings.hide_ecom_modules;
    const bool sort_by_name = app.general_settings.sort_modules_by_name;
    items.push_back({hide_ecom ? "✓ 隐藏 ecom 分类" : "隐藏 ecom 分类", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        a.general_settings.hide_ecom_modules = !a.general_settings.hide_ecom_modules;
        a.general_settings.modules_settings_explicit = true;
        if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
    }});
    items.push_back({sort_by_name ? "✓ 按文件名排序" : "按文件名排序", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        a.general_settings.sort_modules_by_name = !a.general_settings.sort_modules_by_name;
        a.general_settings.modules_settings_explicit = true;
        if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
    }});
    items.push_back({"刷新 - 清理不存在的模块", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        const size_t pruned = prune_missing_modules_in_settings(a);
        st->scan_catalog(/*force_rescan=*/true);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        if (pruned > 0) {
            show_ide_toast(a, "已刷新模块列表，并清理 " + std::to_string(pruned) + " 条不存在的记录");
        } else {
            show_ide_toast(a, "已刷新本地模块列表");
        }
    }});

    constexpr float kMenuW = 216.0f;
    constexpr float kItemH = 25.0f;
    constexpr float kSepH = 7.0f;
    constexpr float kPad = 4.0f;
    float total_h = kPad * 2.0f;
    for (const auto& it : items) total_h += it.is_sep ? kSepH : kItemH;

    const alg_rect wb = app.window ? alg_widget_get_bounds(alg_window_root(app.window)) : alg_rect{0, 0, 1280, 760};
    float mx = wx;
    float my = wy;
    const float max_x = wb.x + wb.w - kMenuW - 8.0f;
    const float max_y = wb.y + wb.h - total_h - 8.0f;
    if (mx > max_x) mx = std::max(wb.x + 8.0f, max_x);
    if (my > max_y) my = std::max(wb.y + 8.0f, max_y);
    if (mx < wb.x + 8.0f) mx = wb.x + 8.0f;
    if (my < wb.y + 8.0f) my = wb.y + 8.0f;

    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = st->tree;
    pd.x = mx;
    pd.y = my;
    pd.w = kMenuW;
    pd.h = total_h;
    pd.close_on_outside = 1;
    pd.parent_popup = st->popup;
    pd.flags = ALGUI_POPUP_IN_WINDOW;

    alg_widget menu_panel = algui_popup_open(&pd);
    if (!menu_panel) return;
    st->ctx_popup = menu_panel;

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(menu_panel, ALGUI_STYLE_POPUP_BG,
        lt ? alg_color{250, 250, 253, 255} : alg_color{38, 38, 42, 255});
    alg_widget_set_style_color_all(menu_panel, ALGUI_STYLE_POPUP_BORDER,
        lt ? alg_color{192, 194, 208, 255} : alg_color{74, 74, 84, 255});
    alg_widget_set_style_number(menu_panel, ALGUI_STYLE_POPUP_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(menu_panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);

    const alg_rect mr = alg_widget_get_bounds(menu_panel);
    st->ctx_callbacks.clear();
    st->ctx_slots.clear();
    st->ctx_callbacks.reserve(items.size());
    st->ctx_slots.reserve(items.size());
    float y = kPad;
    for (auto& it : items) {
        if (it.is_sep) {
            const alg_rect sr{mr.x + 8.0f, mr.y + y + 3.0f, kMenuW - 16.0f, 1.0f};
            alg_widget sep = alg_container_create(menu_panel, &sr);
            if (sep) {
                alg_widget_set_style_color_all(sep, ALG_STYLE_BACKGROUND,
                    lt ? alg_color{220, 222, 232, 255} : alg_color{62, 62, 70, 255});
            }
            y += kSepH;
            continue;
        }
        const size_t cb_idx = st->ctx_callbacks.size();
        st->ctx_callbacks.push_back(std::move(it.action));
        const alg_rect br{mr.x + kPad, mr.y + y, kMenuW - kPad * 2.0f, kItemH};
        alg_widget btn = alg_button_create(menu_panel, &br, it.text.c_str());
        if (btn) {
            style_flat_popup_button(btn, lt, /*align_left=*/true);
            if (it.muted) {
                alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR,
                    lt ? alg_color{136, 138, 152, 255} : alg_color{136, 138, 148, 255});
            }
            auto slot = std::make_unique<ModuleQuickDropdownState::CtxBtnSlot>();
            slot->state = st;
            slot->index = cb_idx;
            auto* raw_slot = slot.get();
            st->ctx_slots.push_back(std::move(slot));
            alg_widget_on_click(btn, [](alg_widget, void* u) {
                auto* c = static_cast<ModuleQuickDropdownState::CtxBtnSlot*>(u);
                if (!c) return;
                if (auto s = c->state.lock()) {
                    if (c->index < s->ctx_callbacks.size() && s->ctx_callbacks[c->index]) {
                        auto fn = s->ctx_callbacks[c->index];
                        fn();
                    }
                }
            }, raw_slot);
        }
        y += kItemH;
    }
}

int32_t activate_module_quick_node(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                   int32_t id,
                                   bool from_double_click) {
    if (!st || !st->app || id < 0 || static_cast<size_t>(id) >= st->model.nodes.size()) return 0;
    if (st->ctx_popup) {
        algui_popup_close(st->ctx_popup);
        st->ctx_popup = 0;
    }
    IdeApp& app = *st->app;
    const auto nd = st->model.nodes[static_cast<size_t>(id)];
    if (nd.doc_key == "placeholder:fav") {
        prompt_add_module_to_group(app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        return 1;
    }
    if (nd.doc_key == "placeholder:autoload") {
        prompt_add_module_to_group(app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
        return 1;
    }
    if (nd.doc_key == "placeholder:ecom") {
        if (st->model.filter.empty()) {
            close_module_quick_dropdown(app);
            reveal_path_in_os_explorer(app, resolve_default_ecom_dir_utf8(), false);
            return 1;
        }
        return 0;
    }
    if (!nd.kids.empty() && st->tree) {
        if (from_double_click) return 0; // 交给 algui_tree 默认双击展开/收起
        const int32_t cur = algui_tree_is_expanded(st->tree, id);
        algui_tree_expand(st->tree, id, cur ? 0 : 1);
        return 1;
    }
    if (nd.node_kind != TreeNodeKind::ModuleRef || nd.lib_path.empty()) return 0;

    std::error_code ec;
    if (!fs::exists(core::utf8_to_fs_path(nd.lib_path), ec)) {
        show_ide_toast(app, "模块文件不存在，可右键执行“刷新 - 清理不存在的模块”。", 2);
        return 1;
    }

    if (!app.has_loaded_project) {
        close_module_quick_dropdown(app);
        core::EcModuleSummary sum;
        std::string err;
        const std::string pw = lookup_ide_module_password(app, nd.lib_path);
        (void)core::inspect_ec_module_file(nd.lib_path, pw, sum, err);
        open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
        show_ide_toast(app, "当前未打开工程，已查看模块信息（打开工程后双击可快速引用）");
        return 1;
    }

    reference_ec_module_interactive(app, nd.lib_path, app.window, [st](bool ok) {
        if (ok && st && st->app && st->popup && algui_popup_is_open(st->app->module_quick_btn)) {
            st->rebuild_tree();
        }
    });
    return 1;
}

} // namespace easycore_ide::module_quick_bar_detail
