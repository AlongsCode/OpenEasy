#include "ide_ai_panel.hpp"
#include "ide_chrome_internal.hpp"
#include "ide_resource_preview.hpp"
#include "dialogs_assets.h"
#include "dialogs_config.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_git_panel.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <chrono>
#include <thread>
#endif

namespace easycore_ide {

namespace {

#ifdef _WIN32
std::vector<HWND> snapshot_top_windows() {
    std::vector<HWND> out;
    ::EnumWindows(
        [](HWND h, LPARAM lp) -> BOOL {
            auto* v = reinterpret_cast<std::vector<HWND>*>(lp);
            if (!::IsWindowVisible(h)) return TRUE;
            wchar_t text[256] = {0};
            if (::GetWindowTextW(h, text, 256) <= 0) return TRUE;
            if (v->size() < 512u) v->push_back(h);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    return out;
}

void force_foreground_window(HWND h, HWND expected_fg) {
    if (h == nullptr || !::IsWindow(h)) return;
    const HWND fg = ::GetForegroundWindow();
    if (expected_fg != nullptr && fg != expected_fg) return;
    if (::IsIconic(h)) ::ShowWindow(h, SW_RESTORE);
    if (::SetForegroundWindow(h)) return;
    const DWORD fg_tid = fg != nullptr ? ::GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD cur_tid = ::GetCurrentThreadId();
    if (fg_tid != 0 && fg_tid != cur_tid) ::AttachThreadInput(cur_tid, fg_tid, TRUE);
    ::BringWindowToTop(h);
    ::SetForegroundWindow(h);
    if (fg_tid != 0 && fg_tid != cur_tid) ::AttachThreadInput(cur_tid, fg_tid, FALSE);
}

// 将外部打开的目标窗口置前（仅在 IDE 仍为前台且匹配目标进程/新开的资源管理器或主窗口时触发，避免误抢无关后台窗口）。
void bring_new_window_to_front(DWORD launched_pid, std::vector<HWND> before, HWND ide_hwnd,
                               std::wstring fallback_title) {
    const DWORD self_pid = ::GetCurrentProcessId();
    std::thread([launched_pid, before = std::move(before), ide_hwnd, fallback_title = std::move(fallback_title),
                 self_pid]() {
        for (int attempt = 0; attempt < 25; ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            const HWND fg = ::GetForegroundWindow();
            if (fg != ide_hwnd) return;
            struct Ctx {
                const std::vector<HWND>* before;
                DWORD launched_pid;
                DWORD self_pid;
                HWND ide_hwnd;
                const std::wstring* fallback;
                HWND found;
            } ctx{&before, launched_pid, self_pid, ide_hwnd, &fallback_title, nullptr};
            ::EnumWindows(
                [](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<Ctx*>(lp);
                    if (h == c->ide_hwnd || !::IsWindowVisible(h)) return TRUE;
                    DWORD pid = 0;
                    ::GetWindowThreadProcessId(h, &pid);
                    if (pid == 0 || pid == c->self_pid) return TRUE;
                    if (c->launched_pid != 0 && pid == c->launched_pid) {
                        if (::GetWindow(h, GW_OWNER) == nullptr) {
                            c->found = h;
                            return FALSE;
                        }
                        return TRUE;
                    }
                    wchar_t text[512] = {0};
                    const int n = ::GetWindowTextW(h, text, 512);
                    if (n <= 0) return TRUE;
                    const bool is_new = std::find(c->before->begin(), c->before->end(), h) == c->before->end();
                    if (!c->fallback->empty()) {
                        wchar_t cls[64] = {0};
                        if (::GetClassNameW(h, cls, 64) && ::lstrcmpW(cls, L"CabinetWClass") == 0 &&
                            (is_new || std::wstring(text, static_cast<size_t>(n)) == *c->fallback)) {
                            c->found = h;
                            return FALSE;
                        }
                        return TRUE;
                    }
                    if (c->launched_pid == 0 && is_new &&
                        ::GetWindow(h, GW_OWNER) == nullptr &&
                        (::GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0) {
                        c->found = h;
                        return FALSE;
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&ctx));
            if (ctx.found != nullptr) {
                force_foreground_window(ctx.found, ide_hwnd);
                return;
            }
        }
    }).detach();
}
#endif

// 输出页链接 Ctrl+左键：URL 用默认浏览器打开；路径在资源管理器中打开目录/定位文件，不启动文件本身。
void open_console_link_target(int32_t kind, const std::string& target) {
    if (target.empty()) return;
#ifdef _WIN32
    const HWND ide_hwnd = ::GetForegroundWindow();
    std::vector<HWND> before = snapshot_top_windows();
    ::AllowSetForegroundWindow(ASFW_ANY);
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"open";
    sei.nShow = SW_SHOWNORMAL;
    std::wstring file;
    std::wstring params;
    std::wstring fallback;
    if (kind == ALGUI_CONSOLE_LINK_URL) {
        std::string url = target;
        auto prefix_ci = [&url](const char* p) {
            const size_t n = std::strlen(p);
            if (url.size() < n) return false;
            for (size_t k = 0; k < n; ++k) {
                char a = url[k], b = p[k];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                if (a != b) return false;
            }
            return true;
        };
        if (url.find("://") == std::string::npos && !prefix_ci("mailto:")) {
            url = "http://" + url;
        }
        file = core::utf8_to_fs_path(url).wstring();
    } else {
        std::error_code ec;
        const std::filesystem::path p = core::utf8_to_fs_path(target);
        if (!std::filesystem::exists(p, ec)) return;
        const bool is_dir = std::filesystem::is_directory(p, ec);
        file = L"explorer.exe";
        if (is_dir) {
            params = L"\"" + p.wstring() + L"\"";
            fallback = p.filename().wstring();
            if (fallback.empty()) fallback = p.parent_path().filename().wstring();
        } else {
            params = L"/select,\"" + p.wstring() + L"\"";
            fallback = p.parent_path().filename().wstring();
        }
    }
    sei.lpFile = file.c_str();
    if (!params.empty()) sei.lpParameters = params.c_str();
    DWORD pid = 0;
    if (::ShellExecuteExW(&sei)) {
        if (sei.hProcess != nullptr) {
            pid = ::GetProcessId(sei.hProcess);
            ::CloseHandle(sei.hProcess);
        }
    } else {
        ::ShellExecuteW(nullptr, L"open", file.c_str(), params.empty() ? nullptr : params.c_str(), nullptr,
                        SW_SHOWNORMAL);
    }
    bring_new_window_to_front(pid, std::move(before), ide_hwnd, std::move(fallback));
#else
    (void)kind;
#endif
}

std::unordered_map<IdeApp*, alg_timer> g_lib_search_debounce_timers;
std::unordered_map<IdeApp*, alg_timer> g_err_search_debounce_timers;

void schedule_lib_search_refresh(IdeApp& app) {
    if (!app.engine) {
        populate_library_tree(app);
        return;
    }
    auto& tid = g_lib_search_debounce_timers[&app];
    if (tid != 0) {
        alg_timer_cancel(app.engine, tid);
        tid = 0;
    }
    tid = alg_timer_start(app.engine, 150, 0, [](alg_engine eng, alg_timer id, void* u) {
        auto* a = static_cast<IdeApp*>(u);
        if (!a) return;
        if (auto it = g_lib_search_debounce_timers.find(a);
            it != g_lib_search_debounce_timers.end() && it->second == id) {
            g_lib_search_debounce_timers.erase(it);
        }
        if (a->engine == eng && a->lib_tree) {
            populate_library_tree(*a);
        }
    }, &app);
}

void schedule_err_search_refresh(IdeApp& app) {
    if (!app.engine) {
        rebuild_error_list(app);
        return;
    }
    auto& tid = g_err_search_debounce_timers[&app];
    if (tid != 0) {
        alg_timer_cancel(app.engine, tid);
        tid = 0;
    }
    tid = alg_timer_start(app.engine, 150, 0, [](alg_engine eng, alg_timer id, void* u) {
        auto* a = static_cast<IdeApp*>(u);
        if (!a) return;
        if (auto it = g_err_search_debounce_timers.find(a);
            it != g_err_search_debounce_timers.end() && it->second == id) {
            g_err_search_debounce_timers.erase(it);
        }
        if (a->engine == eng && a->err_list) {
            rebuild_error_list(*a);
        }
    }, &app);
}

void build_program_tree_panel(IdeApp& app) {
    // 左侧「程序」（附带图片/声音资源悬停浮窗与单击缩略图/魔数预览条）
    auto& d_prog = chrome_detail::mount_ide_decl_panel(app, app.slot_prog, kProgramPanelJson);
    app.prog_tree = d_prog.find("prog_tree");
    app.prog_search = d_prog.find("prog_search");
    if (app.prog_search) {
        alg_widget_set_style_number(app.prog_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.prog_search);
    }
    if (app.prog_tree) {
        alg_widget_set_style_number(app.prog_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
    }
    populate_program_tree(app);
    mount_prog_tree_resource_preview(app);
    algui::Tree(app.prog_tree)
        .on_select([](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (id < 0 || id >= static_cast<int32_t>(a.prog_model.nodes.size())) {
                hide_prog_tree_resource_click_preview(a);
                return;
            }
            const auto& nd = a.prog_model.nodes[static_cast<size_t>(id)];
            if ((nd.node_kind == TreeNodeKind::PicResource ||
                 nd.node_kind == TreeNodeKind::SoundResource) && nd.res_id != 0u) {
                show_prog_tree_resource_click_preview(a, nd.res_id, /*activate_hint_tab=*/true);
                return;
            }
            hide_prog_tree_resource_click_preview(a);
            if (nd.node_kind != TreeNodeKind::ModuleRef && nd.node_kind != TreeNodeKind::ModuleSymbol) return;
            core::HintTableDoc doc;
            if (build_prog_module_node_doc(a, nd, &doc)) {
                show_ide_hint_doc(a, !nd.detail_text.empty() ? nd.detail_text : nd.label,
                                  std::move(doc), /*activate_tab=*/true);
            } else if (!nd.detail_text.empty()) {
                show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
            }
        }, &app)
        .on_activate([](alg_widget, int32_t id, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            if (id >= 0 && id < static_cast<int32_t>(a.prog_model.nodes.size())) {
                const auto node = a.prog_model.nodes[static_cast<size_t>(id)];
                // 分组目录与可展开模块节点的展开/收起交给展开箭头、双击与左右键，单击仅选中不反复切换
                if (node.node_kind == TreeNodeKind::Folder) {
                    return 0;
                }
                if ((node.node_kind == TreeNodeKind::PicResource ||
                     node.node_kind == TreeNodeKind::SoundResource) && node.res_id != 0u) {
                    // 单击树里的资源：定位资源行并同步展示结构化摘要与缩略图/试听预览条；双击打开属性窗口
                    (void)focus_resource_row_by_id(a, node.res_id);
                    show_prog_tree_resource_click_preview(a, node.res_id, /*activate_hint_tab=*/true);
                    return 1;
                }
                hide_prog_tree_resource_click_preview(a);
                if (node.node_kind == TreeNodeKind::ModuleRef || node.node_kind == TreeNodeKind::ModuleSymbol) {
                    core::HintTableDoc doc;
                    if (build_prog_module_node_doc(a, node, &doc)) {
                        show_ide_hint_doc(a, !node.detail_text.empty() ? node.detail_text : node.label,
                                          std::move(doc), /*activate_tab=*/true);
                    } else if (!node.detail_text.empty()) {
                        show_ide_hint(a, node.detail_text, /*activate_tab=*/true);
                    }
                    return 1;
                }
                if (node.node_kind == TreeNodeKind::DataType && node.data_type_index >= 0) {
                    (void)focus_datatype_decl(a, node.data_type_index);
                    return 1;
                }
                if (node.node_kind == TreeNodeKind::Subroutine && node.asm_index >= 0) {
                    (void)focus_subroutine_decl(a, node.asm_index, node.handler_id, node.label);
                    return 1;
                }
                if (node.node_kind == TreeNodeKind::DllCommand && node.dll_cmd_index >= 0) {
                    (void)focus_dll_command_decl(a, node.dll_cmd_index);
                    return 1;
                }
                if (node.doc_key == "dialog:module_manager") {
                    // 模块引用表双击才弹出系统多选模块对话框，单击仅选中
                    return 0;
                }
                if (!node.doc_key.empty()) { open_doc_by_key(a, node.doc_key, node.asm_index); return 1; }
                if (node.doc_tab >= 0) { select_doc_tab(a, node.doc_tab); return 1; }
            }
            return 0;
        }, &app);
    if (app.prog_tree) {
        algui_tree_on_double_click(app.prog_tree, [](alg_widget, int32_t id, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            hide_prog_tree_resource_hover_preview(a);
            if (id >= 0 && id < static_cast<int32_t>(a.prog_model.nodes.size())) {
                const auto& node = a.prog_model.nodes[static_cast<size_t>(id)];
                if (node.node_kind == TreeNodeKind::PicResource && node.res_id != 0u) {
                    open_image_res_prop_dialog(a, true, nullptr, node.res_id);
                    return 1;
                }
                if (node.node_kind == TreeNodeKind::SoundResource && node.res_id != 0u) {
                    open_sound_res_prop_dialog(a, true, nullptr, node.res_id);
                    return 1;
                }
                if (node.doc_key == "dialog:module_manager") {
                    pick_and_reference_ec_modules(a, a.window);
                    return 1;
                }
            }
            return 0;
        }, &app);
        algui_tree_on_expand(app.prog_tree, [](alg_widget, int32_t id, int32_t expanded, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            hide_prog_tree_resource_hover_preview(a);
            if (a.prog_tree_binding || !a.has_loaded_project) return;
            if (id < 0 || static_cast<size_t>(id) >= a.prog_model.nodes.size()) return;
            const std::string key = prog_tree_node_state_key(a.prog_model.nodes[static_cast<size_t>(id)]);
            if (expanded != 0) a.prog_tree_expanded.insert(key);
            else a.prog_tree_expanded.erase(key);
            // 不写回工程 editFilter 的展开位：展开状态只在本次会话保留，重新打开工程默认全收缩。
        }, &app);
        algui_tree_on_context_menu(app.prog_tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            hide_prog_tree_resource_hover_preview(a);
            return show_prog_tree_context_menu(a, id, x, y);
        }, &app);
        alg_widget_on_key(app.prog_tree, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                            int32_t alt, void* u) -> int32_t {
            if (key == ALG_KEY_DELETE && !shift && !ctrl && !alt) {
                return delete_selected_prog_tree_item_cmd(*static_cast<IdeApp*>(u)) ? 1 : 0;
            }
            return 0;
        }, &app);
    }
}

void build_library_tree_panel(IdeApp& app) {
    // 左侧「支持库」（实时搜索 + 可展开库/分类/命令/数据类型/常量树 + 选中详情输出）
    auto& d_lib = chrome_detail::mount_ide_decl_panel(app, app.slot_lib, kLibraryPanelJson);
    app.lib_tree = d_lib.find("lib_tree");
    app.lib_search = d_lib.find("lib_search");
    if (app.lib_search) {
        alg_widget_set_style_number(app.lib_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.lib_search);
    }
    if (app.lib_tree) {
        alg_widget_set_style_number(app.lib_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
    }
    populate_library_tree(app);
    if (app.lib_search) {
        algui::EditBox(app.lib_search).on_change([](alg_widget, void* u) {
            schedule_lib_search_refresh(*static_cast<IdeApp*>(u));
        }, &app);
    }
    if (app.lib_tree) {
        algui::Tree(app.lib_tree)
            .on_select([](alg_widget, int32_t id, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (id >= 0 && id < static_cast<int32_t>(a.lib_model.nodes.size())) {
                    const auto& nd = a.lib_model.nodes[static_cast<size_t>(id)];
                    if (!nd.detail_text.empty()) {
                        core::HintTableDoc doc;
                        if (build_lib_node_doc(a, nd, &doc)) {
                            show_ide_hint_doc(a, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                        } else {
                            show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
                        }
                    }
                }
            }, &app)
            .on_activate([](alg_widget, int32_t id, void* u) -> int32_t {
                auto& a = *static_cast<IdeApp*>(u);
                if (id >= 0 && id < static_cast<int32_t>(a.lib_model.nodes.size())) {
                    const auto nd = a.lib_model.nodes[static_cast<size_t>(id)];
                    if (!nd.detail_text.empty()) {
                        core::HintTableDoc doc;
                        if (build_lib_node_doc(a, nd, &doc)) {
                            show_ide_hint_doc(a, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                        } else {
                            show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
                        }
                    }
                    // 支持库根节点与分类/数据类型节点的展开/折叠由展开箭头、双击与左右键控制，
                    // 单击行体仅选中并刷新底部提示，避免点箭头或双击时二次反转
                    if (!nd.detail_text.empty()) return 1;
                }
                return 0;
            }, &app);
        algui_tree_on_context_menu(app.lib_tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            return show_lib_tree_context_menu(*static_cast<IdeApp*>(u), id, x, y);
        }, &app);
    }
}

void build_toolbox_and_side_panels(IdeApp& app, bool start_icon_mode) {
    // 右侧「窗口组件箱」（单个超级列表框驱动 LIST / ICON / TILE 三视图 + 实时搜索）+ AI / Git 面板
    auto& d_tb = chrome_detail::mount_ide_decl_panel(app, app.slot_toolbox, kToolboxPanelJson);
    mount_ai_panel(app);
    mount_git_panel(app);
    auto& ds = ensure_designer_subsystem(app);
    ds.tb_search = d_tb.find("tb_search");
    if (ds.tb_search) {
        alg_widget_set_style_number(ds.tb_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, ds.tb_search);
    }
    ds.tb_mode_btn = d_tb.find("btn_tb_mode");
    app.tb_list = d_tb.find("tb_list");
    d_tb.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "toolbox.cycle_mode") cycle_toolbox_mode(app);
    });
    const float tb_w[1] = {0.0f};
    const char* tb_t[1] = {"组件"};
    algui::ListView tb_lv(app.tb_list);
    tb_lv.columns(tb_w, tb_t, 1).group_full_toggle(true);
    ds.tb_group_basic = tb_lv.add_group("基本组件");
    ds.tb_group_extra = tb_lv.add_group("扩展组件");
    rebuild_toolbox(app);
    tb_lv.on_select([](alg_widget w, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (is_debug_readonly(a)) return;
        (void)w;
        if (id >= 0 && static_cast<size_t>(id) < a.visible_toolbox_indices.size()) {
            const int32_t ci = a.visible_toolbox_indices[static_cast<size_t>(id)];
            if (ci >= 0 && static_cast<size_t>(ci) < a.toolbox_items.size()) {
                const auto& item = a.toolbox_items[static_cast<size_t>(ci)];
                if (item.name == "指针") {
                    a.armed_tool_name.clear();
                    a.armed_tool_data_type = 0;
                    sync_status_and_title(a, "设计模式: 指针选择（可框选 / 拖拉组件）");
                } else {
                    a.armed_tool_name = item.name;
                    a.armed_tool_data_type = item.data_type;
                    const uint32_t hint_dt = item.data_type != 0u
                        ? item.data_type
                        : a.fne_host.find_unit_type_by_name(item.name.c_str());
                    show_unit_type_hint(a, hint_dt, item.name);
                    sync_status_and_title(a, ("放置模式 [" + item.name + "]：在设计窗单击放默认尺寸或拖出虚线框（按住 Shift 连续放置 · Esc 取消）").c_str());
                }
            }
        }
    }, &app);
    algui_list_view_on_activate(app.tb_list, [](alg_widget, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (is_debug_readonly(a)) return;
        if (id >= 0 && static_cast<size_t>(id) < a.visible_toolbox_indices.size()) {
            const int32_t ci = a.visible_toolbox_indices[static_cast<size_t>(id)];
            if (ci >= 0 && static_cast<size_t>(ci) < a.toolbox_items.size()) {
                const auto& item = a.toolbox_items[static_cast<size_t>(ci)];
                place_component_from_toolbox(a, item.name.c_str(), item.data_type);
                disarm_toolbox_tool(a, /*quiet=*/true);
            }
        }
    }, &app);
    algui::EditBox(ds.tb_search).on_change([](alg_widget, void* u) {
        rebuild_toolbox(*static_cast<IdeApp*>(u));
    }, &app);
    const alg_list_view_mode saved_tb_mode =
        app.suppress_mru_persist ? ALG_LIST_VIEW_LIST :
        (app.general_settings.toolbox_view_mode == "icon") ? ALG_LIST_VIEW_ICON :
        (app.general_settings.toolbox_view_mode == "tile") ? ALG_LIST_VIEW_TILE : ALG_LIST_VIEW_LIST;
    apply_toolbox_mode(app, start_icon_mode ? ALG_LIST_VIEW_ICON : saved_tb_mode);
}

void build_hint_panel(IdeApp& app) {
    auto& d_hint = chrome_detail::mount_ide_decl_panel(app, app.slot_hint, kHintPanelJson);
    app.hint_memo = d_hint.find("hint_memo");
    if (app.hint_memo) {
        algui::layout_item(app.hint_memo).flex_grow(1.0f);
        algui_edit_box_on_context_menu(app.hint_memo, [](alg_widget, float wx, float wy, void* u) -> int32_t {
            return show_hint_memo_context_menu(*static_cast<IdeApp*>(u), wx, wy);
        }, &app);
        const char* init_hint = alg_widget_get_text(app.hint_memo);
        if (init_hint) app.hint_raw_text = init_hint;
    }
    // 提示面板表格视图（与文本编辑框互斥显示，按 ui.hintViewMode 切换）
    if (alg_widget hint_root = d_hint.find("hint_root")) {
        app.hint_table_view = alg_widget_create_ex(hint_root, "easycore.hint_table", &kZeroRect);
        if (app.hint_table_view) {
            alg_widget_set_focusable(app.hint_table_view, 0);
            algui::layout_item(app.hint_table_view).flex_grow(1.0f);
            alg_widget_set_visible(app.hint_table_view, 0);
            if (auto* hs = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
                hs && hs->magic == kHintTableMagic) {
                hs->app = &app;
                hs->source_text = app.hint_raw_text;
                hs->doc_dirty = true;
            }
        }
    }
    apply_hint_view_mode(app, app.general_settings.hint_view_mode == 1, /*persist=*/false);
}

void build_error_list_panel(IdeApp& app) {
    auto& d_err = chrome_detail::mount_ide_decl_panel(app, app.slot_errors, kErrorListPanelJson);
    app.err_list = d_err.find("err_list");
    app.err_search = d_err.find("err_search");
    app.err_scope_cb = d_err.find("err_scope");
    app.err_btn_e = d_err.find("btn_err_e");
    app.err_btn_w = d_err.find("btn_err_w");
    app.err_btn_m = d_err.find("btn_err_m");
    if (app.err_scope_cb) {
        algui::ComboBox(app.err_scope_cb).add("整个解决方案").add("当前文档").select(0);
        algui_combo_box_on_change(app.err_scope_cb, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.err_scope_mode = (idx == 1) ? 1 : 0;
            rebuild_error_list(a);
        }, &app);
    }
    algui::ComboBox(d_err.find("err_source")).add("生成 + IntelliSense").add("仅生成").select(0);
    for (alg_widget b : {app.err_btn_e, app.err_btn_w, app.err_btn_m}) {
        if (b) { alg_button_set_checkable(b, 1); alg_button_set_checked(b, 1); }
    }
    d_err.on_command([&app](alg_widget b, std::string_view cmd, std::string_view) {
        if (cmd == "err.copy") {
            if (copy_selected_error_diag_cmd(app, false)) {
                show_ide_toast(app, "已复制错误诊断到剪贴板", 1);
            }
            return;
        }
        if (cmd == "err.clear") {
            clear_error_list_cmd(app);
            return;
        }
        const bool on = alg_button_is_checked(b) != 0;
        if (cmd == "err.toggle_e") app.filter_err = on;
        else if (cmd == "err.toggle_w") app.filter_warn = on;
        else if (cmd == "err.toggle_m") app.filter_msg = on;
        rebuild_error_list(app);
    });
    const alg_list_column err_cols[5] = {
        {"代码", 96, 64, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"说明", 0, 140, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"项目", 132, 80, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"文件", 168, 90, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"行",   64, 44, ALG_ALIGN_RIGHT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui::ListView(app.err_list).column_defs(err_cols, 5);
    algui_list_view_on_select(app.err_list, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.suppress_err_select_jump || row < 0) return;
        (void)jump_to_error_diag(a, static_cast<size_t>(row), /*focus_editor=*/false);
    }, &app);
    algui_list_view_on_activate(app.err_list, [](alg_widget, int32_t row, void* u) {
        if (row >= 0) (void)jump_to_error_diag(*static_cast<IdeApp*>(u), static_cast<size_t>(row), /*focus_editor=*/true);
    }, &app);
    algui_list_view_on_context_menu(app.err_list, [](alg_widget, float wx, float wy, void* u) -> int32_t {
        return show_error_list_context_menu(*static_cast<IdeApp*>(u), wx, wy);
    }, &app);
    rebuild_error_list(app);
    if (app.err_search) {
        alg_widget_set_style_number(app.err_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.err_search);
        alg_widget_on_focus(app.err_search, [](alg_widget w, int32_t focused, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.err_search_focused = (focused != 0);
            const char* txt = alg_widget_get_text(w);
            const bool has_txt = (txt != nullptr && txt[0] != '\0');
            alg_spring_set_target(&a.err_search_w, (a.err_search_focused || has_txt) ? 236.0f : 176.0f);
            request_debug_ticker_frame(a, 16.0f);
        }, &app);
        algui::EditBox(app.err_search).on_change([](alg_widget w, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            schedule_err_search_refresh(a);
            const char* txt = alg_widget_get_text(w);
            const bool has_txt = (txt != nullptr && txt[0] != '\0');
            if (!a.err_search_focused && !has_txt && a.err_search_w.target > 177.0f) {
                alg_spring_set_target(&a.err_search_w, 176.0f);
                request_debug_ticker_frame(a, 16.0f);
            }
        }, &app);
    }
}

void build_output_panel(IdeApp& app) {
    auto& d_out = chrome_detail::mount_ide_decl_panel(app, app.slot_output, kOutputPanelJson);
    app.out_console = d_out.find("out_console");
    if (app.out_console) {
        // 调试输出可能一次打印上万行，提高保留上限并兼顾窗口改宽时的折行重测开销。
        alg_widget_set_style_number(app.out_console, ALGUI_STYLE_CONSOLE_MAX_LINES, 20000.0f, ALG_STYLE_ANY_STATE);
        algui_console_on_context_menu(app.out_console, [](alg_widget, float wx, float wy, void* u) -> int32_t {
            return show_output_console_context_menu(*static_cast<IdeApp*>(u), wx, wy);
        }, &app);
        algui_console_on_link(app.out_console, [](alg_widget, int32_t kind, const char* target, void*) {
            open_console_link_target(kind, target != nullptr ? std::string(target) : std::string());
        }, nullptr);
    }
    app.out_auto_clear = d_out.find("out_auto_clear");
    if (app.out_auto_clear) {
        algui_check_box_set_checked(app.out_auto_clear,
                                    app.general_settings.auto_clear_output_on_debug ? 1 : 0);
        alg_widget_on_click(app.out_auto_clear, [](alg_widget w, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.general_settings.auto_clear_output_on_debug = (algui_check_box_is_checked(w) != 0);
            (void)core::save_ide_general_settings(a.general_settings);
        }, &app);
    }
    algui::ComboBox(d_out.find("out_source")).add("调试").add("生成").add("设计器").select(0);
    d_out.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "out.clear") {
            algui::Console(app.out_console).clear();
            sync_status_and_title(app, "已清空输出控制台");
        } else if (cmd == "out.copy") {
            if (copy_output_console_cmd(app, false)) {
                show_ide_toast(app, "已复制输出到剪贴板", 1);
            }
        } else if (cmd == "out.copy_all") {
            if (copy_output_console_cmd(app, true)) {
                show_ide_toast(app, "已复制全部输出到剪贴板", 1);
            }
        }
    });
    if (app.out_console) {
        algui_console_on_activate(app.out_console, [](alg_widget, int32_t idx, void* u) {
            (void)jump_to_output_line_cmd(*static_cast<IdeApp*>(u), idx);
        }, &app);
    }
    if (!app.fne_host.core_loaded()) {
        log_out(app, ALG_CONSOLE_WARN,
                "未加载核心支持库" +
                    (app.fne_init_error.empty() ? std::string() : ("：" + app.fne_init_error)) +
                    "（请在「工具 → 支持库配置」中指定核心支持库目录）");
    }
}

