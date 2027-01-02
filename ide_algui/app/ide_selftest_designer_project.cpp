#include <algui/algui_desktop.h>
#include "debug/debug_subsystem.hpp"
#include "ide_selftest_common.hpp"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"

namespace easycore_ide::selftest_detail {

void run_selftest_designer_and_project(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;
    namespace fs = std::filesystem;
    std::error_code ec;

    // 未信任支持库 SHA-256 确认弹窗与官方清单/用户授信判据 + 左侧支持库树实载展示与 `#换行符` 提示联动
    {
        std::vector<core::UntrustedLibCandidate> sample_untrusted;
        sample_untrusted.push_back(core::UntrustedLibCandidate{
            "third", "third.fne", "第三方库", "C:\\demo\\third.fne",
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee", true, core::LibTrustStatus::UntrustedUnknown});
        sample_untrusted.push_back(core::UntrustedLibCandidate{
            "spec", "spec.fne", "特殊功能支持库", "C:\\bin\\libs\\spec\\native\\win32\\spec.fne",
            "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210",
            "", false, core::LibTrustStatus::UntrustedModified});
        auto ts = open_lib_trust_confirm_dialog(
            app.engine, app.window, "安全信任确认 — 单元测试", sample_untrusted, true, nullptr, false);
        const bool ts_ok = ts != 0 && ts->win != 0;
        ts.reset();
        const auto saved_cache = app.lib_meta_cache;
        const std::string bsha = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        const bool tr_pre = !core::is_lib_trust_allowed(
            core::evaluate_library_trust("third.fne", bsha, app.official_lib_manifest, app.lib_meta_cache));
        grant_libraries_trust(app, {core::UntrustedLibCandidate{
            "third", "third.fne", "第三方库", "", bsha, "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",
            true, core::LibTrustStatus::UntrustedUnknown}}, /*persist=*/false);
        const bool tr_post = core::evaluate_library_trust(
            "third.fne", bsha, app.official_lib_manifest, app.lib_meta_cache) == core::LibTrustStatus::UserTrusted;
        const bool tr_other_blocked = !core::is_lib_trust_allowed(core::evaluate_library_trust(
            "third.fne", "0000000000000000000000000000000000000000000000000000000000000000",
            app.official_lib_manifest, app.lib_meta_cache));
        app.lib_meta_cache = saved_cache;

        populate_library_tree(app);
        bool has_core = false, has_dt = false;
        int32_t nl_id = -1;
        for (size_t i = 0; i < app.lib_model.nodes.size(); ++i) {
            const auto& nd = app.lib_model.nodes[i];
            if (nd.parent == -1 && (nd.label == "系统核心支持库" || nd.label == app.fne_host.core().name)) has_core = true;
            if (nd.label == "数据类型") has_dt = true;
            if (nd.label == "#换行符") nl_id = static_cast<int32_t>(i);
        }
        if (nl_id >= 0) show_ide_hint(app, app.lib_model.nodes[static_cast<size_t>(nl_id)].detail_text, true);
        const char* ht = alg_widget_get_text(app.hint_memo);
        req(ts_ok && alg_engine_window_count(app.engine) == 1 && tr_pre && tr_post && tr_other_blocked &&
            has_core && has_dt && ht && std::strstr(ht, "字符（13）+字符（10）") != nullptr,
            "未信任支持库确认弹窗、SHA-256 授信校验与支持库树实载/提示联动");
    }

    // 多支持库沙盒热载入（SHA-256 缓存校验、纯探测不隐式信任、lib_config 筛选、spec/iext 热载入与卸载恢复）
    if (app.fne_host.core_loaded() &&
        app.fne_host.find_scanned_index("spec") != static_cast<size_t>(-1) &&
        app.fne_host.find_scanned_index("iext") != static_cast<size_t>(-1)) {
        const auto saved_cache = app.lib_meta_cache;
        const size_t spec_idx = app.fne_host.find_scanned_index("spec");
        const size_t iext_idx = app.fne_host.find_scanned_index("iext");
        auto& mut_spec = app.fne_host.scanned_libraries_mut()[spec_idx];
        const std::string real_sha = ec::platform::sha256_file_hex(mut_spec.path_utf8);

        app.lib_meta_cache.clear();
        auto& ce = app.lib_meta_cache[real_sha];
        ce.file_name = mut_spec.file_name; ce.name = "缓存命中库"; ce.win_unit_count = 3;
        mut_spec.loaded = mut_spec.cached = false; mut_spec.sha256.clear(); mut_spec.name.clear();
        enrich_scanned_from_cache(app);
        const bool hit_ok = mut_spec.cached && mut_spec.name == "缓存命中库";
        app.lib_meta_cache.clear();
        app.lib_meta_cache["0000000000000000000000000000000000000000000000000000000000000000"] = ce;
        mut_spec.loaded = mut_spec.cached = false; mut_spec.sha256.clear(); mut_spec.name.clear();
        enrich_scanned_from_cache(app);
        const bool rej_ok = !mut_spec.cached;

        app.lib_meta_cache.clear();
        std::string e1, e2;
        const bool probed = probe_scanned_library_and_cache(app, spec_idx, e1, false) &&
                            probe_scanned_library_and_cache(app, iext_idx, e2, false);
        const auto& sc_iext = app.fne_host.scanned_libraries()[iext_idx];
        const bool untrusted_probe = app.lib_meta_cache.count(sc_iext.sha256) && !app.lib_meta_cache[sc_iext.sha256].trusted;

        bool lc_zd = false;
        auto lc = open_lib_config_dialog(app, false, &lc_zd);
        bool flt_ok = false;
        if (lc && lc_zd && lc->on_command) {
            alg_widget_set_text(lc->find("lc_search"), "kzjm");
            lc->on_command(*lc, "apply_filter", "");
            const char* di = alg_widget_get_text(lc->find("lc_detail"));
            algui_combo_box_set_selected(lc->find("lc_platform"), 4); // Android 过滤掉 Windows 专用 iext
            lc->on_command(*lc, "apply_filter", "");
            const bool no_iext = algui_list_view_row_count(lc->find("lc_list")) == 0;
            algui_combo_box_set_selected(lc->find("lc_platform"), 0);
            flt_ok = di && std::strstr(di, "iext.fne") != nullptr && no_iext;
        }
        lc.reset();

        std::vector<std::string> multi_sel = {app.fne_host.core_stem()};
        if (app.fne_host.find_scanned_index("win32") != static_cast<size_t>(-1)) multi_sel.push_back("win32");
        multi_sel.push_back("spec");
        multi_sel.push_back("iext");
        const bool loaded_m = apply_support_library_selection(app, multi_sel, false, false, nullptr, false);
        const auto* dbg_cmd = app.sdk_meta.find_command("调试输出", false);
        core::IdeProjectDoc sdoc; core::CodeCommitResult scr;
        core::create_new_project(core::ProjectTemplateKind::WinConsole, "Spec", current_core_meta(app), sdoc);
        const bool comp_spec = core::commit_assembly_source(sdoc.raw, 0,
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n调试输出 (\"ok\", 42)\n返回 (0)\n", app.sdk_meta, scr) && scr.ok;

        uint32_t iext_dt = 0u; std::string iext_un;
        for (const auto& ti : app.toolbox_items) {
            if (ti.name == "透明标签" || ti.name == "树型框" || ti.name == "超级列表框") {
                iext_dt = ti.data_type; iext_un = ti.name; break;
            }
        }
        bool placed_ext = true;
        if (ctx.has_windows_designer && iext_dt != 0u && !app.fne_host.live_units().empty()) {
            const size_t bu = app.fne_host.live_units().size();
            place_component_from_toolbox(app, iext_un.c_str(), iext_dt);
            std::vector<FnePropertyItem> ep;
            placed_ext = app.fne_host.live_units().size() == bu + 1 && app.fne_host.read_unit_properties(bu, ep) && ep.size() >= 8;
        }
        // 新建 WinForm 继承第三方库，随后卸载还原回 core(+win32)
        const bool inh = create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "InheritLibs");
        const bool has_spec_iext = std::any_of(app.project_doc.raw.program.libraries.begin(),
            app.project_doc.raw.program.libraries.end(), [](const auto& l) { return lib_stem_lower(l.file) == "spec"; });
        std::vector<std::string> base_sel = {app.fne_host.core_stem()};
        if (app.fne_host.find_scanned_index("win32") != static_cast<size_t>(-1)) base_sel.push_back("win32");
        const bool unloaded = apply_support_library_selection(app, base_sel, false, false, nullptr, false);
        app.lib_meta_cache = saved_cache;
        req(hit_ok && rej_ok && probed && untrusted_probe && flt_ok && loaded_m && dbg_cmd &&
            comp_spec && iext_dt != 0u && placed_ext && inh && has_spec_iext && unloaded,
            "多支持库 SHA-256 缓存/探测隔离、lib_config 筛选、spec/iext 热载入、继承与卸载");
    }

    // 窗体设计器 E2E（属性写回、事件去重、多选对齐、复制粘贴/删除、分组框父子重建与级联删、菜单编辑器、虚线拖动/Esc/锁/武装工具、自动停靠工具条、撤销重做）
    if (ctx.has_windows_designer) {
        const bool md = create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "DesignerE2E");
        place_component_from_toolbox(app, "按钮");
        place_component_from_toolbox(app, "按钮");
        place_component_from_toolbox(app, "按钮");
        const bool p_ok = md && app.fne_host.live_units().size() == 4 &&
            app.fne_host.set_unit_property(1, -1, "登录按钮", ALGUI_PROP_COLOR_UNSET) &&
            app.fne_host.set_unit_property(1, 0, "32", ALGUI_PROP_COLOR_UNSET) &&
            app.fne_host.set_unit_property(1, 1, "40", ALGUI_PROP_COLOR_UNSET) &&
            app.fne_host.set_unit_property(1, 2, "104", ALGUI_PROP_COLOR_UNSET) &&
            app.fne_host.set_unit_property(1, 3, "32", ALGUI_PROP_COLOR_UNSET);

        // 事件生成去重 + 组件改名同步事件子程序（不残留旧事件、不重复生成新事件）
        select_designer_units(app, {1}, 1);
        const bool ev1 = open_default_unit_event(app, 1);
        const std::string a1 = active_form_assembly_source_utf8(app);
        const bool ev2 = open_default_unit_event(app, 1);
        bool ev_rename_ok = false;
        {
            select_doc_tab(app, 0);
            select_designer_units(app, {1}, 1);
            int32_t name_row = -1;
            const auto& bindings = ensure_designer_subsystem(app).live_prop_bindings;
            for (size_t ri = 0; ri < bindings.size(); ++ri) {
                if (bindings[ri].item.index == -1) { name_row = static_cast<int32_t>(ri); break; }
            }
            const bool r1 = (name_row >= 0) &&
                active_designer(app).apply_property(app, name_row, "登录按钮2", ALGUI_PROP_COLOR_UNSET);
            const bool ev3 = r1 && open_default_unit_event(app, 1);
            const std::string a2 = active_form_assembly_source_utf8(app);
            const size_t p_first = a2.find(".子程序 _登录按钮2_被单击");
            const bool single_new = (p_first != std::string::npos) &&
                                    (a2.find(".子程序 _登录按钮2_被单击", p_first + 1) == std::string::npos);
            const bool no_old = (a2.find(".子程序 _登录按钮_被单击") == std::string::npos);
            select_doc_tab(app, 0);
            select_designer_units(app, {1}, 1);
            const bool r2 = (name_row >= 0) &&
                active_designer(app).apply_property(app, name_row, "登录按钮", ALGUI_PROP_COLOR_UNSET);
            const std::string a3 = active_form_assembly_source_utf8(app);
            ev_rename_ok = r1 && ev3 && single_new && no_old && r2 &&
                           a3.find(".子程序 _登录按钮_被单击") != std::string::npos &&
                           a3.find(".子程序 _登录按钮2_被单击") == std::string::npos;
        }
        const bool ev_dedup = ev1 && ev2 && ev_rename_ok &&
                              a1.find(".子程序 _登录按钮_被单击") != std::string::npos;

        // 对齐 + 带标题复制粘贴删除
        select_doc_tab(app, 0);
        (void)app.fne_host.move_unit(2, 90, 96, 80, 24);
        (void)app.fne_host.move_unit(3, 140, 160, 72, 22);
        select_designer_units(app, {1, 2, 3}, 1);
        const bool aln_ok = apply_designer_alignment(app, core::DesignerAlignOp::AlignLeft) &&
                            apply_designer_alignment(app, core::DesignerAlignOp::SameSize) &&
                            apply_designer_alignment(app, core::DesignerAlignOp::DistributeV) &&
                            app.fne_host.live_units()[2].left == 32 && app.fne_host.live_units()[2].top == 100;
        std::vector<FnePropertyItem> bp;
        (void)app.fne_host.read_unit_properties(1, bp);
        for (const auto& p : bp) if (p.name == "标题") { (void)app.fne_host.set_unit_property(1, p.index, "立即登录", ALGUI_PROP_COLOR_UNSET); break; }
        (void)app.fne_host.set_unit_property(1, 4, "login_btn_tag", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 5, "假", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 6, "真", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 7, "手型", ALGUI_PROP_COLOR_UNSET);
        auto find_prop_val = [&](size_t uidx, const char* pname) -> std::string {
            std::vector<FnePropertyItem> items;
            if (!app.fne_host.read_unit_properties(uidx, items)) return {};
            for (const auto& item : items) {
                if (item.name == pname) return item.value_utf8;
            }
            return {};
        };
        select_designer_units(app, {1}, 1);
        bool cp_ok = copy_selected_designer_units(app, false) && paste_designer_units(app) &&
                     app.fne_host.live_units().size() == 5;
        if (cp_ok) {
            const size_t pidx = app.fne_host.live_units().size() - 1u;
            // 同窗体复制：保留自定义前缀递增编号 + 完整保留标题与全部宿主公共属性（标记/可视/禁止/鼠标指针）
            cp_ok = (app.fne_host.live_units()[pidx].name == "登录按钮1") &&
                    (find_prop_val(pidx, "标题") == "立即登录") &&
                    (find_prop_val(pidx, "标记") == "login_btn_tag") &&
                    (find_prop_val(pidx, "可视") == "假") &&
                    (find_prop_val(pidx, "禁止") == "真") &&
                    (find_prop_val(pidx, "鼠标指针") == "手型");
            // 剪切再粘贴：原名空闲时原样保留名称与全部基础属性
            if (cp_ok) {
                (void)app.fne_host.set_unit_property(pidx, -1, "确定提交", ALGUI_PROP_COLOR_UNSET);
                select_designer_units(app, {pidx}, pidx);
                cp_ok = copy_selected_designer_units(app, true) &&
                        app.fne_host.live_units().size() == 4 &&
                        paste_designer_units(app) &&
                        app.fne_host.live_units().size() == 5;
                if (cp_ok) {
                    const size_t cut_idx = app.fne_host.live_units().size() - 1u;
                    cp_ok = (app.fne_host.live_units()[cut_idx].name == "确定提交") &&
                            (find_prop_val(cut_idx, "标题") == "立即登录") &&
                            (find_prop_val(cut_idx, "标记") == "login_btn_tag") &&
                            (find_prop_val(cut_idx, "可视") == "假") &&
                            (find_prop_val(cut_idx, "禁止") == "真") &&
                            (find_prop_val(cut_idx, "鼠标指针") == "手型");
                }
            }
            cp_ok = cp_ok && delete_selected_designer_units(app) &&
                    app.fne_host.live_units().size() == 4;
        }
        (void)app.fne_host.set_unit_property(1, 4, "", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 5, "真", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 6, "假", ALGUI_PROP_COLOR_UNSET);
        (void)app.fne_host.set_unit_property(1, 7, "默认型", ALGUI_PROP_COLOR_UNSET);

        // Z 序：到最顶层 (Ctrl+T) / 到最底层 + 撤销还原
        const uint32_t u1_id = app.fne_host.live_units()[1].id;
        const uint32_t u2_id = app.fne_host.live_units()[2].id;
        const uint32_t u3_id = app.fne_host.live_units()[3].id;
        auto z_of = [&](uint32_t id) -> uint32_t {
            for (const auto& u : app.fne_host.live_units()) {
                if (u.id == id) return u.z_order;
            }
            return UINT32_MAX;
        };
        select_designer_units(app, {1}, 1);
        const bool z_to_back = reorder_selected_designer_units_zorder(app, false) &&
                               z_of(u1_id) != UINT32_MAX &&
                               z_of(u1_id) > z_of(u2_id) &&
                               z_of(u1_id) > z_of(u3_id);
        const bool z_to_front = reorder_selected_designer_units_zorder(app, true) &&
                                z_of(u1_id) == 0u;
        const bool z_undo = designer_undo_cmd(app) &&
                            app.fne_host.live_units().size() == 4 &&
                            z_of(u1_id) != UINT32_MAX &&
                            z_of(u1_id) > z_of(u2_id) &&
                            z_of(u1_id) > z_of(u3_id);
        const bool z_redo = designer_redo_cmd(app) &&
                            app.fne_host.live_units().size() == 4 &&
                            z_of(u1_id) == 0u;
        req(z_to_back && z_to_front && z_undo && z_redo,
            "窗体设计器组件到最顶层/到最底层与撤销重做往返");

        // 分组框容器父子挂接、重建保子组件与级联删除
        const uint32_t dt_gb = app.fne_host.find_unit_type_by_name("分组框");
        const uint32_t dt_bt = app.fne_host.find_unit_type_by_name("按钮");
        const size_t n0 = app.fne_host.live_units().size();
        place_component_at_rect(app, "分组框", dt_gb, 160, 20, 180, 130, false);
        const size_t gbi = app.fne_host.live_units().size() - 1;
        const uint32_t gbid = app.fne_host.live_units()[gbi].id;
        place_component_at_rect(app, "按钮", dt_bt, 184, 52, 92, 30, false);
        const size_t chi = app.fne_host.live_units().size() - 1;
        const bool parented = app.fne_host.live_units()[chi].parent_id == gbid &&
                              app.fne_host.live_units()[chi].left == 24 && app.fne_host.live_units()[chi].top == 32;
        std::vector<FnePropertyItem> gbp; (void)app.fne_host.read_unit_properties(gbi, gbp);
        for (const auto& p : gbp) if (p.name == "对齐方式") { (void)app.fne_host.set_unit_property(gbi, p.index, "居中", ALGUI_PROP_COLOR_UNSET); break; }
        const bool rec_keep = app.fne_host.live_units().size() == n0 + 2 && app.fne_host.live_units()[chi].parent_id == gbid;
        select_designer_units(app, {gbi}, gbi);
        bool gb_cp_ok = copy_selected_designer_units(app, false);
        select_designer_units(app, {}, 0);
        gb_cp_ok = gb_cp_ok && paste_designer_units(app) && app.fne_host.live_units().size() == n0 + 4;
        if (gb_cp_ok) {
            const auto& u_gb2 = app.fne_host.live_units()[n0 + 2];
            const auto& u_ch2 = app.fne_host.live_units()[n0 + 3];
            gb_cp_ok = (u_ch2.parent_id == u_gb2.id) && (u_ch2.left == 24) && (u_ch2.top == 32) &&
                       delete_selected_designer_units(app) && app.fne_host.live_units().size() == n0 + 2;
        }
        req(gb_cp_ok, "窗体设计器分组框容器含子组件级联复制粘贴与父子坐标保持");
        select_designer_units(app, {gbi}, gbi);
        const bool cascade = delete_selected_designer_units(app) && app.fne_host.live_units().size() == n0;

        // 菜单编辑器 + 虚线拖拉/Esc/锁定/武装工具放置
        bool me_zd = false;
        auto me = open_menu_editor_dialog(app, false, &me_zd);
        if (me && me->on_command) {
            me->on_command(*me, "insert_after", "");
            alg_widget_set_text(me->find("me_caption"), "&F.文件");
            alg_widget_set_text(me->find("me_name"), "菜单_文件");
            me->on_command(*me, "gen_event", "");
        }
        me.reset();
        const bool menu_ok = me_zd && app.project_doc.raw.resource.forms[0].menus.size() == 1 &&
                             active_form_assembly_source_utf8(app).find("_菜单_文件_被选择") != std::string::npos;

        bool drag_ok = true;
        if (app.fne_host.is_bridged() && app.designer_canvas) {
            select_doc_tab(app, 0);
            refresh_designer_frame(app);
            const float fcx = static_cast<float>(app.fne_host.form_client_x());
            const float fcy = static_cast<float>(app.fne_host.form_client_y());
            select_designer_units(app, {1}, 1);
            const auto u1b = app.fne_host.live_units()[1];
            const float cx = static_cast<float>(app.form_x) + fcx + static_cast<float>(u1b.left) + 12.0f;
            const float cy = static_cast<float>(app.form_y) + fcy + static_cast<float>(u1b.top) + 10.0f;
            alg_widget_event_info ev{}; ev.x = cx; ev.y = cy;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_DOWN, &ev, nullptr);
            ev.x = cx + 25.0f; ev.y = cy + 17.0f;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_MOVE, &ev, nullptr);
            alg_widget_event_info kev{}; kev.key = ALG_KEY_ESCAPE;
            designer_canvas_proc(app.designer_canvas, ALG_WE_KEY_DOWN, &kev, nullptr);
            const bool esc_ok = app.fne_host.live_units()[1].left == u1b.left;
            ev.x = cx; ev.y = cy;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_DOWN, &ev, nullptr);
            ev.x = cx + 25.0f; ev.y = cy + 17.0f;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_MOVE, &ev, nullptr);
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_UP, &ev, nullptr);
            const bool snap_ok = app.fne_host.live_units()[1].left == snap_designer_grid(u1b.left + 25);
            app.armed_tool_name = "按钮"; app.armed_tool_data_type = 0;
            const size_t bc = app.fne_host.live_units().size();
            ev = {}; ev.x = static_cast<float>(app.form_x) + fcx + 160.0f; ev.y = static_cast<float>(app.form_y) + fcy + 40.0f;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_DOWN, &ev, nullptr);
            ev.x += 80.0f; ev.y += 32.0f;
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_MOVE, &ev, nullptr);
            designer_canvas_proc(app.designer_canvas, ALG_WE_POINTER_UP, &ev, nullptr);
            drag_ok = esc_ok && snap_ok && app.fne_host.live_units().size() == bc + 1 && app.armed_tool_name.empty();
        }
        // 设计器多步撤销重做
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "撤销自检");
        place_component_at_rect(app, "按钮", 0u, 24, 32, 88, 30, false);
        const int32_t ol = app.fne_host.live_units()[1].left;
        nudge_selected_designer_units(app, 40, 24, false);
        const bool undo_redo_ok = designer_undo_cmd(app) && app.fne_host.live_units()[1].left == ol &&
                                  designer_undo_cmd(app) && app.fne_host.live_units().size() == 1 &&
                                  designer_redo_cmd(app) && designer_redo_cmd(app) &&
                                  app.fne_host.live_units()[1].left == ol + 40;
        req(p_ok && ev_dedup && aln_ok && cp_ok && parented && rec_keep && cascade && menu_ok && drag_ok && undo_redo_ok,
            "窗体设计器 E2E（属性/事件去重/对齐/复制/分组框父子与级联删/菜单/虚线拖放/撤销重做）");
    }

    // 多窗延迟程序集、.bak、保存冲突防护、WTLE 解锁重封、树重命名/删除、文件夹过滤器、.ec & 二进制资源 UI、空工作区与目标切换
    {
        const fs::path dir = fs::temp_directory_path(ec) / "easy_ide_selftest_lc";
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);

