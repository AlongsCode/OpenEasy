#include "ide_selftest_internal.hpp"

#include "ide_core/ide_git_service.hpp"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_hint_table.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace easycore_ide {

int verify_e_directory(alg_widget editor, const char* dir_utf8) {
    namespace fs = std::filesystem;
    const fs::path root = core::utf8_to_fs_path(dir_utf8);
    if (!fs::exists(root)) return 1;
    int total = 0, parsed_ok = 0, editor_fail = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".e") continue;
        ++total;
        core::IdeProjectDoc doc;
        std::string err;
        if (!core::load_project_from_file(core::fs_path_to_utf8(entry.path()), "", doc, err)) continue;
        ++parsed_ok;
        auto check_page = [&](const std::string& src) {
            int32_t err_line = 0;
            if (!algui_code_editor_load_source(editor, src.c_str(), &err_line)) ++editor_fail;
        };
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i)
            check_page(ec::core::format_assembly_source(doc.raw, i));
        if (!doc.raw.program.globals.empty()) check_page(ec::core::format_globals_source(doc.raw));
        if (!doc.raw.program.dataTypes.empty()) check_page(ec::core::format_datatypes_source(doc.raw));
        if (!doc.raw.program.dllCommands.empty()) check_page(ec::core::format_dll_commands_source(doc.raw));
        if (!doc.raw.resource.constants.empty())
            check_page(ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant));
    }
    std::printf("[verify-e] total=%d parsed_ok=%d editor_fail=%d\n", total, parsed_ok, editor_fail);
    return (total > 0 && parsed_ok == total && editor_fail == 0) ? 0 : 1;
}

