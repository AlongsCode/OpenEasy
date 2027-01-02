#include "ide_launcher_internal.hpp"
#include "../../branding/product.h"
#include "ide_core/ide_settings.hpp"
#include "title_icon.h"

#include <fstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace easycore_ide::launcher_detail {

void build_launcher_ui(LauncherCtx& ctx) {
    alg_widget root = alg_window_root(ctx.win);
    auto root_col = algui::column(algui::Ui(root)).fill_parent(true).gap(0.0f);
    ctx.root_col = root_col.handle();

    // ---- 顶栏（68px） ----
    auto hdr = algui::row(algui::Ui(ctx.root_col)).gap(12.0f).padding(16.0f, 24.0f, 10.0f, 24.0f);
    algui::layout_item(hdr.handle()).height(68.0f);
    alg_widget_set_style_string(hdr.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);
    ctx.header_row = hdr.handle();

    auto title_col = algui::column(algui::Ui(ctx.header_row)).gap(2.0f);
    algui::layout_item(title_col.handle()).flex_grow(1.0f).height(46.0f);
    {
        alg_widget t = alg_label_create(title_col.handle(), &kZeroRect, OE_PRODUCT);
        alg_widget_set_font_size(t, 21.0f);
        alg_widget_set_font_weight(t, 700);
        alg_widget_set_text_align(t, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(t).height(26.0f);
        ctx.header_title = t;

        alg_widget s = alg_label_create(title_col.handle(), &kZeroRect, "");
        alg_widget_set_font_size(s, 12.0f);
        alg_widget_set_text_align(s, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(s).height(18.0f);
        ctx.header_sub = s;
    }

    ctx.btn_theme = alg_button_create(ctx.header_row, &kZeroRect, "亮色主题");
    algui::layout_item(ctx.btn_theme).width(84.0f).height(28.0f);
    alg_widget_on_click(ctx.btn_theme, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.light = !c.light;
        if (c.app.light_theme != c.light) {
            toggle_ide_theme(c.app);
        }
        apply_launcher_theme(c);
    }, &ctx);

    // ---- 页面容器宿主（承载 3 页并在切换时平滑横向滑动） ----
    ctx.page_host = alg_container_create(ctx.root_col, &kZeroRect);
    alg_widget_set_clip_children(ctx.page_host, 1);
    algui::layout_item(ctx.page_host).flex_grow(1.0f);

    // ==================== 页 0：开始（VS 2026 Start Page） ====================
    {
        auto p0 = algui::row(algui::Ui(ctx.page_host)).fill_parent(true).gap(28.0f).padding(4.0f, 24.0f, 16.0f, 24.0f);
        ctx.page_start = p0.handle();

        // 左侧：最近打开的工程
        auto left = algui::column(algui::Ui(ctx.page_start)).gap(10.0f);
        algui::layout_item(left.handle()).flex_grow(1.0f);

        alg_widget lbl = alg_label_create(left.handle(), &kZeroRect, "打开最近使用的工程");
        alg_widget_set_font_size(lbl, 14.5f);
        alg_widget_set_font_weight(lbl, 600);
        algui::layout_item(lbl).height(22.0f);

        ctx.recent_search = alg_widget_create_ex(left.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
        alg_widget_set_style_string(ctx.recent_search, "placeholder", "搜索最近使用的工程名称或路径...", ALG_STYLE_ANY_STATE);
        algui::layout_item(ctx.recent_search).height(32.0f);
        algui_edit_box_on_change(ctx.recent_search, [](alg_widget, void* u) {
            rebuild_recent_projects(*static_cast<LauncherCtx*>(u));
        }, &ctx);

        ctx.recent_list = alg_widget_create_ex(left.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.recent_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"最近工程"};
            algui_list_view_set_columns(ctx.recent_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.recent_list, &draw_recent_project_row, &ctx);
            algui_list_view_on_activate(ctx.recent_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_rows.size()) return;
                const auto& item = c.recent_rows[static_cast<size_t>(row)];
                if (item.is_header || item.path.empty()) return;
                c.result.action = LauncherAction::OpenProjectFile;
                c.result.project_path = item.path;
                c.running = false;
            }, &ctx);
        }

        // 右侧：快速开始动作卡片
        auto right = algui::column(algui::Ui(ctx.page_start)).gap(10.0f);
        algui::layout_item(right.handle()).width(310.0f);

        alg_widget rlbl = alg_label_create(right.handle(), &kZeroRect, "开始");
        alg_widget_set_font_size(rlbl, 14.5f);
        alg_widget_set_font_weight(rlbl, 600);
        algui::layout_item(rlbl).height(22.0f);

        auto make_action = [&](const char* title, const char* sub, const char* glyph,
                               const char* key, alg_color accent, void (*cb)(void*)) -> alg_widget {
            alg_widget w = alg_widget_create_ex(right.handle(), kLauncherActionClass, &kZeroRect);
            algui::layout_item(w).height(62.0f);
            if (auto* st = static_cast<LauncherActionState*>(alg_widget_user_data(w))) {
                st->title = title;
                st->subtitle = sub;
                st->glyph = glyph;
                st->shortcut = key;
                st->accent = accent;
                st->light_theme = ctx.light;
                st->on_click = cb;
                st->user = &ctx;
            }
            return w;
        };

        ctx.act_create = make_action(
            "创建新工程", "选择桌面、全平台或安卓/鸿蒙原生模板", "+", "N",
            {122, 108, 240, 255},
            [](void* u) { switch_launcher_page(*static_cast<LauncherCtx*>(u), LauncherPage::Templates, true); });

        ctx.act_open_file = make_action(
            "打开已有工程", "打开本地 .eproj 或经典 .e 工程文件", "↗", "P",
            {58, 152, 242, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                c.result.action = LauncherAction::OpenProjectDialog;
                c.running = false;
            });

        ctx.act_open_dir = make_action(
            "打开工程目录", "选择包含 .eproj 或源码的本地文件夹", "▤", "F",
            {230, 162, 54, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                std::string picked;
                if (pick_native_folder(c.app, "选择易镜工程目录", picked) && !picked.empty()) {
                    // 优先在所选目录中查找 .eproj / .e 文件
                    std::error_code ec;
                    std::string found_proj;
                    for (const auto& entry : fs::directory_iterator(core::utf8_to_fs_path(picked), ec)) {
                        if (!entry.is_regular_file(ec)) continue;
                        const std::string ext = to_lower_ascii(core::fs_path_to_utf8(entry.path().extension()));
                        if (ext == ".eproj" || ext == ".e") {
                            found_proj = core::fs_path_to_utf8(entry.path());
                            if (ext == ".eproj") break;
                        }
                    }
                    if (!found_proj.empty()) {
                        c.result.action = LauncherAction::OpenProjectFile;
                        c.result.project_path = std::move(found_proj);
                    } else {
                        c.result.action = LauncherAction::OpenFolderDialog;
                        c.result.project_dir = std::move(picked);
                    }
                    c.running = false;
                }
            });

        ctx.act_clone = make_action(
            "从 Git 克隆存储库", "输入远端仓库 URL 拉取工程并打开", "⎇", "C",
            {44, 184, 138, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                c.result.action = LauncherAction::CloneGitRepo;
                c.running = false;
            });
    }

    // ==================== 页 1：创建新工程（VS 2026 富卡片页） ====================
    {
        auto p1 = algui::row(algui::Ui(ctx.page_host)).fill_parent(true).gap(22.0f).padding(4.0f, 24.0f, 14.0f, 24.0f);
        ctx.page_templates = p1.handle();

        // 左侧：最近使用的工程模板
        auto left = algui::column(algui::Ui(ctx.page_templates)).gap(10.0f);
        algui::layout_item(left.handle()).width(276.0f);

        alg_widget lbl = alg_label_create(left.handle(), &kZeroRect, "最近使用的工程模板");
        alg_widget_set_font_size(lbl, 14.0f);
        alg_widget_set_font_weight(lbl, 600);
        algui::layout_item(lbl).height(22.0f);

        ctx.recent_tpl_list = alg_widget_create_ex(left.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.recent_tpl_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"最近模板"};
            algui_list_view_set_columns(ctx.recent_tpl_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.recent_tpl_list, &draw_recent_tpl_row, &ctx);
            algui_list_view_on_select(ctx.recent_tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_tpl_indices.size()) return;
                c.selected_tpl = c.recent_tpl_indices[static_cast<size_t>(row)];
                for (int32_t i = 0; i < static_cast<int32_t>(c.filtered_tpls.size()); ++i) {
                    if (c.filtered_tpls[static_cast<size_t>(i)] == c.selected_tpl) {
                        algui_list_view_set_selected(c.tpl_list, i);
                        algui_list_view_scroll_to_row(c.tpl_list, i);
                        break;
                    }
                }
                sync_launcher_chrome(c);
            }, &ctx);
            algui_list_view_on_activate(ctx.recent_tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_tpl_indices.size()) return;
                c.selected_tpl = c.recent_tpl_indices[static_cast<size_t>(row)];
                switch_launcher_page(c, LauncherPage::Configure, true);
            }, &ctx);
        }

        // 右侧：搜索 + 3 筛选下拉 + 富卡片模板列表
        auto right = algui::column(algui::Ui(ctx.page_templates)).gap(10.0f);
        algui::layout_item(right.handle()).flex_grow(1.0f);

        ctx.tpl_search = alg_widget_create_ex(right.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
        alg_widget_set_style_string(ctx.tpl_search, "placeholder",
                                    "搜索模板（如 窗口 / 全平台 / Android / 鸿蒙 / DLL / Easy）...", ALG_STYLE_ANY_STATE);
        algui::layout_item(ctx.tpl_search).height(32.0f);
        algui_edit_box_on_change(ctx.tpl_search, [](alg_widget, void* u) {
            rebuild_filtered_templates(*static_cast<LauncherCtx*>(u));
        }, &ctx);

        auto filter_row = algui::row(algui::Ui(right.handle())).gap(8.0f);
        algui::layout_item(filter_row.handle()).height(30.0f);

        ctx.platform_items = {"所有平台", "Windows", "Linux", "全平台", "Android", "鸿蒙"};
        ctx.category_items = {"所有项目类型", "桌面窗口", "控制台", "动态链接库", "易语言模块", "移动原生"};
        ctx.status_items   = {"全部状态", "稳定版", "实验性"};

        auto make_combo = [&](std::vector<std::string>& items) -> alg_widget {
            alg_widget cb = alg_widget_create_ex(filter_row.handle(), ALGUI_CLASS_COMBO_BOX, &kZeroRect);
            algui::layout_item(cb).flex_grow(1.0f).height(30.0f);
            alg_item_model m{};
            m.struct_size = sizeof(m);
            m.user = &items;
            m.row_count = [](void* u) -> int32_t {
                return static_cast<int32_t>(static_cast<const std::vector<std::string>*>(u)->size());
            };
            m.cell_text = [](void* u, int32_t r, int32_t, char* buf, int32_t cap) -> int32_t {
                const auto& v = *static_cast<const std::vector<std::string>*>(u);
                if (r < 0 || static_cast<size_t>(r) >= v.size() || !buf || cap <= 0) return 0;
                const std::string& s = v[static_cast<size_t>(r)];
                const int32_t n = std::min<int32_t>(static_cast<int32_t>(s.size()), cap - 1);
                if (n > 0) std::memcpy(buf, s.data(), static_cast<size_t>(n));
                buf[n] = '\0';
                return n;
            };
            algui_combo_box_set_model(cb, &m);
            algui_combo_box_set_selected(cb, 0);
            algui_combo_box_on_change(cb, [](alg_widget, int32_t, void* u) {
                rebuild_filtered_templates(*static_cast<LauncherCtx*>(u));
            }, &ctx);
            return cb;
        };

        ctx.cb_platform = make_combo(ctx.platform_items);
        ctx.cb_category = make_combo(ctx.category_items);
        ctx.cb_status   = make_combo(ctx.status_items);

        ctx.tpl_list = alg_widget_create_ex(right.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.tpl_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"模板"};
            algui_list_view_set_columns(ctx.tpl_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.tpl_list, &draw_template_card_row, &ctx);
            algui_list_view_on_select(ctx.tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.filtered_tpls.size()) return;
                c.selected_tpl = c.filtered_tpls[static_cast<size_t>(row)];
                sync_launcher_chrome(c);
            }, &ctx);
            algui_list_view_on_activate(ctx.tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.filtered_tpls.size()) return;
                c.selected_tpl = c.filtered_tpls[static_cast<size_t>(row)];
                switch_launcher_page(c, LauncherPage::Configure, true);
            }, &ctx);
        }
    }

    // ==================== 页 2：配置新工程 ====================
    {
        auto p2 = algui::column(algui::Ui(ctx.page_host)).fill_parent(true).gap(16.0f).padding(8.0f, 32.0f, 20.0f, 32.0f);
        ctx.page_configure = p2.handle();

        // 已选模板摘要横幅
        ctx.cfg_banner = alg_widget_create_ex(ctx.page_configure, kLauncherBannerClass, &kZeroRect);
        algui::layout_item(ctx.cfg_banner).height(106.0f);
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->app = &ctx.app;
            bs->template_index = ctx.selected_tpl;
            bs->light_theme = ctx.light;
        }

        // 工程名称
        auto name_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(name_col.handle()).height(60.0f);
        {
            alg_widget l = alg_label_create(name_col.handle(), &kZeroRect, "工程名称");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            ctx.cfg_name = alg_widget_create_ex(name_col.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_text(ctx.cfg_name, "新建程序");
            algui::layout_item(ctx.cfg_name).height(34.0f);
            algui_edit_box_on_change(ctx.cfg_name, [](alg_widget, void* u) {
                refresh_configure_page(*static_cast<LauncherCtx*>(u));
            }, &ctx);
        }

        // 存放位置
        auto dir_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(dir_col.handle()).height(60.0f);
        {
            alg_widget l = alg_label_create(dir_col.handle(), &kZeroRect, "创建位置（可选）");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            auto drow = algui::row(algui::Ui(dir_col.handle())).gap(8.0f);
            algui::layout_item(drow.handle()).height(34.0f);

            ctx.cfg_dir = alg_widget_create_ex(drow.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_style_string(ctx.cfg_dir, "placeholder",
                                        "留空建内存临时工程，或选择/输入本地空目录，例如 D:\\Projects\\MyApp",
                                        ALG_STYLE_ANY_STATE);
            algui::layout_item(ctx.cfg_dir).flex_grow(1.0f).height(34.0f);
            algui_edit_box_on_change(ctx.cfg_dir, [](alg_widget, void* u) {
                refresh_configure_page(*static_cast<LauncherCtx*>(u));
            }, &ctx);

            ctx.cfg_browse = alg_button_create(drow.handle(), &kZeroRect, "浏览...");
            algui::layout_item(ctx.cfg_browse).width(84.0f).height(34.0f);
            alg_widget_on_click(ctx.cfg_browse, [](alg_widget, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                std::string picked = c.cfg_dir && alg_widget_get_text(c.cfg_dir)
                                         ? std::string(alg_widget_get_text(c.cfg_dir))
                                         : std::string();
                if (pick_native_folder(c.app, "选择工程创建目录", picked) && !picked.empty()) {
                    alg_widget_set_text(c.cfg_dir, picked.c_str());
                    refresh_configure_page(c);
                }
            }, &ctx);
        }

        // 实时目标预览
        ctx.cfg_preview = alg_label_create(ctx.page_configure, &kZeroRect, "");
        alg_widget_set_font_size(ctx.cfg_preview, 12.0f);
        algui::layout_item(ctx.cfg_preview).height(20.0f);

        // 移动原生专属：应用包名（仅选择 Android / HarmonyOS 模板时显现）
        auto pkg_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(pkg_col.handle()).height(60.0f);
        ctx.cfg_pkg_row = pkg_col.handle();
        {
            alg_widget l = alg_label_create(pkg_col.handle(), &kZeroRect, "应用包名（Android applicationId / 鸿蒙 bundleName）");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            ctx.cfg_pkg = alg_widget_create_ex(pkg_col.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_text(ctx.cfg_pkg, "com.openeasy.demo");
            algui::layout_item(ctx.cfg_pkg).height(34.0f);
        }

        ctx.cfg_warn = alg_label_create(ctx.page_configure, &kZeroRect, "");
        alg_widget_set_font_size(ctx.cfg_warn, 12.0f);
        algui::layout_item(ctx.cfg_warn).height(18.0f);
    }

    // ---- 底部动作栏（56px） ----
    auto ftr = algui::row(algui::Ui(ctx.root_col)).gap(10.0f).padding(10.0f, 24.0f, 10.0f, 24.0f);
    algui::layout_item(ftr.handle()).height(56.0f);
    alg_widget_set_style_string(ftr.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);
    ctx.footer_row = ftr.handle();

    ctx.footer_hint = alg_label_create(ctx.footer_row, &kZeroRect, "");
    alg_widget_set_font_size(ctx.footer_hint, 12.0f);
    alg_widget_set_text_align(ctx.footer_hint, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    algui::layout_item(ctx.footer_hint).flex_grow(1.0f).height(24.0f);

    ctx.btn_continue = alg_button_create(ctx.footer_row, &kZeroRect, "继续但无代码 →");
    algui::layout_item(ctx.btn_continue).width(136.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_continue, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.result.action = LauncherAction::ContinueWithoutCode;
        c.running = false;
    }, &ctx);

    ctx.btn_back = alg_button_create(ctx.footer_row, &kZeroRect, "上一步");
    algui::layout_item(ctx.btn_back).width(96.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_back, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (c.page == LauncherPage::Configure) switch_launcher_page(c, LauncherPage::Templates, true);
        else if (c.page == LauncherPage::Templates && c.has_start_page) switch_launcher_page(c, LauncherPage::Start, true);
    }, &ctx);

    ctx.btn_next = alg_button_create(ctx.footer_row, &kZeroRect, "下一步");
    algui::layout_item(ctx.btn_next).width(106.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_next, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (!c.filtered_tpls.empty()) switch_launcher_page(c, LauncherPage::Configure, true);
    }, &ctx);

    ctx.btn_create = alg_button_create(ctx.footer_row, &kZeroRect, "创建");
    algui::layout_item(ctx.btn_create).width(106.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_create, [](alg_widget, void* u) {
        finish_create_project(*static_cast<LauncherCtx*>(u));
    }, &ctx);

    rebuild_recent_projects(ctx);
    rebuild_recent_templates(ctx);
    rebuild_filtered_templates(ctx);
    apply_launcher_theme(ctx);
    switch_launcher_page(ctx, ctx.page, false);

    alg_window_on_resize(ctx.win, [](alg_window, float, float, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (!c.anim_active) layout_launcher_pages(c, 0.0f);
    }, &ctx);
}

} // namespace easycore_ide::launcher_detail