void build_search_results_panel(IdeApp& app) {
    auto& d_sym = chrome_detail::mount_ide_decl_panel(app, app.slot_sym, kSearchResultsPanelJson);
    app.sym_summary_lbl = d_sym.find("sym_summary");
    app.sym_list = d_sym.find("watch_list");
    d_sym.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "sym.prev") (void)jump_adjacent_search_hit_cmd(app, -1);
        else if (cmd == "sym.next") (void)jump_adjacent_search_hit_cmd(app, 1);
        else if (cmd == "sym.find") open_global_search_dialog(app, true);
        else if (cmd == "sym.copy") (void)copy_selected_search_hit_cmd(app, false);
        else if (cmd == "sym.clear") clear_search_results_cmd(app);
    });
    if (app.sym_list) {
        alg_list_column sym_cols[3]{
            {"位置",     196.0f, 110.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"匹配内容", 0.0f,   160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"类别",     92.0f,  68.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        };
        algui::ListView(app.sym_list).column_defs(sym_cols, 3);
        algui_list_view_on_activate(app.sym_list, [](alg_widget, int32_t row, void* u) {
            if (row >= 0) jump_to_search_hit(*static_cast<IdeApp*>(u), static_cast<size_t>(row));
        }, &app);
    }
    update_search_results_summary(app);
}

