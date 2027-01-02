#include "ide_chrome_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_text_utils.hpp"
#include <filesystem>

namespace easycore_ide {

namespace {

std::string welcome_path_text(IdeApp& app) {
    if (!app.welcome_path) return {};
    const char* raw = alg_widget_get_text(app.welcome_path);
    std::string p = raw ? raw : "";
    const size_t b = p.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const size_t e = p.find_last_not_of(" \t\r\n");
    return p.substr(b, e - b + 1);
}

void refresh_welcome_path_warn(IdeApp& app, const char* error_msg = nullptr) {
    if (!app.welcome_path_warn) return;
    if (error_msg && error_msg[0] != '\0') {
        alg_widget_set_text(app.welcome_path_warn, error_msg);
        alg_widget_set_style_color_all(app.welcome_path_warn, "color", alg_color{229, 57, 53, 255});
        return;
    }
    const bool empty = welcome_path_text(app).empty();
    alg_widget_set_text(app.welcome_path_warn,
                        empty ? "可选：留空直接新建内存临时工程，或选择空目录创建到磁盘"
                              : "将在该目录创建 Easy 文本工程（目录名即工程名）");
    alg_widget_set_style_color_all(app.welcome_path_warn, "color", alg_color{140, 140, 146, 255});
}

struct WelcomeTplItem {
    int32_t cat;
    const char* name;
    const char* desc;
    CompIcon icon;
    core::ProjectTemplateKind kind;
};

constexpr WelcomeTplItem kWelcomeTpls[] = {
#ifdef _WIN32
    {1, "Windows 窗口程序", "创建带“_启动窗口”的标准 Windows 桌面 GUI 应用程序（.exe）。",
     CompIcon::FormFile, core::ProjectTemplateKind::WinForm},
    {1, "Windows 控制台程序", "创建无界面的 Windows 命令行与后台工具程序（.exe）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::WinConsole},
    {1, "Windows 动态链接库", "编译导出标准 C/StdCall 接口的 Windows 动态链接库（.dll）。",
     CompIcon::ConstTable, core::ProjectTemplateKind::WinDll},
    {1, "Windows 易语言模块", "封装可复用的类模块、公开子程序与自定义数据类型（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::WinModule},
    {2, "Linux 控制台程序", "面向 Linux x86_64 环境的跨平台命令行程序（ELF）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::LinuxConsole},
    {2, "Linux 易语言模块", "面向 Linux x86_64 环境的跨平台可复用易语言模块（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::LinuxModule},
#else
    {1, "Linux 控制台程序", "面向 Linux x86_64 环境的跨平台命令行程序（ELF）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::LinuxConsole},
    {1, "Linux 易语言模块", "面向 Linux x86_64 环境的跨平台可复用易语言模块（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::LinuxModule},
    {2, "Windows 控制台程序", "创建无界面的 Windows 命令行与后台工具程序（.exe）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::WinConsole},
    {2, "Windows 动态链接库", "编译导出标准 C/StdCall 接口的 Windows 动态链接库（.dll）。",
     CompIcon::ConstTable, core::ProjectTemplateKind::WinDll},
    {2, "Windows 易语言模块", "封装可复用的类模块、公开子程序与自定义数据类型（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::WinModule},
#endif
    {3, "全平台程序", "创建空白主窗口。使用 AlGUI 设计界面，可编译为 Windows、Linux 或 Android 应用。",
     CompIcon::FormFile, core::ProjectTemplateKind::UniversalApp},
    {4, "安卓原生程序 (实验性)", "创建基于 Kotlin Jetpack Compose 与 Rust MiniERT 的安卓原生工程（使用 *.ui.ez 界面语法，支持接入 .aar 外部库）。",
     CompIcon::FormFile, core::ProjectTemplateKind::AndroidNativeApp},
    {4, "鸿蒙原生程序 (实验性)", "创建基于 HarmonyOS NEXT ArkTS/ArkUI 与 Rust MiniERT 的鸿蒙原生工程（使用 *.ui.ez 界面语法，支持接入 .har 外部库）。",
     CompIcon::FormFile, core::ProjectTemplateKind::HarmonyNativeApp},
};

const char* welcome_tpl_desc_text(const IdeApp& app, const WelcomeTplItem& item) {
    if (item.kind == core::ProjectTemplateKind::WinForm &&
        app.general_settings.effective_entry_preference() == 2u) {
        return "按当前系统配置以“_启动子程序”入口创建 Windows 窗口程序（可随时插入新窗口，.exe）。";
    }
    return item.desc;
}

void refresh_welcome_tpl_list(IdeApp& app, int32_t cat_id) {
    if (!app.welcome_tpl) return;
    app.welcome_tpl_visible.clear();
    algui::ListView lv(app.welcome_tpl);
    lv.clear_rows();
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(kWelcomeTpls)); ++i) {
        if (cat_id > 0 && kWelcomeTpls[i].cat != cat_id) continue;
        app.welcome_tpl_visible.push_back(i);
        lv.add_item(kWelcomeTpls[i].name, app.icon(kWelcomeTpls[i].icon), -1);
    }
    if (!app.welcome_tpl_visible.empty()) {
        algui_list_view_set_selected(app.welcome_tpl, 0);
        if (app.welcome_tpl_desc) {
            alg_widget_set_text(app.welcome_tpl_desc,
                                welcome_tpl_desc_text(app, kWelcomeTpls[app.welcome_tpl_visible[0]]));
        }
    } else if (app.welcome_tpl_desc) {
        alg_widget_set_text(app.welcome_tpl_desc, "请选择一个程序模板以创建新工程。");
    }
}

void welcome_try_create(IdeApp& app) {
    const std::string dir = welcome_path_text(app);
    int32_t tpl_idx = 0;
    const int32_t row = app.welcome_tpl ? algui_list_view_selected(app.welcome_tpl) : -1;
    if (row >= 0 && row < static_cast<int32_t>(app.welcome_tpl_visible.size())) {
        tpl_idx = app.welcome_tpl_visible[static_cast<size_t>(row)];
    }
    if (tpl_idx < 0 || tpl_idx >= static_cast<int32_t>(std::size(kWelcomeTpls))) tpl_idx = 0;
    if (!create_new_project_in_workspace(app, kWelcomeTpls[tpl_idx].kind, "新建程序", dir) && !dir.empty()) {
        refresh_welcome_path_warn(app, "创建路径不可用，请选择空目录或输入新目录名");
        if (app.welcome_path) {
            algui_edit_box_shake(app.welcome_path);
            alg_widget_set_focus(app.welcome_path);
        }
    }
}

void init_default_fne_and_sdk_metadata(IdeApp& app) {
    app.support_lib_settings = core::load_ide_support_lib_settings();
    app.lib_meta_cache = core::load_ide_lib_meta_cache();
    if (!app.support_lib_settings.lib_dir.empty()) {
        app.fne_host.set_preferred_lib_dir(app.support_lib_settings.lib_dir);
    }
    if (!app.support_lib_settings.core_lib.empty()) {
        app.fne_host.set_preferred_core_lib(app.support_lib_settings.core_lib);
    }
    app.fne_host.init_default_libraries(app.fne_init_error);
    if (ec::platform::env_get("OPENEASY_LIB_DIR").empty() &&
        ec::platform::env_get("EASY_LIB_DIR").empty() &&
        !app.support_lib_settings.lib_dir.empty() &&
        app.support_lib_settings.lib_dir != app.fne_host.lib_dir_utf8()) {
        std::error_code lec;
        const auto custom_ld = core::utf8_to_fs_path(app.support_lib_settings.lib_dir);
        if (std::filesystem::is_directory(custom_ld, lec)) {
            app.fne_host.scan_library_directory(app.support_lib_settings.lib_dir);
        }
    }
    enrich_scanned_from_cache(app);
    refresh_official_lib_manifest(app);
    refresh_offline_meta_catalog(app);
    if (app.fne_host.core_loaded()) {
        (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, eobjparse::text::Charset::Gbk);
    } else {
        // 未加载核心库时清空 sdk_meta，由主流程报错退出
        app.sdk_meta.clear();
    }
}

void wire_doc_tabs_events(IdeApp& app, algui::Tab& tab) {
    tab.on_change([](alg_widget, int32_t idx, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_context_for_active_tab(a, idx);
        sync_ide_find_bar_for_active_tab(a);
        persist_ide_workspace_state(a);
    }, &app);
    algui_tab_on_closing(app.doc_tabs, [](alg_widget, int32_t idx, void* u) -> int32_t {
        // 统一交由 close_doc_tab_at 处理：附加页销毁，主设计窗/主代码页软隐藏且随时可从程序树重开
        (void)close_doc_tab_at(*static_cast<IdeApp*>(u), idx);
        return 1;
    }, &app);
    algui_tab_on_reorder(app.doc_tabs, [](alg_widget, int32_t from_idx, int32_t to_idx, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t n = static_cast<int32_t>(a.doc_list.size());
        if (from_idx < 0 || from_idx >= n || to_idx < 0 || to_idx >= n || from_idx == to_idx) return;
        auto moved = std::move(a.doc_list[static_cast<size_t>(from_idx)]);
        a.doc_list.erase(a.doc_list.begin() + from_idx);
        a.doc_list.insert(a.doc_list.begin() + to_idx, std::move(moved));
        persist_ide_workspace_state(a);
    }, &app);
    algui_tab_on_context(app.doc_tabs, [](alg_widget tw, int32_t idx, float lx, float ly, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const alg_rect tb = alg_widget_get_bounds(tw);
        (void)show_doc_tab_context_menu(a, idx, tb.x + lx, tb.y + ly);
    }, &app);
}

} // namespace

void refresh_welcome_winform_desc(IdeApp& app) {
    if (!app.welcome_tpl || !app.welcome_tpl_desc) return;
    const int32_t row = algui_list_view_selected(app.welcome_tpl);
    if (row >= 0 && row < static_cast<int32_t>(app.welcome_tpl_visible.size())) {
        alg_widget_set_text(
            app.welcome_tpl_desc,
            welcome_tpl_desc_text(app, kWelcomeTpls[app.welcome_tpl_visible[static_cast<size_t>(row)]]));
    }
}

namespace chrome_detail {

void build_welcome_and_nodoc_panels(IdeApp& app) {
    // 中央空工作区 VS 2026 起始页（默认隐藏，交互式无工程启动与「关闭工程」后展示）
    {
        auto& d_welcome = mount_ide_decl_panel(app, app.welcome_panel, kWelcomePanelJson);
        app.welcome_recent_list = d_welcome.find("welcome_recent_list");
        app.welcome_path = d_welcome.find("welcome_path");
        app.welcome_path_warn = d_welcome.find("welcome_path_warn");
        app.welcome_tpl = d_welcome.find("welcome_tpl");
        app.welcome_cat_tree = d_welcome.find("welcome_cat_tree");
        app.welcome_tpl_desc = d_welcome.find("welcome_tpl_desc");
        if (app.welcome_path) {
            attach_edit_box_context_menu(app, app.welcome_path);
            algui_edit_box_on_change(app.welcome_path, [](alg_widget, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) refresh_welcome_path_warn(*a);
            }, &app);
            refresh_welcome_path_warn(app);
        }
        if (app.welcome_cats.nodes.empty()) {
            const int32_t r_all = app.welcome_cats.add(-1, "全部模板", CompIcon::Folder);
#ifdef _WIN32
            app.welcome_cats.add(r_all, "Windows 程序", CompIcon::FormFile);
            app.welcome_cats.add(r_all, "Linux 程序", CompIcon::CodeFile);
#else
            app.welcome_cats.add(r_all, "Linux 程序", CompIcon::CodeFile);
            app.welcome_cats.add(r_all, "Windows 程序", CompIcon::CodeFile);
#endif
            app.welcome_cats.add(r_all, "全平台程序", CompIcon::FormFile);
            app.welcome_cats.add(r_all, "移动原生程序 (实验性)", CompIcon::FormFile);
        }
        if (app.welcome_cat_tree) {
            alg_item_model m{};
            m.struct_size = sizeof(m);
            m.user = &app.welcome_cats;
            m.row_count = &tm_rows;
            m.cell_text = &tm_text;
            m.child_count = &tm_child_count;
            m.child_at = &tm_child_at;
            algui_tree_set_model(app.welcome_cat_tree, &m);
            algui_tree_expand_all(app.welcome_cat_tree);
            algui_tree_set_selected(app.welcome_cat_tree, 0);
            algui_tree_on_select(app.welcome_cat_tree, [](alg_widget, int32_t id, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) refresh_welcome_tpl_list(*a, id);
            }, &app);
        }
        if (app.welcome_tpl) {
            const float col_w[1] = {0.0f};
            const char* col_t[1] = {"模板"};
            algui::ListView(app.welcome_tpl)
                .columns(col_w, col_t, 1)
                .view_mode(ALG_LIST_VIEW_ICON)
                .tile_size(146.0f, 66.0f)
                .icon_size(20.0f)
                .item_gap(6.0f);
            algui_list_view_on_select(app.welcome_tpl, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (a.welcome_tpl_desc && row >= 0 &&
                    row < static_cast<int32_t>(a.welcome_tpl_visible.size())) {
                    alg_widget_set_text(
                        a.welcome_tpl_desc,
                        welcome_tpl_desc_text(a, kWelcomeTpls[a.welcome_tpl_visible[static_cast<size_t>(row)]]));
                }
            }, &app);
            algui_list_view_on_activate(app.welcome_tpl, [](alg_widget, int32_t, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) welcome_try_create(*a);
            }, &app);
            refresh_welcome_tpl_list(app, 0);
        }
        if (app.welcome_recent_list) {
            alg_list_column wcols[2]{
                {"工程", 168.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"路径", 0.0f,   160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui::ListView(app.welcome_recent_list).column_defs(wcols, 2);
            algui_list_view_on_activate(app.welcome_recent_list, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (row >= 0 && static_cast<size_t>(row) < a.welcome_recent_paths.size()) {
                    const std::string p = a.welcome_recent_paths[static_cast<size_t>(row)];
                    request_open_eproject(a, p, true);
                }
            }, &app);
            refresh_welcome_recent_list(app);
        }
        d_welcome.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "welcome.create") {
                welcome_try_create(app);
            } else if (cmd == "welcome.browse_path") {
                std::string dir = welcome_path_text(app);
#ifdef _WIN32
                if (pick_native_folder(app, "选择工程创建目录", dir) && !dir.empty()) {
                    if (app.welcome_path) alg_widget_set_text(app.welcome_path, dir.c_str());
                    refresh_welcome_path_warn(app);
                }
#else
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "选择工程创建目录", nullptr,
                    [&app](const std::string& picked) {
                        if (picked.empty() || !app.welcome_path) return;
                        alg_widget_set_text(app.welcome_path, picked.c_str());
                        refresh_welcome_path_warn(app);
                    },
                    true, 0, nullptr, nullptr, dir.empty() ? nullptr : dir.c_str());
#endif
            } else if (cmd == "welcome.open") {
                request_open_eproject_dialog(app);
            }
        });
    }
    {
        auto& d_nodoc = mount_ide_decl_panel(app, app.no_doc_panel, kNoDocPanelJson);
        d_nodoc.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "nodoc.open_form") open_doc_by_key(app, "form:0");
            else if (cmd == "nodoc.open_code") open_doc_by_key(app, "code:main");
        });
    }
}