int capture_feature_showcase_frames(IdeApp& app, const char* out_dir_utf8) {
    namespace fs = std::filesystem;
    if (!out_dir_utf8 || !out_dir_utf8[0] || !app.window) return 1;
    std::error_code ec;
    const fs::path out_dir = core::utf8_to_fs_path(out_dir_utf8);
    fs::create_directories(out_dir, ec);

    auto shot = [&](const char* name) {
        for (int i = 0; i < 3; ++i) alg_window_inject_tick(app.window, 16.0f);
        const std::string p = core::fs_path_to_utf8(out_dir / name);
        (void)alg_window_render_to_png(app.window, p.c_str(), 0, 0);
    };

#ifdef _WIN32
    if (app.fne_host.core_loaded() &&
        app.fne_host.find_scanned_index("win32") != static_cast<size_t>(-1)) {
        (void)apply_support_library_selection(
            app, {app.fne_host.core_stem(), "win32"}, false, false, nullptr, false);
        attach_native_form(app);
    }
#endif
    create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "OpenEasy_Demo");
    app.light_theme = false;
    apply_ide_theme(app);
    apply_hint_view_mode(app, true, false);

    // ---- 1) Easy 现代语法代码页 + 拼音智能提示 + 符号自动重命名同步 + 日夜主题 ----
    const char* easy_src =
        ".版本 2\n"
        ".程序集 订单服务\n"
        "    .属性 路由前缀, /api/v1\n\n"
        ".子程序 查询订单, JSON, 公开, 异步拉取订单明细\n"
        "    .属性 异步, 真\n"
        "    .属性 可错误, 真\n"
        ".参数 uid, 整数型\n"
        "    .属性 路径参数, id\n"
        "如果真 (uid ≤ 0)\n"
        "    返回错误 (“无效的用户编号”, 400)\n"
        "如果真结束\n"
        "异步延时 (30)\n"
        "返回 ({ \"uid\": uid, \"status\": \"ok\" })\n\n"
        ".子程序 后台写审计\n"
        "    .属性 异步, 真\n"
        ".参数 uid, 整数型\n"
        "异步延时 (10)\n\n"
        ".子程序 获取用户看板, JSON, 公开, 结构化并发聚合看板\n"
        "    .属性 异步, 真\n"
        "    .属性 可错误, 真\n"
        ".参数 uid, 整数型\n"
        ".局部变量 订单, JSON\n"
        ".局部变量 日志, 文本型\n"
        ".尝试\n"
        "    .并发 (3000)\n"
        "        订单 ＝ 查询订单 (uid)\n"
        "    .并发结束\n"
        "    异步 后台写审计 (uid)\n"
        "    日志 += “订单看板已就绪”\n"
        ".出错 (错误)\n"
        "    标准错误行 (错误.到文本 ())\n"
        ".尝试结束\n"
        "返回 (订单)\n";
    if (alg_widget ce = open_or_focus_code_tab(app, "code:easy_demo", "订单服务", CompIcon::CodeFile, easy_src, -1)) {
        if (app.dock && app.slot_prog) algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
        if (app.dock && app.slot_hint) algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
        show_ide_hint(app, "Easy 现代语法：@异步 无栈协程 · .并发 (3000) 结构化并发 · @可错误 / .尝试 .出错 · 原生 JSON 字面量 · 通用属性系统 (.属性)", false, true);
        shot("easy_01_code.png");

        // 在“日志 +=”下方演示拼音智能提示（yb -> 异步 / 异步延时）
        int32_t log_row = -1;
        int32_t sub_row = -1;
        const int32_t rc = algui_code_editor_row_count(ce);
        for (int32_t r = 0; r < rc; ++r) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            const char* ct = algui_code_editor_cell_text(ce, r, 0);
            if (dk == ALGUI_CODE_DECL_SUB && ct && std::strcmp(ct, "查询订单") == 0) sub_row = r;
            if (ct && std::strstr(ct, "日志 +=") != nullptr) log_row = r;
        }
        if (log_row >= 0) {
            algui_code_editor_focus_cell(ce, log_row, 0, 1);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            alg_window_inject_text(app.window, "yb");
            shot("easy_02_intellisense.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_DOWN, 0, 0, 0);
            shot("easy_03_intellisense_sel.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        }
        // 自动同作用域符号重命名同步：查询订单 -> 拉取订单明细
        if (sub_row >= 0) {
            algui_code_editor_focus_cell(ce, sub_row, 0, 1);
            algui_code_editor_set_active_text(ce, "拉取订单明细");
            shot("easy_04_rename_edit.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
            shot("easy_05_rename_synced.png");
        }
        // 亮色主题对照
        app.light_theme = true;
        apply_ide_theme(app);
        shot("easy_06_light.png");
        app.light_theme = false;
        apply_ide_theme(app);
    }

    // ---- 2) 内置 Git 面板（真实本地仓库状态）+ 原生并排 / 行内 Diff 对比器 ----
    const fs::path demo_repo = out_dir / "_demo_git_repo";
    {
        fs::remove_all(demo_repo, ec);
        fs::create_directories(demo_repo / "src", ec);
        const std::string left_code =
            ".版本 2\n"
            ".程序集 订单服务\n\n"
            ".子程序 查询订单, 文本型, 公开\n"
            ".参数 uid, 整数型\n"
            "延时 (500)\n"
            "返回 (“旧同步实现”)\n\n"
            ".子程序 获取用户看板, 文本型, 公开\n"
            ".参数 uid, 整数型\n"
            ".局部变量 订单, 文本型\n"
            "订单 ＝ 查询订单 (uid)\n"
            "返回 (订单)\n";
        const std::string right_code =
            ".版本 2\n"
            ".程序集 订单服务\n"
            "    .属性 路由前缀, /api/v1\n\n"
            ".子程序 拉取订单明细, JSON, 公开\n"
            "    .属性 异步, 真\n"
            "    .属性 可错误, 真\n"
            ".参数 uid, 整数型\n"
            "    .属性 路径参数, id\n"
            "如果真 (uid ≤ 0)\n"
            "    返回错误 (“无效的用户编号”, 400)\n"
            "如果真结束\n"
            "异步延时 (30)\n"
            "返回 ({ \"uid\": uid, \"status\": \"ok\" })\n\n"
            ".子程序 获取用户看板, JSON, 公开\n"
            "    .属性 异步, 真\n"
            "    .属性 可错误, 真\n"
            ".参数 uid, 整数型\n"
            ".局部变量 订单, JSON\n"
            ".尝试\n"
            "    .并发 (3000)\n"
            "        订单 ＝ 拉取订单明细 (uid)\n"
            "    .并发结束\n"
            "    异步 后台写审计 (uid)\n"
            ".出错 (错误)\n"
            "    标准错误行 (错误.到文本 ())\n"
            ".尝试结束\n"
            "返回 (订单)\n";
        auto write_text = [](const fs::path& p, const std::string& s) {
            std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
            ofs.write(s.data(), static_cast<std::streamsize>(s.size()));
        };
        write_text(demo_repo / "OpenEasy_Demo.eproj", "{\"schema\":1,\"name\":\"OpenEasy_Demo\",\"target\":\"WinForm\"}\n");
        write_text(demo_repo / "src" / core::utf8_to_fs_path("订单服务.ez"), left_code);
        write_text(demo_repo / "src" / core::utf8_to_fs_path("主窗口.ui.ez"), "@后端: win32\n窗口 _启动窗口 {\n    标题: \"OpenEasy_Demo\"\n}\n");
        const std::string repo_utf8 = core::fs_path_to_utf8(demo_repo);
        (void)core::git_init_repo(repo_utf8, true, "main");
        (void)core::git_set_identity(repo_utf8, false, "OpenEasy", "dev@openeasy.local");
        (void)core::git_stage_all(repo_utf8);
        (void)core::git_commit(repo_utf8, "初始化 Easy 订单服务工程");
        (void)core::git_set_remote(repo_utf8, "origin", "https://gitee.com/AlongsCode/OpenEasy-Demo.git");
        (void)core::git_set_remote(repo_utf8, "github", "https://github.com/AlongsCode/OpenEasy-Demo.git");
        write_text(demo_repo / "src" / core::utf8_to_fs_path("订单服务.ez"), right_code);
        write_text(demo_repo / "src" / core::utf8_to_fs_path("用户类型.type.ez"),
                   ".版本 2\n.数据类型 用户, 公开\n    .成员 姓名, 文本型\n        .属性 JSON名, user_name\n");

        const std::string saved_proj_path = app.project_doc.path_utf8;
        const auto saved_proj_fmt = app.project_doc.project_format;
        app.project_doc.path_utf8 = core::fs_path_to_utf8(demo_repo / "OpenEasy_Demo.eproj");
        app.project_doc.project_format = core::ProjectFormat::EzDir;

        if (app.dock && git_panel_slot(app)) {
            show_git_panel(app);
            refresh_git_panel_status(app, true);
            for (int i = 0; i < 40; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                alg_engine_pump(app.engine, nullptr);
                alg_window_inject_tick(app.window, 16.0f);
            }
            shot("git_01_panel.png");
        }
        if (app.doc_tabs) {
            DiffTabRequest dreq;
            dreq.key = "diff:showcase:order";
            dreq.tab_title = "差异对比 · 订单服务.ez";
            dreq.left_label = "HEAD (main) · src/订单服务.ez";
            dreq.right_label = "工作区 (未暂存) · src/订单服务.ez";
            dreq.left_text = left_code;
            dreq.right_text = right_code;
            dreq.side_by_side = true;
            dreq.on_apply_right_text = [](const std::string&) { return true; };
            dreq.on_revert_whole_file = []() {};
            open_or_update_diff_tab(app, dreq);
            shot("git_02_diff_sbs.png");

            dreq.side_by_side = false;
            open_or_update_diff_tab(app, dreq);
            shot("git_03_diff_inline.png");

            dreq.side_by_side = true;
            open_or_update_diff_tab(app, dreq);
            app.light_theme = true;
            apply_ide_theme(app);
            shot("git_04_diff_light.png");

            const int32_t diff_idx = algui_tab_selected(app.doc_tabs);
            (void)close_doc_tab_at(app, diff_idx);
            app.light_theme = false;
            apply_ide_theme(app);
        }
        app.project_doc.path_utf8 = saved_proj_path;
        app.project_doc.project_format = saved_proj_fmt;
        fs::remove_all(demo_repo, ec);
    }

    // ---- 3) 窗体设计器右键「A.查看数据类型定义」→ 支持库树定位展开 + 底部表格提示 + .ui.ez 实时同步 ----
#ifdef _WIN32
    if (app.dock && app.slot_lib && app.slot_prog && app.designer_canvas) {
        select_doc_tab(app, 0);
        sync_win32_dsl_panel(app, true);
        algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
        algui_tree_collapse_all(app.lib_tree);
        shot("loc_01_designer.png");

        const alg_rect db = alg_widget_get_bounds(app.designer_canvas);
        alg_window_inject_right_click(app.window, db.x + db.w * 0.42f, db.y + db.h * 0.38f);
        shot("loc_02_rclick_menu.png");
        if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());

        (void)locate_data_type_in_lib_tree(app, 0u, "窗口");
        shot("loc_03_located_form.png");

        (void)locate_data_type_in_lib_tree(app, 0u, "按钮");
        shot("loc_04_located_button.png");
    }
#endif

    app.project_doc.dirty = false;
    clear_all_doc_tabs_unsaved(app);
    close_current_project_cmd(app);
    std::printf("[capture-feature-frames] DONE -> %s\n", out_dir_utf8);
    return 0;
}

int verify_diag_projects(IdeApp& app, const std::string& paths) {
    app.suppress_mru_persist = false;
    auto pump = [&](int ms) {
        const int step = 25;
        for (int t = 0; t < ms; t += step) {
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            alg_engine_pump(app.engine, nullptr);
            alg_window_inject_tick(app.window, 16.0f);
        }
    };
    const std::vector<std::string> preferred_targets = {
        "窗口程序集_启动窗口", "窗口程序集_窗口_图标提取", "电脑配置", "窗口程序集_窗口6"
    };
    int failures = 0, tested_err = 0, tested_warn = 0, tested_jump = 0, token_ok = 0, token_bad = 0;
    size_t start = 0;
    std::vector<std::string> proj_paths;
    while (start <= paths.size()) {
        size_t bar = paths.find('|', start);
        if (bar == std::string::npos) bar = paths.size();
        if (bar > start) proj_paths.push_back(paths.substr(start, bar - start));
        start = bar + 1;
    }
    for (const auto& proj : proj_paths) {
        request_open_eproject(app, proj, false);
        for (int i = 0; i < 600 && !(app.project_doc.loaded && app.doc_tabs); ++i) pump(25);
        if (!app.project_doc.loaded) {
            ++failures;
            continue;
        }
        const auto& asms = app.project_doc.raw.program.assemblies;
        bool has_preferred = false;
        for (const auto& a : asms) {
            if (std::find(preferred_targets.begin(), preferred_targets.end(), a.name) != preferred_targets.end()) {
                has_preferred = true;
                break;
            }
        }
        for (size_t ai = 0; ai < asms.size(); ++ai) {
            const std::string aname = asms[ai].name;
            if (has_preferred &&
                std::find(preferred_targets.begin(), preferred_targets.end(), aname) == preferred_targets.end()) {
                continue;
            }
            const std::string key = (ai == 0) ? "code:main" : ("code:asm:" + std::to_string(ai));
            open_doc_by_key(app, key, static_cast<int32_t>(ai));
            pump(300);
            const DocTabInfo* tab = nullptr;
            for (const auto& dt : app.doc_list) {
                if (dt.kind == DocTabInfo::Kind::Code && dt.editor && dt.title == aname) { tab = &dt; break; }
            }
            if (!tab) {
                for (const auto& dt : app.doc_list) {
                    if (dt.kind == DocTabInfo::Kind::Code && dt.editor && dt.asm_index == static_cast<int32_t>(ai)) {
                        tab = &dt;
                        break;
                    }
                }
            }
            if (!tab) { ++failures; continue; }
            const std::string title = tab->title;
            refresh_code_tab_compile_diagnostics(app, *tab);
            bool got = false;
            const int wait_ticks = 500;
            for (int i = 0; i < wait_ticks; ++i) {
                pump(100);
                for (const auto& d : app.build_diagnostics) {
                    if (d.file == title && d.kind == 0) { got = true; break; }
                }
                if (got) break;
            }
            if (got) pump(300);
            else {
                for (const auto& d : app.build_diagnostics) if (d.file == title) got = true;
            }
            rebuild_error_list(app);
            int cnt_tab_e = 0, cnt_tab_w = 0, cnt_tab_jump = 0, cnt_tab_bad = 0;
            const int32_t rows = algui_list_view_row_count(app.err_list);
            for (int32_t r = 0; r < rows; ++r) {
                if (static_cast<size_t>(r) >= app.visible_diag_indices.size()) break;
                const size_t di = app.visible_diag_indices[static_cast<size_t>(r)];
                if (di >= app.build_diagnostics.size()) continue;
                const auto& d = app.build_diagnostics[di];
                if (d.file != title) continue;
                if (d.kind == 0) ++cnt_tab_e;
                else if (d.kind == 1) ++cnt_tab_w;
                const bool jumped = jump_to_error_diag(app, static_cast<size_t>(r), true);
                ++tested_jump;
                const int32_t sel = algui_tab_selected(app.doc_tabs);
                bool pos_ok = false;
                std::string cell;
                if (jumped && sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
                    const auto& cur = app.doc_list[static_cast<size_t>(sel)];
                    if (cur.title == title && cur.editor) {
                        int32_t rr = -1, cc = -1;
                        algui_code_editor_active_cell(cur.editor, &rr, &cc);
                        const int32_t dl = error_diag_display_line(app, d);
                        pos_ok = (dl > 0 && rr == dl - 1);
                        if (const char* t = algui_code_editor_cell_text(cur.editor, rr, 0)) cell = t;
                        if (pos_ok) ++cnt_tab_jump;
                    }
                }
                if (!pos_ok) {
                    ++cnt_tab_bad;
                }
                bool any_tok = false, tok_hit = false;
                for (size_t qp = d.message.find("\xE2\x80\x9C"); qp != std::string::npos;
                     qp = d.message.find("\xE2\x80\x9C", qp + 3)) {
                    const size_t qe = d.message.find("\xE2\x80\x9D", qp + 3);
                    if (qe == std::string::npos || qe <= qp + 3) break;
                    const std::string tok = d.message.substr(qp + 3, qe - qp - 3);
                    if (tok.find("窗口程序集") == 0 || tok == "标题") continue;
                    any_tok = true;
                    if (!cell.empty() && cell.find(tok) != std::string::npos) { tok_hit = true; break; }
                }
                if (any_tok) {
                    if (tok_hit) ++token_ok;
                    else ++token_bad;
                }
            }
            (void)cnt_tab_jump;
            tested_err += cnt_tab_e;
            tested_warn += cnt_tab_w;
            failures += cnt_tab_bad;
        }
    }
    (void)tested_err;
    (void)tested_warn;
    (void)token_ok;
    (void)token_bad;
    return failures == 0 && tested_jump > 0 ? 0 : 1;
}

} // namespace easycore_ide