#ifdef _WIN32
        const bool made = create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "多窗生命周期");
        const bool lazy0 = made && !is_ide_project_dirty(app) && app.project_doc.raw.program.assemblies.empty() && is_doc_tab_hidden(app, 1);
        uint32_t locked_id = 0;
        if (ctx.has_windows_designer) {
            place_component_from_toolbox(app, "按钮");
            select_designer_units(app, {1}, 1);
            set_selected_units_locked(app, true);
            locked_id = app.fne_host.live_units()[1].id;
        }
        insert_new_form_cmd(app);
        const std::string lc_e = core::fs_path_to_utf8(dir / "multi_form.e");
        const bool s1 = save_current_project(app, false, lc_e);
        app.project_doc.raw.userInfo.author = "覆写"; app.project_doc.dirty = true;
        const bool s2 = save_current_project(app, false, lc_e) && fs::is_regular_file(dir / "multi_form.bak", ec);

        // 工程读写保护校验：失配设计器阻断保存/构建、安全预览拒覆写、自动保存冲突保护
        bool io_guard = true;
        if (s2 && !app.fne_host.live_units().empty()) {
            const auto orig_sha = app.project_doc.file_sha256;
            const auto saved_fi = app.active_form_index;
            app.active_form_index = -1; app.project_doc.dirty = true;
            io_guard = !save_current_project(app, false, lc_e) && !build_current_project(app, core::BuildMode::Dynamic).ok;
            app.active_form_index = saved_fi;
            app.safe_view_only = true;
            io_guard = io_guard && !save_current_project(app, true, core::fs_path_to_utf8(dir / "." / "multi_form.e"));
            app.safe_view_only = false;
            const bool old_sb = app.general_settings.save_before_build;
            app.general_settings.save_before_build = true;
            app.project_doc.file_sha256 = std::string(64, '0');
            io_guard = io_guard && !build_current_project(app, core::BuildMode::Dynamic).ok &&
                       orig_sha == ec::platform::sha256_file_hex(lc_e);
            app.project_doc.file_sha256 = orig_sha; app.general_settings.save_before_build = old_sb; app.project_doc.dirty = false;
        }
        request_open_eproject(app, lc_e, false);
        open_or_focus_form_tab(app, 0);
        const bool lazy_ev = focus_or_append_event_handler(app, "__启动窗口_创建完毕", "\n.子程序 __启动窗口_创建完毕\n\n") &&
                             app.project_doc.raw.program.assemblies.size() == 1 && !is_doc_tab_hidden(app, 1);
        req(lazy0 && s1 && s2 && io_guard && (!locked_id || app.locked_unit_ids.count(locked_id) == 1) && lazy_ev,
            "多窗延迟程序集、锁定持久化、.bak、保存/安全预览冲突防护");