void build_document_workspace(IdeApp& app, bool start_code) {
    // 中央文档宿主容器：在 VS 2026 卡片式 Tabbed MDI（doc_tabs）与空工作区起始页（welcome_panel）间零重建切换
    auto docs_host = algui::column(algui::Ui(app.slot_docs)).gap(0.0f);
    app.docs_host = docs_host.handle();
    auto tab = algui::tab(algui::Ui(app.docs_host), kZeroRect)
                   .variant(ALGUI_TAB_VARIANT_CARD)
                   .overflow(ALGUI_TAB_OVERFLOW_SCROLL)
                   .placement(ALGUI_TAB_TOP)
                   .tab_height(22.0f)
                   .min_width(92.0f)
                   .pad_x(10.0f)
                   .gap(2.0f)
                   .closeable(true, 1)
                   .reorderable(true)
                   .frame_border(1.0f)
                   .anim_ms(0.0f)
                   .palette({32, 32, 32, 255}, {40, 40, 41, 255}, {40, 40, 41, 255},
                            {53, 53, 53, 255}, {168, 168, 168, 255}, {245, 245, 245, 255},
                            {58, 58, 58, 255})
                   .accent({145, 132, 238, 255}, {72, 72, 72, 255});
    alg_widget_set_style_number(tab.handle(), ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(tab.handle()).flex_grow(1.0f);
    app.doc_tabs = tab.handle();
    apply_doc_tab_placement(app);

    auto welcome_host = algui::column(algui::Ui(app.docs_host)).gap(0.0f);
    algui::layout_item(welcome_host.handle()).flex_grow(1.0f);
    app.welcome_panel = welcome_host.handle();
    alg_widget_set_visible(app.welcome_panel, 0);

    auto no_doc_host = algui::column(algui::Ui(app.docs_host)).gap(0.0f);
    algui::layout_item(no_doc_host.handle()).flex_grow(1.0f);
    app.no_doc_panel = no_doc_host.handle();
    alg_widget_set_visible(app.no_doc_panel, 0);

    // 页 0：_启动窗口:1（MDI 顶部导航条 + 原生设计器 + 8 控点）
    app.form_page = tab.add_page("_启动窗口:1", app.icon(CompIcon::FormFile), 0u);
    algui::Column(app.form_page).gap(0.0f);
    DocTabInfo d0{};
    d0.kind = DocTabInfo::Kind::Form;
    d0.key = "form:0";
    d0.title = "_启动窗口:1";
    d0.page = app.form_page;
    d0.form_index = 0;
    auto form_row = algui::row(algui::Ui(app.form_page)).gap(0.0f);
    algui::layout_item(form_row.handle()).flex_grow(1.0f);
    auto form_left = algui::column(algui::Ui(form_row.handle())).gap(0.0f);
    algui::layout_item(form_left.handle()).flex_grow(1.0f);
    mount_doc_nav_bar(app, form_left.handle(), d0);
    app.designer_canvas = alg_widget_create_ex(form_left.handle(), "easycore.designer", &kZeroRect);
    alg_widget_set_clip_children(app.designer_canvas, 1);
    algui::layout_item(app.designer_canvas).flex_grow(1.0f);
    mount_win32_dsl_panel(app, app.form_page, form_row.handle());
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(app.designer_canvas)))
        st->app = &app;
    const alg_rect nh_r{static_cast<float>(app.form_x), static_cast<float>(app.form_y),
                        static_cast<float>(app.form_w), static_cast<float>(app.form_h)};
    app.native_host = alg_native_host_create(app.designer_canvas, &nh_r);

    init_default_fne_and_sdk_metadata(app);

    d0.form_id = app.fne_host.active_form_id();
    d0.canvas = app.designer_canvas;
    app.doc_list.push_back(std::move(d0));

    // 页 1：主代码页（MDI 顶部导航条 + 完整易语言表格式代码编辑器）