void build_debug_bottom_panels(IdeApp& app) {
    const auto slots = debug_dock_slots(app);
    // 调用栈选中即切换源码和变量，双击或按 Enter 打开变量面板。
    setup_debug_stack_panel(app, chrome_detail::mount_ide_decl_panel(app, slots.stk, kDebugStackPanelJson));
    setup_debug_variables_panel(app, chrome_detail::mount_ide_decl_panel(app, slots.var, kDebugVariablesPanelJson));
    // 监视面板（添加/删除/清空工具条 + 实时表达式求值表 + 双击打开求值窗）
    setup_debug_watches_panel(app, chrome_detail::mount_ide_decl_panel(app, slots.wat, kDebugWatchPanelJson));
    // 诊断监控面板（#179 风格真实目标进程 CPU 占用与内存实时波动曲线）
    setup_debug_telemetry_panel(app, chrome_detail::mount_ide_decl_panel(app, slots.telemetry, kDebugTelemetryPanelJson));
}

} // namespace

namespace chrome_detail {

void build_dock_shell(IdeApp& app, bool start_code) {
    auto root_col = algui::column(algui::Ui(alg_window_root(app.window)))
                        .fill_parent(true)
                        .gap(0.0f)
                        .background({30, 30, 30, 255});
    app.root_col = root_col.handle();

    auto dock = algui::dock_pane(algui::Ui(root_col.handle()));
    algui::layout_item(dock.handle()).flex_grow(1.0f).min_height(200.0f);
    dock.tabs_bottom(true).divider_width(0.0f);
    app.dock = dock.handle();
    alg_widget_set_style_number(app.dock, "dock-card-radius", 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.dock, "dock-outer-pad", 3.0f, ALG_STYLE_ANY_STATE);

    // Dock 配色（纯中性炭黑 B-R=0 + VS 2026 Fluent 圆角工具卡片 + 克制 1px 紫线）
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_BG, {30, 30, 30, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_SELECTED, {38, 38, 38, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_HOVER, {50, 50, 54, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_TEXT, {164, 164, 164, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACTIVE_TEXT, {242, 242, 242, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACCENT, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_BORDER, {54, 54, 58, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_ACTIVE_BORDER, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, "dock-card-bg", {34, 34, 36, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_CLOSE_HOVER, {196, 43, 28, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_COLOR, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_BG, {38, 38, 38, 244});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_PREVIEW_COLOR, {145, 132, 238, 68});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_SPLITTER_HANDLE_COLOR, {30, 30, 30, 255});

    // 停靠布局骨架
    app.slot_docs = dock.add("文档", 0, ALGUI_DOCK_CENTER);
    alg_widget_set_style_number(app.slot_docs, ALGUI_STYLE_DOCK_PANE_TOOLS, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_docs, ALGUI_STYLE_DOCK_PANE_NO_HEADER, 1.0f, ALG_STYLE_ANY_STATE);

    // 先挂左侧工作区作为外层水平分割，再把右侧组件箱挂到文档区右侧（内层分割）；
    // 切换设计窗/代码页显隐右侧组件箱时，保持左侧工作区宽度稳定。
    dock.new_pane_share(0.165f);
    app.slot_lib  = dock.add("支持库", app.slot_docs, ALGUI_DOCK_LEFT);
    app.slot_prog = dock.add("程序",   app.slot_lib,  ALGUI_DOCK_CENTER);
    app.slot_prop = dock.add("属性",   app.slot_lib,  ALGUI_DOCK_CENTER);
    set_git_panel_slot(app, dock.add("版本控制", app.slot_lib, ALGUI_DOCK_CENTER));
    dock.select(app.slot_prog);

    // 恢复上次保存的右侧停靠组宽度（窗口组件箱 / AI 助手共用同一停靠组）
    dock.new_pane_share(static_cast<float>(std::clamp(app.general_settings.right_dock_share, 0.05, 0.60)));
    app.slot_toolbox = dock.add("窗口组件箱", app.slot_docs, ALGUI_DOCK_RIGHT);
    set_ai_panel_slot(app, dock.add("AI 助手", app.slot_toolbox, ALGUI_DOCK_CENTER));
    dock.select(app.slot_toolbox);

    dock.new_pane_share(0.24f);
    app.slot_hint      = dock.add("提示", 0, ALGUI_DOCK_BOTTOM);
    app.slot_errors    = dock.add("错误列表", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_output    = dock.add("输出", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_sym       = dock.add("查找符号结果", app.slot_hint, ALGUI_DOCK_CENTER);
    const alg_widget slot_stk       = dock.add("调用栈", app.slot_hint, ALGUI_DOCK_CENTER);
    const alg_widget slot_var       = dock.add("变量", app.slot_hint, ALGUI_DOCK_CENTER);
    const alg_widget slot_wat       = dock.add("监视", app.slot_hint, ALGUI_DOCK_CENTER);
    const alg_widget slot_telemetry = dock.add("诊断监控", app.slot_hint, ALGUI_DOCK_CENTER);
    set_debug_dock_slots(app, slot_stk, slot_var, slot_wat, slot_telemetry);
    dock.select(start_code ? app.slot_errors : app.slot_hint);
}

void register_dock_pane_keys_and_restore_layout(IdeApp& app) {
    // 给所有停靠面板登记稳定键，再恢复上次保存的完整布局（停靠树/宽度高度/分组/悬浮窗）
    const auto dbg_slots = debug_dock_slots(app);
    algui_dock_set_pane_key(app.dock, app.slot_docs,       "docs");
    algui_dock_set_pane_key(app.dock, app.slot_lib,        "lib");
    algui_dock_set_pane_key(app.dock, app.slot_prog,       "prog");
    algui_dock_set_pane_key(app.dock, app.slot_prop,       "prop");
    algui_dock_set_pane_key(app.dock, git_panel_slot(app), "git");
    algui_dock_set_pane_key(app.dock, app.slot_toolbox,    "toolbox");
    algui_dock_set_pane_key(app.dock, ai_panel_slot(app),  "ai");
    algui_dock_set_pane_key(app.dock, app.slot_hint,       "hint");
    algui_dock_set_pane_key(app.dock, app.slot_errors,     "errors");
    algui_dock_set_pane_key(app.dock, app.slot_output,     "output");
    algui_dock_set_pane_key(app.dock, app.slot_sym,        "sym");
    algui_dock_set_pane_key(app.dock, dbg_slots.stk,       "stk");
    algui_dock_set_pane_key(app.dock, dbg_slots.var,       "var");
    algui_dock_set_pane_key(app.dock, dbg_slots.wat,       "wat");
    algui_dock_set_pane_key(app.dock, dbg_slots.telemetry, "telemetry");
    algui_dock_set_pane_key(app.dock, app.slot_std_tb,     "std_tb");
    algui_dock_set_pane_key(app.dock, app.slot_build_tb,   "build_tb");
    algui_dock_set_pane_key(app.dock, app.slot_align_tb,   "align_tb");

    // 保留一份干净的出厂默认停靠布局快照，供「恢复默认界面布局」真正一键还原位置、比例与可见性
    if (const char* def_json = algui_dock_export_layout(app.dock); def_json && *def_json) {
        app.default_dock_layout_json = def_json;
    }
    if (!app.suppress_mru_persist && !app.general_settings.dock_layout.empty()) {
        // 此时输出面板尚未挂载，导入失败直接保留默认布局。
        algui_dock_import_layout(app.dock, app.general_settings.dock_layout.c_str());
    }
}

void build_side_dock_panels(IdeApp& app, bool start_icon_mode) {
    build_program_tree_panel(app);
    build_library_tree_panel(app);
    build_property_panel(app);
    build_toolbox_and_side_panels(app, start_icon_mode);
}

void build_bottom_panels(IdeApp& app) {
    build_hint_panel(app);
    build_error_list_panel(app);
    build_output_panel(app);
    build_search_results_panel(app);
    build_debug_bottom_panels(app);
}

} // namespace chrome_detail

} // namespace easycore_ide