#endif

        // WTLE 加密 .e 在 IDE 内解锁并保存后保持加密
        core::IdeProjectDoc eseed;
        core::create_new_project(core::ProjectTemplateKind::WinConsole, "IDE加密", current_core_meta(app), eseed);
        const auto pb = eobjparse::WriteProjectBytes(eseed.raw);
        const std::string pw = "easy_pw_99", pw_gbk = eobjparse::text::Utf8ToGbk(pw);
        const auto eb = eobjparse::crypto::ProtectSource({pb.data(), pb.size()},
            {reinterpret_cast<const eobjparse::u8*>(pw_gbk.data()), pw_gbk.size()});
        const fs::path ep = dir / "prot.e";
        std::ofstream(ep, std::ios::binary).write(reinterpret_cast<const char*>(eb.data()), static_cast<std::streamsize>(eb.size()));
        const std::string eu = core::fs_path_to_utf8(ep);
        request_open_eproject(app, eu, false, pw);
        app.project_doc.raw.userInfo.programName = "已保存"; app.project_doc.dirty = true;
        core::IdeProjectDoc c_empty, c_ok; core::LoadProjectInfo li; std::string lerr;
        req(save_current_project(app, false, eu) &&
            !core::load_project_from_file(eu, "", c_empty, lerr, &li) && li.needs_password &&
            core::load_project_from_file(eu, pw, c_ok, lerr) && c_ok.raw.userInfo.programName == "已保存",
            "WTLE 加密工程解锁编辑保存后保持加密");

        // 查找/替换/跨页全局搜寻/书签汇总 + 文件夹过滤器 EditFilter 往返 + 语法错误容忍插子程序
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinConsole, "搜寻自检");
        alg_widget ce = app.active_code_editor();
        int32_t el = 0;
        algui_code_editor_load_source(ce,
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n标准输出 (1, \"旧_1\")\n标准输出 (1, \"旧_2\")\n返回 (0)\n", &el);
        const bool rep_ok = replace_all_in_editor(app, ce, "旧_", "旧_扩_", ALG_FR_DOWN) == 2 &&
                            export_code_editor_utf8(ce).find("旧_扩_2") != std::string::npos;
        core::CodeCommitResult cres;
        core::commit_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant,
            ".版本 2\n.常量 搜寻目标, \"旧_扩_常\", 公开\n", cres);
        const size_t ghits = run_project_global_search(app, "旧_扩_", 0, false, true, false);
        algui_code_editor_set_row_flags(ce, 0, ALGUI_CODE_ROW_BOOKMARK);
        bool bm_zd = false;
        auto bm = open_bookmark_jump_dialog(app, false, &bm_zd);
        const bool bm_ok = bm && bm_zd && algui_list_view_row_count(bm->find("bj_list")) >= 1;
        bm.reset();
        req(rep_ok && ghits >= 3 && bm_ok, "自扩展全部替换不死循环、全工程搜寻与跨页书签列表");

        // 文件夹过滤器 EditFilter 嵌套、重命名、移动、折叠保存重载与删除提升
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "文件夹自检");
        insert_assembly_cmd(app, false);
        insert_assembly_cmd(app, true);
        uint32_t fr = 0, fs_id = 0; std::string ferr;
        const uint32_t cls_id = app.project_doc.raw.program.assemblies[1].id;
        const bool f_ops = apply_create_folder(app, 0, "业务", &fr, &ferr) &&
                           !apply_create_folder(app, 0, "业务", nullptr, &ferr) &&
                           apply_create_folder(app, fr, "网络", &fs_id, &ferr) &&
                           apply_rename_folder(app, fs_id, "通信", &ferr) &&
                           apply_move_member_to_folder(app, cls_id, fs_id, &ferr);
        const std::string fe = core::fs_path_to_utf8(dir / "folder.e");
        core::IdeProjectDoc frel;
        const bool f_rt = save_current_project(app, false, fe) && core::load_project_from_file(fe, "", frel, ferr) &&
                          frel.raw.editFilter.groups.size() == 2;
        const bool f_del = apply_delete_folder(app, fr, &ferr) && apply_delete_folder(app, fs_id, &ferr) &&
                           app.project_doc.raw.editFilter.groups.empty();
        req(f_ops && f_rt && f_del, "程序树文件夹过滤器 EditFilter 嵌套/移动/往返/删除提升");

        // 大尺寸设计窗体（>1280x960）保存重开不被截断 + 整体搜寻替换对话框输入框与复选框排版无塌陷重叠
        {
            create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "宽窗保真自检");
            app.form_w = 1640;
            app.form_h = 1040;
            sync_native_form(app);
            const std::string wide_e = core::fs_path_to_utf8(dir / "wide_form.e");
            core::IdeProjectDoc wrel;
            std::string werr;
            const bool w_saved = save_current_project(app, false, wide_e) &&
                                 core::load_project_from_file(wide_e, "", wrel, werr);
            bool w_reloaded = false;
            if (w_saved) {
                install_project_doc(app, std::move(wrel), true, true);
                w_reloaded = (app.form_w == 1640 && app.form_h == 1040);
            }
            auto gr = open_global_replace_dialog(app, false);
            bool gr_ok = false;
            if (gr && gr->win) {
                alg_window_render_to_png(gr->win, nullptr, 0, 0);
                const alg_rect bf = alg_widget_get_bounds(gr->find("gr_find"));
                const alg_rect br = alg_widget_get_bounds(gr->find("gr_replace"));
                const alg_rect bc = alg_widget_get_bounds(gr->find("gr_case"));
                const alg_rect bw = alg_widget_get_bounds(gr->find("gr_word"));
                const alg_rect bp = alg_widget_get_bounds(gr->find("gr_preview"));
                gr_ok = bf.w >= 200.0f && bf.h >= 20.0f &&
                        br.w >= 200.0f && br.h >= 20.0f &&
                        bc.w >= 80.0f && bw.w >= 70.0f &&
                        bc.x + bc.w <= bw.x + 1.0f &&
                        bw.x + bw.w <= bp.x + 1.0f;
            }
            gr.reset();
            req(w_saved && w_reloaded && gr_ok,
                "大尺寸设计窗体(>1280x960)保存重开不回弹截断，整体搜寻替换输入框与复选框正常展开无重叠");
        }

        // 运行时错误位置定位（DLG 627）：多格式解析、整段弹窗粘贴提取、剪贴板按钮与真实跳转源码行
        {
            uint32_t ph = 0, po = 0;
            const bool parse_plain = detail::parse_runtime_error_location("67108885", "91", ph, po) &&
                                     ph == 67108885u && po == 91u;
            const bool parse_pair_cn = detail::parse_runtime_error_location("67108885，91", "", ph, po) &&
                                       ph == 67108885u && po == 91u;
            const bool parse_hex = detail::parse_runtime_error_location("0x04000015", "0x5B", ph, po) &&
                                   ph == 67108885u && po == 91u;
            const std::string full_dump =
                "运行时出错!\r\n\r\n错误代码：4\r\n\r\n错误信息：数组成员引用下标必须大于等于1\r\n\r\n错误位置：67108885, 91（单击即可复制）\r\n";
            const bool parse_full = detail::parse_runtime_error_location(full_dump, "", ph, po) &&
                                    ph == 67108885u && po == 91u;
            const bool reject_time = !detail::extract_runtime_error_pair("20:35:41 192.168.1.1", ph, po);

            create_new_project_in_workspace(app, core::ProjectTemplateKind::WinConsole, "错误定位自检");
            int32_t el_re = 0;
            if (auto ed = app.active_code_editor()) {
                algui_code_editor_load_source(ed,
                    ".版本 2\n\n.程序集 程序集1\n\n.子程序 _启动子程序, 整数型\n.局部变量 甲, 整数型\n"
                    "甲 ＝ 1\n甲 ＝ 甲 ＋ 2\n返回 (甲)\n", &el_re);
            }
            const std::string re_path = core::fs_path_to_utf8(dir / "runtime_err_loc.e");
            core::IdeProjectDoc re_doc;
            std::string re_err;
            const bool re_saved = save_current_project(app, false, re_path) &&
                                  core::load_project_from_file(re_path, "", re_doc, re_err);
            bool jump_ok = false;
            bool paste_btn_ok = false;
            bool bad_id_stays_open = false;
            if (re_saved) {
                install_project_doc(app, std::move(re_doc), true, true);
                uint32_t target_hid = 0, target_off = 0;
                for (const auto& h : app.project_doc.raw.program.handlers) {
                    const auto rows = core::collect_handler_statement_rows(h, app.project_doc.raw.Charset());
                    if (rows.size() >= 2u) {
                        target_hid = h.id;
                        target_off = rows[1].offset;
                        break;
                    }
                }
                if (target_hid != 0u) {
                    alg_widget cur_ed = app.active_code_editor();
                    if (cur_ed) algui_code_editor_focus_cell(cur_ed, 0, 0, 0);
                    bool zd_re = false;
                    auto dlg = open_runtime_error_loc_dialog(app, false, &zd_re);
                    if (dlg && zd_re && dlg->on_command) {
                        // 1) 无效 ID 不关闭对话框且提示错误
                        if (auto e1 = dlg->find("re_v1")) alg_widget_set_text(e1, "99999999");
                        if (auto e2 = dlg->find("re_v2")) alg_widget_set_text(e2, "12");
                        dlg->on_command(*dlg, "ok", "");
                        const char* st_bad = dlg->find("re_status") ? alg_widget_get_text(dlg->find("re_status")) : "";
                        bad_id_stays_open = !dlg->closing && st_bad && std::strstr(st_bad, "未找到") != nullptr;

                        // 2) 剪贴板粘贴按钮可从整段报错文本中提取 (handler_id, offset)
                        const std::string clip_dump =
                            "运行时出错!\n错误代码：4\n错误信息：数组成员引用下标必须大于等于1\n" +
                            std::to_string(target_hid) + ", " + std::to_string(target_off) + "\n";
                        alg_clipboard_set_text(app.window, clip_dump.c_str());
                        dlg->on_command(*dlg, "paste_clip", "");
                        const std::string pasted_v1 = dlg->find("re_v1") ? alg_widget_get_text(dlg->find("re_v1")) : "";
                        const std::string pasted_v2 = dlg->find("re_v2") ? alg_widget_get_text(dlg->find("re_v2")) : "";
                        paste_btn_ok = (pasted_v1 == std::to_string(target_hid)) &&
                                       (pasted_v2 == std::to_string(target_off));

                        // 3) 直接把 "id, offset" 贴进信息值 1 并定位，精准跳到目标语句行
                        if (auto e1 = dlg->find("re_v1")) {
                            const std::string pair = std::to_string(target_hid) + ", " + std::to_string(target_off);
                            alg_widget_set_text(e1, pair.c_str());
                        }
                        if (auto e2 = dlg->find("re_v2")) alg_widget_set_text(e2, "");
                        dlg->on_command(*dlg, "ok", "");
                        alg_widget jumped_ed = app.active_code_editor();
                        int32_t ar = -1, ac = -1;
                        if (jumped_ed) algui_code_editor_active_cell(jumped_ed, &ar, &ac);
                        const char* line_txt = (jumped_ed && ar >= 0) ? algui_code_editor_cell_text(jumped_ed, ar, 0) : "";
                        uint32_t err_h = 0u, err_o = 0u;
                        get_debug_last_error_location(app, err_h, err_o);
                        jump_ok = dlg->closing &&
                                  err_h == target_hid &&
                                  err_o == target_off &&
                                  line_txt && std::strstr(line_txt, "甲 ＋ 2") != nullptr;
                    }
                    dlg.reset();
                }
            }
            req(parse_plain && parse_pair_cn && parse_hex && parse_full && reject_time &&
                re_saved && bad_id_stays_open && paste_btn_ok && jump_ok,
                "DLG 627 运行时错误位置多格式解析、剪贴板提取与源码精准定位跳转");
        }

        // 空工作区、LinuxConsole 无幽灵窗体、目标平台切换刷新支持库树、快速编译工具条与关闭回空工作区
        enter_empty_workspace(app);
        const bool empty_ok = app.empty_workspace && alg_widget_is_visible(app.welcome_panel) != 0 &&
                              alg_widget_is_visible(app.doc_tabs) == 0;
        create_new_project_in_workspace(app, core::ProjectTemplateKind::LinuxConsole, "无窗Linux");
        const bool lcon_ok = !app.empty_workspace && is_doc_tab_hidden(app, 0) && algui_tab_selected(app.doc_tabs) == 1;
        set_default_build_arch(app, core::BuildArch::X64);
        const bool eff_lx = effective_build_arch(app) == core::BuildArch::LinuxX64;
        app.project_doc.dirty = false;
        clear_all_doc_tabs_unsaved(app);
        close_current_project_cmd(app);
        req(empty_ok && lcon_ok && eff_lx && app.empty_workspace,
            "空工作区、非窗口工程隐藏设计页、有效架构联动与关闭回空工作区");

        // 起始页在紧凑小窗 (1080x660) 与大窗 (1600x920) 下均完整显示且无底边裁切
        {
            const std::string dump_dir = ec::platform::env_get("EASY_DUMP_WELCOME_DIR");
            const bool want_light = ec::platform::env_get("EASY_DUMP_WELCOME_LIGHT") == "1";
            const bool prev_light = app.light_theme;
            if (!dump_dir.empty() && want_light && !prev_light) {
                toggle_ide_theme(app);
            }
            alg_desktop_rect saved_bounds{};
            const bool has_saved = alg_window_get_bounds_px(app.window, &saved_bounds) != 0;
            const auto check_welcome_fit = [&](int32_t w, int32_t h, const char* shot_name, float& out_tpl_h) -> bool {
                if (has_saved) {
                    alg_desktop_rect target = saved_bounds;
                    target.w = w;
                    target.h = h;
                    (void)alg_window_restore_bounds(app.window, &target);
                }
                std::string shot_path;
                if (!dump_dir.empty() && shot_name) shot_path = dump_dir + "/" + shot_name;
                // 两次渲染确保嵌套弹性布局与子列表尺寸完成收敛（path 为 nullptr 时仅触发离线布局与绘制）
                (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
                const int rc_png = alg_window_render_to_png(
                    app.window, shot_path.empty() ? nullptr : shot_path.c_str(), 0, 0);
                const bool rendered = shot_path.empty() || rc_png != 0;
                const alg_widget card = app.welcome_recent_list ? alg_widget_parent(app.welcome_recent_list) : 0;
                if (!rendered || !card || !app.welcome_tpl || !app.welcome_tpl_desc) return false;
                const alg_rect cb = alg_widget_get_bounds(card);
                const alg_rect tb = alg_widget_get_bounds(app.welcome_tpl);
                const alg_rect db = alg_widget_get_bounds(app.welcome_tpl_desc);
                const alg_rect rb = alg_widget_get_bounds(app.welcome_recent_list);
                out_tpl_h = tb.h;
                if (cb.w < 300.0f || cb.h < 300.0f || tb.h < 60.0f || db.h < 20.0f || rb.h < 30.0f) {
                    std::fprintf(stderr, "WELCOME_SIZE_FAIL %dx%d cb=%.1fx%.1f tb=%.1f db=%.1f rb=%.1f\n",
                                 w, h, cb.w, cb.h, tb.h, db.h, rb.h);
                    return false;
                }
                const int32_t cc = alg_widget_child_count(card);
                for (int32_t ci = 0; ci < cc; ++ci) {
                    const alg_widget ch = alg_widget_child_at(card, ci);
                    if (!ch || !alg_widget_is_visible(ch)) continue;
                    const alg_rect chb = alg_widget_get_bounds(ch);
                    if (chb.y < cb.y - 1.5f || chb.y + chb.h > cb.y + cb.h + 1.5f) {
                        std::fprintf(stderr, "WELCOME_CLIP %dx%d child[%d] y=%.1f..%.1f card=%.1f..%.1f\n",
                                     w, h, ci, chb.y, chb.y + chb.h, cb.y, cb.y + cb.h);
                        return false;
                    }
                }
                return true;
            };
            float tpl_h_small = 0.0f, tpl_h_large = 0.0f;
            const bool has_mobile_tpls = app.welcome_tpl_visible.size() >= 9u;
            const bool small_ok = check_welcome_fit(1080, 660, "p5_welcome_small.png", tpl_h_small);
            const bool large_ok = check_welcome_fit(1600, 920, "p5_welcome_large.png", tpl_h_large);
            if (has_saved) {
                (void)alg_window_restore_bounds(app.window, &saved_bounds);
            }
            if (!dump_dir.empty() && want_light && !prev_light) {
                toggle_ide_theme(app);
            }
            (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
            const bool ok_all = has_mobile_tpls && small_ok && large_ok && (!has_saved || tpl_h_large > tpl_h_small + 20.0f);
            if (!ok_all) {
                std::fprintf(stderr, "WELCOME_REQ_FAIL tpls=%zu small=%d large=%d saved=%d th=%.1f->%.1f\n",
                             app.welcome_tpl_visible.size(), small_ok ? 1 : 0, large_ok ? 1 : 0,
                             has_saved ? 1 : 0, tpl_h_small, tpl_h_large);
            }
            req(ok_all,
                "起始页包含移动原生模板且小窗/大窗均响应式完整展示无底边裁切");
        }

        fs::remove_all(dir, ec);
    }
}

} // namespace easycore_ide::selftest_detail