#ifdef _WIN32
    static constexpr const char* kInitCodeTabTitle = "窗口程序集_启动窗口";
#else
    static constexpr const char* kInitCodeTabTitle = "程序集1";
#endif
    alg_widget code_page = tab.add_page(kInitCodeTabTitle, app.icon(CompIcon::CodeFile), 0u);
    algui::Column(code_page).gap(0.0f);
    DocTabInfo d1{};
    d1.kind = DocTabInfo::Kind::Code;
    d1.key = "code:main";
    d1.title = kInitCodeTabTitle;
    d1.page = code_page;
    d1.asm_index = 0;
    mount_doc_nav_bar(app, code_page, d1);
    auto ce = algui::code_editor(algui::Ui(code_page), kZeroRect);
    algui::layout_item(ce.handle()).flex_grow(1.0f);
    configure_code_editor(app, ce.handle());
    ce.load_source(kShowcaseAssemblyCode);
    // 设置演示用边栏标记：断点 + 当前执行行 + 书签
    if (algui_code_editor_row_count(ce.handle()) > 16) {
        algui_code_editor_set_row_flags(ce.handle(), 9,  ALGUI_CODE_ROW_BREAKPOINT);
        algui_code_editor_set_row_flags(ce.handle(), 10, ALGUI_CODE_ROW_EXEC);
        algui_code_editor_set_row_flags(ce.handle(), 15, ALGUI_CODE_ROW_BOOKMARK);
    }
    app.code_editor = ce.handle();
    d1.editor = ce.handle();
    app.doc_list.push_back(std::move(d1));

    wire_doc_tabs_events(app, tab);
    build_welcome_and_nodoc_panels(app);

    // 同步顶部快速编译工具条（需要已创建 doc_list 以刷新条件编译预览）并绑定活动文档内嵌导航条
    sync_build_toolbar(app);
    bind_active_locate_bar(app, start_code ? 1 : 0);
}

} // namespace chrome_detail

} // namespace easycore_ide