namespace easycore_ide {

using namespace launcher_detail;

LauncherResult run_ide_launcher(IdeApp& app, LauncherPage initial_page, alg_window owner_win) {
    LauncherResult out{};
    if (!app.engine) return out;
    ensure_launcher_classes_registered(app.engine);

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.width = 1000;
    wd.height = 640;
    wd.title_utf8 = (initial_page == LauncherPage::Start) ? (OE_PRODUCT " - 开始") : (OE_PRODUCT " - 创建新工程");
    wd.flags = ALG_WINDOW_RESIZABLE | (owner_win ? ALG_WINDOW_MODAL : 0u);
    alg_window win = alg_window_create(app.engine, &wd);
    if (!win) return out;

    LauncherCtx ctx(app);
    ctx.win = win;
    ctx.owner_win = owner_win;
    ctx.has_start_page = (initial_page == LauncherPage::Start);
    ctx.page = initial_page;
    ctx.logo_img = alg_image_load_memory(app.engine, kTitleIcon, sizeof(kTitleIcon));
    if (!app.general_settings.recent_templates.empty()) {
        const int32_t first_idx = find_template_index_by_key(app.general_settings.recent_templates.front());
        if (first_idx >= 0) ctx.selected_tpl = first_idx;
    }

    build_launcher_ui(ctx);

#ifdef _WIN32
    center_win32_window(win, owner_win);
    set_win32_window_alpha(win, 0);
#endif

    alg_window_on_close_request(win, [](alg_window, void* u) -> int32_t {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.result.action = LauncherAction::Closed;
        c.running = false;
        return 0;
    }, &ctx);

    // 淡入 + 页面横向滑入 60fps 定时器
    struct LauncherFade {
        LauncherCtx* ctx = nullptr;
        float        fade_ms = 0.0f;
        bool         fade_done = false;
    } fade{&ctx, 0.0f, false};

    ctx.anim_timer = alg_timer_start(app.engine, 16, 16, [](alg_engine, alg_timer, void* u) {
        auto& f = *static_cast<LauncherFade*>(u);
        auto& c = *f.ctx;
        if (!f.fade_done) {
            f.fade_ms += 16.0f;
            const float p = ease_out_cubic(f.fade_ms / 160.0f);
#ifdef _WIN32
            set_win32_window_alpha(c.win, static_cast<uint8_t>(std::lround(p * 255.0f)));
#endif
            if (f.fade_ms >= 160.0f) {
                f.fade_done = true;
#ifdef _WIN32
                set_win32_window_alpha(c.win, 255);
#endif
            }
        }
        if (c.anim_active) {
            c.anim_elapsed_ms += 16.0f;
            const float p = ease_out_cubic(c.anim_elapsed_ms / LauncherCtx::kAnimDurationMs);
            const float offset = (1.0f - p) * static_cast<float>(c.anim_dir) * 56.0f;
            layout_launcher_pages(c, offset);
            alg_widget_invalidate(c.page_host);
            if (c.anim_elapsed_ms >= LauncherCtx::kAnimDurationMs) {
                c.anim_active = false;
                layout_launcher_pages(c, 0.0f);
                alg_widget_invalidate(c.page_host);
            }
        }
    }, &fade);

    alg_window_show(win);
    layout_launcher_pages(ctx, 0.0f);

    (void)alg_engine_run_modal(app.engine, [](void* u) -> int32_t {
        return static_cast<LauncherCtx*>(u)->running ? 1 : 0;
    }, &ctx);

    if (ctx.anim_timer) alg_timer_cancel(app.engine, ctx.anim_timer);
    alg_window_destroy(win);
    if (ctx.logo_img) alg_image_destroy(ctx.logo_img);
    return ctx.result;
}

bool render_ide_launcher_previews(IdeApp& app, const std::string& out_dir_utf8) {
    if (!app.engine || out_dir_utf8.empty()) return false;
    ensure_launcher_classes_registered(app.engine);

    std::error_code ec;
    fs::create_directories(core::utf8_to_fs_path(out_dir_utf8), ec);
    bool all_ok = true;

    // 1) 渲染暗色 & 亮色启动闪屏（定格在 76% 缓动展开高光态）
    for (bool light : {false, true}) {
        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.width = 600;
        wd.height = 340;
        wd.title_utf8 = OE_PRODUCT;
        wd.flags = ALG_WINDOW_FRAMELESS | ALG_WINDOW_FIXED_SIZE;
        alg_window sw = alg_window_create(app.engine, &wd);
        if (!sw) { all_ok = false; continue; }
        alg_image logo = alg_image_load_memory(app.engine, kTitleIcon, sizeof(kTitleIcon));
        const alg_rect full{0.0f, 0.0f, 600.0f, 340.0f};
        alg_widget cw = alg_widget_create_ex(alg_window_root(sw), kSplashCanvasClass, &full);
        if (auto* st = static_cast<SplashCanvasState*>(alg_widget_user_data(cw))) {
            st->progress = 0.78f;
            st->light_theme = light;
            st->logo_img = logo;
            st->status_utf8 = "正在加载支持库与移动原生运行时...";
        }
        const std::string p = out_dir_utf8 + (light ? "/launcher_01_splash_light.png" : "/launcher_01_splash_dark.png");
        if (!alg_window_render_to_png(sw, p.c_str(), 600, 340)) all_ok = false;
        alg_window_destroy(sw);
        if (logo) alg_image_destroy(logo);
    }

    // 2) 渲染启动向导 3 个核心页面（暗色全套 + 亮色模板页）
    {
        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.width = 1000;
        wd.height = 640;
        wd.title_utf8 = OE_PRODUCT " - 开始";
        wd.flags = ALG_WINDOW_RESIZABLE;
        alg_window lw = alg_window_create(app.engine, &wd);
        if (!lw) return false;

        LauncherCtx ctx(app);
        ctx.win = lw;
        ctx.light = false;
        ctx.has_start_page = true;
        ctx.page = LauncherPage::Start;
        ctx.selected_tpl = find_template_index_by_kind(core::ProjectTemplateKind::AndroidNativeApp);
        build_launcher_ui(ctx);

        auto dump_page = [&](LauncherPage pg, bool light, const char* fname) {
            ctx.light = light;
            apply_launcher_theme(ctx);
            switch_launcher_page(ctx, pg, false);
            (void)alg_window_render_to_png(lw, nullptr, 1000, 640);
            layout_launcher_pages(ctx, 0.0f);
            (void)alg_window_render_to_png(lw, nullptr, 1000, 640);
            const std::string p = out_dir_utf8 + "/" + fname;
            if (!alg_window_render_to_png(lw, p.c_str(), 1000, 640)) all_ok = false;
        };

        dump_page(LauncherPage::Start,     false, "launcher_02_start_dark.png");
        dump_page(LauncherPage::Start,     true,  "launcher_02_start_light.png");
        dump_page(LauncherPage::Templates, false, "launcher_03_templates_dark.png");
        dump_page(LauncherPage::Configure, false, "launcher_04_configure_dark.png");
        dump_page(LauncherPage::Templates, true,  "launcher_05_templates_light.png");

        alg_window_destroy(lw);
    }
    return all_ok;
}

void apply_launcher_mobile_package_override(const std::string& eproj_path_utf8,
                                            const std::string& mobile_package) {
    if (eproj_path_utf8.empty() || mobile_package.empty() || mobile_package == "com.openeasy.demo") return;
    const fs::path p = core::utf8_to_fs_path(eproj_path_utf8);
    std::ifstream in(p, std::ios::binary);
    if (!in) return;
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string needle = "com.openeasy.demo";
    const size_t pos = content.find(needle);
    if (pos == std::string::npos) return;
    content.replace(pos, needle.size(), mobile_package);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (out) out.write(content.data(), static_cast<std::streamsize>(content.size()));
}


} // namespace easycore_ide
