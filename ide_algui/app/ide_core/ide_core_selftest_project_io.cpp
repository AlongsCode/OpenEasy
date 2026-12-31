#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_color_share.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_resource_utils.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_table_commit.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "ide_core/ide_updater.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/crypto/wtle.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/universal_controls.hpp"
#include "platform/ec_platform_cpp.h"

#include <span>
#include <cmath>

namespace easycore_ide::core_selftest {

void run_core_tests_project_io(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;

    // 5 类非窗口工程往返（常量/全局/类型/程序集）+ 结构成员与常量拼音补全
    {
        struct Case { ProjectTemplateKind kind; eobjparse::sections::CompileTarget target; const char* file; };
        const Case cases[] = {
            {ProjectTemplateKind::WinConsole,   eobjparse::sections::CompileTarget::WindowsConsole, "win_con.e"},
            {ProjectTemplateKind::WinDll,       eobjparse::sections::CompileTarget::WindowsDll,     "win_dll.e"},
            {ProjectTemplateKind::WinModule,    eobjparse::sections::CompileTarget::WindowsModule,  "win_mod.e"},
            {ProjectTemplateKind::LinuxConsole, eobjparse::sections::CompileTarget::LinuxConsole,   "linux_con.e"},
            {ProjectTemplateKind::LinuxModule,  eobjparse::sections::CompileTarget::LinuxModule,    "linux_mod.e"},
        };
        bool all_ok = true;
        for (const auto& c : cases) {
            IdeProjectDoc doc, reloaded;
            std::string err;
            CodeCommitResult c1, c2, c3, c4;
            bool ok = create_new_project(c.kind, "非窗自检", {}, doc) &&
                commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, ".版本 2\n.常量 偏移, 5, 公开\n", c1) &&
                commit_globals_source(doc.raw, ".版本 2\n.全局变量 步长, 整数型, 公开\n", sdk, c2) &&
                commit_datatypes_source(doc.raw, ".版本 2\n.数据类型 统计包, 公开\n    .成员 总和, 整数型\n    .成员 计数, 整数型\n", sdk, c3) &&
                commit_assembly_source(doc.raw, 0,
                    ".程序集 程序集1\n\n.子程序 _启动子程序, 整数型\n.局部变量 包, 统计包\n.局部变量 计数, 整数型\n\n"
                    "步长 ＝ 2\n.计次循环首 (5, 计数)\n    包.总和 ＝ 包.总和 ＋ 计数\n"
                    "    标准输出 (1, 到文本 (包.总和 ＋ #偏移))\n.计次循环尾 ()\n返回 (0)\n\n"
                    ".子程序 公开接口, 整数型, 公开\n.参数 甲, 整数型\n返回 (甲 × 步长 ＋ #偏移)\n", sdk, c4);
            const std::string p = fs_path_to_utf8(tmp / c.file);
            ok = ok && save_project_to_file(doc, p, err) && load_project_from_file(p, "", reloaded, err) &&
                reloaded.raw.systemInfo.target == c.target && reloaded.raw.resource.forms.empty() &&
                reloaded.raw.program.handlers.size() == 2 && reloaded.raw.program.dataTypes.size() == 1 &&
                reloaded.raw.program.globals.size() == 1 && reloaded.raw.resource.constants.size() == 1;
            const std::string fmt = ec::core::format_assembly_source(reloaded.raw, 0, &sdk);
            CompletionRequest qm;
            qm.project = &reloaded.raw; qm.assembly = &reloaded.raw.program.assemblies[0];
            qm.handler = &reloaded.raw.program.handlers[0]; qm.sdk = &sdk; qm.line_utf8 = "包.zh";
            const auto mres = collect_ide_completions(qm);
            qm.line_utf8 = "#py";
            const auto cres = collect_ide_completions(qm);
            ok = ok && fmt.contains("标准输出") && fmt.contains("包.总和") &&
                !mres.items.empty() && mres.items[0].label == "总和" && mres.items[0].kind_tag == "结构成员" &&
                !cres.items.empty() && cres.items[0].label == "#偏移";
            all_ok = all_ok && ok;
        }
        req(all_ok, "5 类非窗口工程保存重载与成员/常量补全");
    }

    // 编辑器 settings.json 读写保留外部节 + 配色主题导入导出防泄本地路径与嵌入图
    {
        const fs::path cfg = tmp / "settings.json";
        write_test_file(cfg, "{\"compiler\":{\"noiseLevel\":5},\"designer\":{\"gridWidth\":12}}\n");
        const std::string cfg_u8 = fs_path_to_utf8(cfg);
        IdeEditorSettings custom = load_ide_editor_settings(cfg_u8);
        const bool def_ok = custom.font_family == default_ide_code_font_family() &&
                            custom.font_size == default_ide_code_font_size() &&
                            custom.param_expand_style == 0 && custom.show_argument_names &&
                            custom.scroll_beyond_last_line;
        custom.font_family = "Microsoft YaHei UI"; custom.font_size = 15;
        custom.show_line_numbers = false; custom.scroll_beyond_last_line = false;
        custom.show_argument_names = false;
        custom.code_header_position = 1;
        custom.param_expand_style = 1;
        std::string serr;
        const bool saved = save_ide_editor_settings(custom, &serr, cfg_u8);
        const IdeEditorSettings round = load_ide_editor_settings(cfg_u8);
        std::ifstream ifs(cfg, std::ios::binary);
        const std::string raw((std::istreambuf_iterator<char>(ifs)), {});
        ifs.close();
        req(def_ok && saved && round.font_family == "Microsoft YaHei UI" && round.font_size == 15 &&
                !round.show_line_numbers && !round.scroll_beyond_last_line &&
                !round.show_argument_names &&
                custom.code_header_position == 1 && round.code_header_position == 1 &&
                round.param_expand_style == 1 &&
                raw.contains("\"codeHeaderPosition\": 1") &&
                raw.contains("\"paramExpandStyle\": 1") &&
                raw.contains("\"showExpandedArgNames\": false") &&
                raw.contains("\"noiseLevel\": 5") && raw.contains("\"gridWidth\": 12"),
            "编辑器配置往返并保留未知节");

        IdeGeneralSettings gs = load_ide_general_settings(cfg_u8);
        const bool gs_def_ok = gs.nonvisual_component_tray && gs.last_open_dir.empty() &&
                               gs.last_save_dir.empty() && gs.tree_icon_style == "classic";
        gs.last_open_dir = "D:/Workspace/易语言工程";
        gs.last_save_dir = "D:/Workspace/输出目录";
        gs.nonvisual_component_tray = false;
        gs.dsl_source_collapsed = true;
        gs.toolbox_view_mode = "tile";
        gs.tree_icon_style = "phosphor";
        gs.right_dock_share = 0.31;
        gs.window_placement = "0 -1920 40 50 80 1200 700 144";
        const bool gs_saved = save_ide_general_settings(gs, &serr, cfg_u8);
        const IdeGeneralSettings gs_round = load_ide_general_settings(cfg_u8);
        gs.tree_icon_style = "invalid_style";
        const bool gs_saved_norm = save_ide_general_settings(gs, &serr, cfg_u8);
        const IdeGeneralSettings gs_norm = load_ide_general_settings(cfg_u8);
        gs.tree_icon_style = "classic";
        req(gs_def_ok && gs_saved && gs_saved_norm &&
                gs_round.window_placement == gs.window_placement &&
                gs_round.last_open_dir == "D:/Workspace/易语言工程" &&
                gs_round.last_save_dir == "D:/Workspace/输出目录" &&
                !gs_round.nonvisual_component_tray &&
                gs_round.dsl_source_collapsed && gs_round.toolbox_view_mode == "tile" &&
                gs_round.tree_icon_style == "phosphor" && gs_norm.tree_icon_style == "classic" &&
                std::fabs(gs_round.right_dock_share - 0.31) < 1e-6,
            "通用配置记忆目录、不可视组件托盘与界面布局设置往返");
        gs.dock_layout = "{\"version\":1}";
        req(save_ide_general_settings(gs, nullptr, cfg_u8) &&
                load_ide_general_settings(cfg_u8).dock_layout == "{\"version\":1}",
            "停靠布局快照字符串往返");
        gs.hint_view_mode = 1;
        gs.hint_table_line_style = "dashed";
        gs.hint_table_line_color = "#123456";
        gs.hint_table_line_width = 2;
        gs.hint_table_font_family = "SimSun";
        gs.hint_table_font_size = 14;
        gs.hint_table_font_bold = true;
        gs.hint_table_colors[0] = "#010203";
        gs.hint_table_colors[6] = "#0A0B0C";
        const bool gs_hint_saved = save_ide_general_settings(gs, &serr, cfg_u8);
        const IdeGeneralSettings gs_hint = load_ide_general_settings(cfg_u8);
        req(gs_hint_saved &&
                gs_hint.hint_view_mode == 1 &&
                gs_hint.hint_table_line_style == "dashed" &&
                gs_hint.hint_table_line_color == "#123456" &&
                gs_hint.hint_table_line_width == 2 &&
                gs_hint.hint_table_font_family == "SimSun" &&
                gs_hint.hint_table_font_size == 14 &&
                gs_hint.hint_table_font_bold &&
                gs_hint.hint_table_colors[0] == "#010203" &&
                gs_hint.hint_table_colors[6] == "#0A0B0C" &&
                gs_hint.hint_table_colors[3] == "#C586FF",
            "提示面板显示方式与表格样式设置往返");

        // 界面明暗主题持久化往返 + 旧版 classic_light 兼容推导 + 浅色自定义覆盖重开不回退
        {
            const fs::path theme_cfg = tmp / "theme_settings.json";
            const std::string tcfg_u8 = fs_path_to_utf8(theme_cfg);
            IdeEditorSettings ed_light;
            ed_light.color_scheme = "classic_light";
            ed_light.custom_colors_light.background = "#FAF8F0";
            ed_light.custom_colors_light.keyword = "#1234AB";
            req(save_ide_editor_settings(ed_light, &serr, tcfg_u8), "写入浅色配色方案配置");
            const auto ed_reloaded = load_ide_editor_settings(tcfg_u8);
            const auto gs_legacy = load_ide_general_settings(tcfg_u8);
            const bool legacy_infer_light =
                !gs_legacy.light_theme_explicit &&
                resolve_startup_light_theme(gs_legacy, ed_reloaded, false);
            const auto eff_light = resolve_effective_code_colors(ed_reloaded, legacy_infer_light);

            IdeGeneralSettings gs_light = gs_legacy;
            gs_light.light_theme = true;
            gs_light.light_theme_explicit = true;
            req(save_ide_general_settings(gs_light, &serr, tcfg_u8), "持久化亮色主题标记");
            const auto gs_light_r = load_ide_general_settings(tcfg_u8);

            IdeGeneralSettings gs_dark = gs_light_r;
            gs_dark.light_theme = false;
            gs_dark.light_theme_explicit = true;
            gs_dark.check_dead_loop = false;
            req(save_ide_general_settings(gs_dark, &serr, tcfg_u8), "显式切回暗色主题并持久化");
            const auto gs_dark_r = load_ide_general_settings(tcfg_u8);
            BuildCompilerOptions dead_off;
            dead_off.check_dead_loop = false;
            const auto dead_args = build_easycl_compile_args(
                "s.e", "o.e", "a.exe", BuildMode::Static, BuildArch::X86, false, "/tc", false, &dead_off);
            const bool has_no_dead_loop =
                std::find(dead_args.begin(), dead_args.end(), "--no-check-dead-loop") != dead_args.end();

            req(legacy_infer_light &&
                    eff_light.background == "#FAF8F0" &&
                    eff_light.keyword == "#1234AB" &&
                    gs_light_r.light_theme && gs_light_r.light_theme_explicit && gs_light_r.check_dead_loop &&
                    resolve_startup_light_theme(gs_light_r, ed_reloaded, false) &&
                    !gs_dark_r.light_theme && gs_dark_r.light_theme_explicit && !gs_dark_r.check_dead_loop &&
                    has_no_dead_loop &&
                    !resolve_startup_light_theme(gs_dark_r, ed_reloaded, false) &&
                    resolve_startup_light_theme(gs_dark_r, ed_reloaded, true),
                "界面明暗主题 ui.lightTheme 持久化往返、死循环检查开关与浅色覆盖保真");
        }

        const auto active = resolve_effective_code_colors({}, false);
        const fs::path share = tmp / "theme.json";
        const std::string path = fs_path_to_utf8(share);
        IdeCodeProfile theme{"夜读", "classic_dark", active, {"D:/private-background.png", 23, 1}};
        const bool exp_ok = export_code_theme(path, theme).has_value();
        std::ifstream tin(share, std::ios::binary);
        const std::string tjson((std::istreambuf_iterator<char>(tin)), {});
        const std::string existing_names[] = {"夜读", "夜读 (2)"};
        auto plain = import_code_theme(path, existing_names);
        const bool colors_ok = plain && plain->name == "夜读 (3)" && plain->backdrop.path.empty() &&
            plain->backdrop.mode == 1 && plain->backdrop.opacity == 23 &&
            std::all_of(std::begin(kIdeCodeColorFields), std::end(kIdeCodeColorFields),
                [&](auto f) { return plain->colors.*f.member == active.*f.member; });
        write_test_file(share, R"({"format":"OpenEasy.CodeTheme","version":1,"name":"x","base":"classic_dark","colors":{"text":"#123456"},"backdrop":{"imageBase64":"AQID"}})");
        const bool rej_b64 = !import_code_theme(path, {});
        write_test_file(share, R"({"format":"OpenEasy.CodeTheme","version":1,"name":"x","base":"classic_dark","colors":{"text":"#123456"},"backdrop":{"path":"../local"}})");
        req(exp_ok && !tjson.contains("private-background") && !tjson.contains("imageBase64") &&
                colors_ok && rej_b64 && !import_code_theme(path, {}),
            "配色主题导入导出往返并拒绝嵌入图片与本地路径");
    }

    // 窗口延迟程序集、锁定标志 0x10、原子保存/.bak/外部修改防覆盖、pending 语句、选择夹分页符、UTF-8 升级、语句索引修复、WTLE 加密
    {
        IdeProjectDoc fdoc;
        std::string fn1, fn2, ferr;
        size_t fi1 = 0, ai1 = 0, fi2 = 0, ai2 = 0, lazy0 = 0, lazy1 = 0, lazy1b = 0;
        bool c0 = false, c1 = false, c1b = false;
        req(create_new_project(ProjectTemplateKind::WinForm, "多窗保存", {}, fdoc) &&
                fdoc.raw.resource.forms.size() == 1u && fdoc.raw.program.assemblies.empty() &&
                insert_new_form(fdoc.raw, fn1, fi1, ai1) && fn1 == "窗口1" && ai1 == std::string::npos &&
                insert_new_form(fdoc.raw, fn2, fi2, ai2) && fn2 == "窗口2" && fdoc.raw.program.assemblies.empty() &&
                ensure_form_assembly(fdoc.raw, 0, lazy0, &c0) && c0 && fdoc.raw.program.assemblies[lazy0].name == "窗口程序集_启动窗口" &&
                ensure_form_assembly(fdoc.raw, fi1, lazy1, &c1) && c1 && fdoc.raw.program.assemblies[lazy1].name == "窗口程序集_窗口1" &&
                ensure_form_assembly(fdoc.raw, fi1, lazy1b, &c1b) && !c1b && lazy1b == lazy1,
            "多窗口延迟创建窗口程序集且幂等关联");

        std::vector<FormUnitSnapshot> snaps;
        FormUnitSnapshot root{};
        root.id = fdoc.raw.resource.forms[0].units[0].id; root.data_type = 0x00020001u;
        root.name = "_启动窗口"; root.width = 400; root.height = 300;
        snaps.push_back(root);
        FormUnitSnapshot btn{};
        btn.id = 0x16010088u; btn.data_type = 0x0002000Bu; btn.parent_id = root.id;
        btn.name = "锁定按钮"; btn.left = 24; btn.top = 32; btn.width = 88; btn.height = 30; btn.locked = true;
        snaps.push_back(btn);

        eobjparse::sections::LibraryDescriptor extra_lib;
        extra_lib.file = "spec"; extra_lib.guid = "a512548e76954b6e92c21055517615b0";
        extra_lib.major = 3; extra_lib.name = "特殊功能支持库"; extra_lib.wellFormed = true;
        extra_lib.raw = eobjparse::sections::FormatLibraryDescriptor(extra_lib);
        fdoc.raw.program.libraries.push_back(extra_lib);

        const std::string fpath_u8 = fs_path_to_utf8(tmp / "multi_form_save.e");
        SaveProjectOptions sopt; sopt.create_backup = true; sopt.verify_roundtrip = true;
        SaveProjectStats st1, st2;
        IdeProjectDoc freloaded;
        LoadProjectInfo finfo;
        req(sync_form_units_to_project(fdoc, 0, snaps, ferr) &&
                save_project_to_file(fdoc, fpath_u8, ferr, sopt, &st1) &&
                !st1.backup_written && st1.forms == 3 && st1.units == 4 && fdoc.raw.program.libraryRequirements.size() == 3 &&
                (fdoc.raw.userInfo.programName = "多窗保存_v2", save_project_to_file(fdoc, fpath_u8, ferr, sopt, &st2)) &&
                st2.backup_written && fs::is_regular_file(utf8_to_fs_path(st2.backup_path_utf8), ec) &&
                load_project_from_file(fpath_u8, "", freloaded, ferr, &finfo) && !finfo.was_encrypted &&
                freloaded.raw.resource.forms.size() == 3 && (freloaded.raw.resource.forms[0].units[1].flags & 0x10u) != 0u &&
                freloaded.raw.program.libraryRequirements.size() == 3,
            "锁定标志 0x10、支持库需求表同步与 .bak 备份往返");

        // 原子保存与外部修改防覆盖（原 ide_project_save_tests.inc）
        {
            IdeProjectDoc edited = fdoc;
            const fs::path guarded = tmp / "save_guard.e", backup = tmp / "save_guard.bak", copy = tmp / "save_as.e";
            const std::string gpath = fs_path_to_utf8(guarded), cpath = fs_path_to_utf8(copy);
            SaveProjectStats st;
            bool ok = save_project_to_file(edited, gpath, ferr, sopt) && !edited.file_sha256.empty();
            const std::string orig = edited.file_sha256;
            edited.raw.userInfo.programName = "仅编辑器修改";
            edited.dirty = true;
            ok = ok && fs::create_directory(backup, ec) &&
                !save_project_to_file(edited, gpath, ferr, sopt, &st) && !st.backup_written &&
                edited.dirty && ec::platform::sha256_file_hex(gpath) == orig;
            fs::remove(backup, ec);
            auto no_bak = sopt; no_bak.create_backup = false;
#ifdef _WIN32
            {
                std::ifstream held(guarded, std::ios::binary);
                ok = ok && held && !save_project_to_file(edited, gpath, ferr, no_bak) &&
                    edited.dirty && ec::platform::sha256_file_hex(gpath) == orig;
            }
#endif
            for (const auto& entry : fs::directory_iterator(tmp)) {
                if (fs_path_to_utf8(entry.path().filename()).starts_with("save_guard.e.tmp.")) ok = false;
            }
            write_test_file(guarded, "external edit");
            const std::string ext_hash = ec::platform::sha256_file_hex(gpath);
            ok = ok && !ext_hash.empty() && ext_hash != orig &&
                !save_project_to_file(edited, gpath, ferr, sopt) && !fs::exists(backup) &&
                !save_project_to_file(edited, fs_path_to_utf8(tmp / "." / guarded.filename()), ferr, no_bak) &&
                ec::platform::sha256_file_hex(gpath) == ext_hash;
            write_test_file(copy, "previous save-as target");
            const std::string old_copy = ec::platform::sha256_file_hex(cpath);
            ok = ok && save_project_to_file(edited, cpath, ferr, sopt, &st) && st.backup_written &&
                ec::platform::sha256_file_hex(st.backup_path_utf8) == old_copy && !edited.dirty &&
                ec::platform::sha256_file_hex(gpath) == ext_hash;
            edited.dirty = true;
            ok = ok && fs::remove(copy, ec) && !save_project_to_file(edited, cpath, ferr, no_bak) && !fs::exists(copy);
            req(ok, "保存失败回滚、锁定防截断、临时文件清理与外部修改防覆盖");
        }

        // 未完成语句 PreservePending 往返与修正清理
        {
            IdeProjectDoc draft;
            const std::string path = fs_path_to_utf8(tmp / "pending_source.e");
            const std::string hdr = ".程序集 程序集1\n\n.子程序 _启动子程序, 整数型\n\n";
            const std::string src = hdr +
                "' 保留注释\n.如果 (编辑框1.内容 ＝ “txt”)\n    未完成调用 (“中文🙂”\n.否则\n    返回 (1)\n.如果结束\n"
                ".判断开始 (尚未声明)\n    返回 (2)\n.判断结束\n返回 (0)\n";
            CodeCommitResult cr;
            auto pending = [](const IdeProjectDoc& d) {
                return d.raw.program.handlers.size() == 1 ? count_pending_statements(d.raw.program.handlers[0]) : size_t{};
            };
            auto roundtrip = [&](std::string_view code) {
                IdeProjectDoc opened;
                if (!commit_assembly_source(draft.raw, 0, code, sdk, cr, StatementPolicy::PreservePending) ||
                    !save_project_to_file(draft, path, ferr, sopt) ||
                    !load_project_from_file(path, "", opened, ferr)) return false;
                draft = std::move(opened);
                return true;
            };
            bool ok = create_new_project(ProjectTemplateKind::WinConsole, "未完成语句", {}, draft) &&
                !commit_assembly_source(draft.raw, 0, src, sdk, cr) &&
                roundtrip(src) && pending(draft) == 3;
            const std::string fmt = ec::core::format_assembly_source(draft.raw, 0, &sdk);
            ok = ok && fmt.contains("未完成调用 (“中文🙂”") && fmt.contains(".判断开始 (尚未声明)") &&
                roundtrip(fmt) && pending(draft) == 3 &&
                !commit_assembly_source(draft.raw, 0, fmt, sdk, cr) &&
                roundtrip(hdr + ".如果真 (真)\n    返回 (1)\n") && pending(draft) == 2 &&
                !ec::core::format_assembly_source(draft.raw, 0, &sdk).contains("如果真结束") &&
                !commit_assembly_source(draft.raw, 0, hdr + ".局部变量 临时, 无此类型\n", sdk, cr, StatementPolicy::PreservePending) &&
                roundtrip(hdr + "返回 (0)\n") && pending(draft) == 0;
            req(ok, "未完成语句保留、二次往返、声明校验与修正清除");
        }

        // 选择夹（0x00020015）子组件列表中的 0 分页分隔符在同步与保存重载后保持不变
        {
            IdeProjectDoc tdoc = fdoc;
            auto& form = tdoc.raw.resource.forms[0];
            constexpr uint32_t kTab = 0x16010010u, kC1 = 0x16010011u, kC2 = 0x16010012u, kC3 = 0x16010013u, kC4 = 0x16010014u;
            eobjparse::sections::FormUnit tab{};
            tab.id = kTab; tab.dataType = 0x00020015u; tab.name = "选择夹1"; tab.parent = form.units[0].id;
            tab.width = 200; tab.height = 160; tab.flags = 1u; tab.complete = true;
            tab.childIds = {kC1, 0u, kC2, 0u, kC3};
            form.units.push_back(tab);
            for (auto [id, nm] : std::initializer_list<std::pair<uint32_t, const char*>>{{kC1, "页0"}, {kC2, "页1"}, {kC3, "页2"}}) {
                eobjparse::sections::FormUnit cu{};
                cu.id = id; cu.dataType = 0x00020004u; cu.name = nm; cu.parent = kTab;
                cu.width = 80; cu.height = 24; cu.flags = 1u; cu.complete = true;
                form.units.push_back(cu);
            }
            std::vector<FormUnitSnapshot> ts;
            for (const auto& u : form.units) {
                if (u.id == kC2) continue;
                ts.push_back({u.id, u.dataType, u.parent, u.name, u.left, u.top, u.width, u.height});
            }
            ts.push_back({kC4, 0x00020004u, kTab, "页2新增", 0, 0, 80, 24});
            const std::string tpath = fs_path_to_utf8(tmp / "tab_sep.e");
            IdeProjectDoc re;
            std::vector<uint32_t> got;
            const bool ok = sync_form_units_to_project(tdoc, 0, ts, ferr) &&
                save_project_to_file(tdoc, tpath, ferr, sopt) && load_project_from_file(tpath, "", re, ferr);
            for (const auto& u : re.raw.resource.forms[0].units) {
                if (u.id == kTab) { got = u.childIds; break; }
            }
            req(ok && got == std::vector<uint32_t>{kC1, 0u, 0u, kC3, kC4}, "选择夹分页分隔符 0 同步与保存重载保留");
        }

        // GBK/UTF-8 升级、损坏字面量拒绝、升级前原件备份保护
        {
            freloaded.raw.userInfo.programName = "升级UTF8工程🚀";
            const std::string u8_path = fs_path_to_utf8(tmp / "upgraded_utf8.e");
            SaveProjectOptions uopt; uopt.upgrade_to_utf8 = true; uopt.verify_roundtrip = true;
            IdeProjectDoc u8_re;
            bool ok = utf8_lossless_in_gbk("纯中文GBK_123") && !utf8_lossless_in_gbk("非GBK🚀𠮷") &&
                project_has_non_gbk_text(freloaded.raw) &&
                save_project_to_file(freloaded, u8_path, ferr, uopt) &&
                load_project_from_file(u8_path, "", u8_re, ferr) &&
                u8_re.raw.Charset() == eobjparse::text::Charset::Utf8 &&
                u8_re.raw.userInfo.programName == "升级UTF8工程🚀";

            auto broken = fdoc.raw;
            broken.systemInfo.charset = eobjparse::text::Charset::Gbk;
            auto& bh = broken.program.handlers.emplace_back();
            bh.name = "损坏子程序";
            const auto trunc_tok = static_cast<eobjparse::u8>(eobjparse::program::Token::TextLiteral);
            bh.code.statements.append(&trunc_tok, 1);
            std::string terr;
            ok = ok && !eobjparse::UpgradeProjectToUtf8(broken, &terr) &&
                broken.Charset() == eobjparse::text::Charset::Gbk && terr.contains("损坏子程序");

            const fs::path leg = tmp / "legacy_encoding.e", leg_bak = tmp / "legacy_encoding.e.before-utf8.bak";
            const std::string leg_u8 = fs_path_to_utf8(leg);
            eobjparse::WriteProjectOptions lw; lw.targetCharset = eobjparse::text::Charset::Gbk;
            const auto lbytes = eobjparse::WriteProjectBytes(fdoc.raw, lw);
            write_test_file(leg, {reinterpret_cast<const char*>(lbytes.data()), lbytes.size()});
            write_test_file(leg_bak, "earlier backup");
            const std::string lhash = ec::platform::sha256_file_hex(leg_u8);
            IdeProjectDoc ldoc; LoadProjectInfo linfo;
            uopt.original_backup_suffix = ".before-utf8.bak";
            ok = ok && load_project_from_file(leg_u8, "", ldoc, ferr, &linfo) && linfo.upgraded_from_gbk &&
                !save_project_to_file(ldoc, leg_u8, ferr, uopt) && ec::platform::sha256_file_hex(leg_u8) == lhash;
            fs::remove(leg_bak, ec);
            ok = ok && save_project_to_file(ldoc, leg_u8, ferr, uopt) &&
                load_project_from_file(leg_u8, "", ldoc, ferr, &linfo) && !linfo.upgraded_from_gbk &&
                ec::platform::sha256_file_hex(fs_path_to_utf8(leg_bak)) == lhash;
            req(ok, "UTF-8 升级、损坏字面量拦截与原件备份保护");
        }

        // 语句索引缺失检测与确认修复（保持原编码与语句字节不变）
        {
            IdeProjectDoc rfix;
            bool ok = create_new_project(ProjectTemplateKind::WinConsole, "索引修复", {}, rfix);
            rfix.raw.systemInfo.charset = eobjparse::text::Charset::Gbk;
            auto& code = rfix.raw.program.handlers[0].code;
            const auto orig_stmts = code.statements;
            code.statementOffsets.clear();
            const fs::path rpath = tmp / "repair_idx.e";
            const std::string ru8 = fs_path_to_utf8(rpath);
            const auto raw = eobjparse::WriteProjectBytes(rfix.raw);
            write_test_file(rpath, {reinterpret_cast<const char*>(raw.data()), raw.size()});
            const std::string hash = ec::platform::sha256_file_hex(ru8);
            IdeProjectDoc rdoc; SaveProjectStats rst;
            ok = ok && load_project_from_file(ru8, "", rdoc, ferr) && rdoc.source_statement_issues.size() == 1 &&
                ec::platform::sha256_file_hex(ru8) == hash &&
                repair_and_save_source_statement_indices(rdoc, ferr, rst) &&
                rdoc.source_statement_issues.empty() && rst.backup_written &&
                ec::platform::sha256_file_hex(rst.backup_path_utf8) == hash;
            const auto rep = eobjparse::LoadProjectFile(rpath);
            req(ok && rep && rep->Charset() == eobjparse::text::Charset::Gbk &&
                    eobjparse::sections::CheckSourceStatementIndices(rep->program).empty() &&
                    std::ranges::equal(rep->program.handlers[0].code.statements, orig_stmts),
                "语句索引修复保留原编码、语句字节与精确备份");
        }

        // WTLE 加密 .e 解锁、错误密码检测与修改回存保持加密
        {
            IdeProjectDoc enc_doc, dec1, dec2;
            bool ok = create_new_project(ProjectTemplateKind::WinConsole, "加密测试", {}, enc_doc);
            const auto plain = eobjparse::WriteProjectBytes(enc_doc.raw);
            const std::string pw_u8 = "秘钥123", pw_gbk = eobjparse::text::Utf8ToGbk(pw_u8);
            const auto enc = eobjparse::crypto::ProtectSource(
                plain, std::span<const eobjparse::u8>(reinterpret_cast<const eobjparse::u8*>(pw_gbk.data()), pw_gbk.size()));
            const std::string ep = fs_path_to_utf8(tmp / "protected_src.e");
            write_test_file(tmp / "protected_src.e", {reinterpret_cast<const char*>(enc.data()), enc.size()});
            LoadProjectInfo i_empty, i_bad, i_ok, i_re;
            ok = ok && !load_project_from_file(ep, "", dec1, ferr, &i_empty) && i_empty.needs_password && i_empty.was_encrypted &&
                !load_project_from_file(ep, "wrong", dec1, ferr, &i_bad) && i_bad.wrong_password &&
                load_project_from_file(ep, pw_u8, dec1, ferr, &i_ok) && dec1.source_password == pw_u8;
            dec1.raw.userInfo.programName = "加密测试_改";
            ok = ok && save_project_to_file(dec1, ep, ferr, sopt) &&
                !load_project_from_file(ep, "", dec2, ferr, &i_re) && i_re.needs_password &&
                load_project_from_file(ep, pw_u8, dec2, ferr, &i_ok) && dec2.raw.userInfo.programName == "加密测试_改";
            req(ok, "WTLE 加密 .e 密码校验与修改回存保持加密");
        }
    }

    // 工程树重命名/删除 + 真实 .ec 模块发布/检查/引用/重定位/移除/继续公开/刷新 + 图片声音二进制资源
    {
        IdeProjectDoc tdoc, tre;
        std::string terr, nf;
        size_t f0a = 0, nfi = 0, nai = 0; bool f0c = false, f1c = false;
        bool ok = create_new_project(ProjectTemplateKind::WinForm, "树结构", {}, tdoc) &&
            !delete_form(tdoc.raw, 0, terr) &&
            ensure_form_assembly(tdoc.raw, 0, f0a, &f0c) && f0c &&
            insert_new_form(tdoc.raw, nf, nfi, nai) && nfi == 1 && nai == std::string::npos;
        (void)insert_new_assembly(tdoc.raw, false, "业务程序集");
        (void)insert_new_assembly(tdoc.raw, true, "数据模型");
        ok = ok && rename_form(tdoc.raw, 0, "主登录窗", terr) && tdoc.raw.program.assemblies[0].name == "窗口程序集_主登录窗" &&
            rename_form(tdoc.raw, 1, "临时窗口", terr) && tdoc.raw.resource.forms[1].record.assemblyId == 0u &&
            ensure_form_assembly(tdoc.raw, 1, nai, &f1c) && tdoc.raw.program.assemblies[nai].name == "窗口程序集_临时窗口" &&
            insert_new_subprogram(tdoc.raw, nai, "_临时窗口_创建完毕") != 0u &&
            rename_form(tdoc.raw, 1, "关于窗口", terr) && tdoc.raw.program.assemblies[nai].name == "窗口程序集_关于窗口";
        const size_t h_before = tdoc.raw.program.handlers.size();
        const std::string tp = fs_path_to_utf8(tmp / "tree_mutated.e");
        ok = ok && delete_form(tdoc.raw, 1, terr) && tdoc.raw.resource.forms.size() == 1u &&
            tdoc.raw.program.handlers.size() < h_before &&
            save_project_to_file(tdoc, tp, terr) && load_project_from_file(tp, "", tre, terr) &&
            tre.raw.resource.forms[0].name == "主登录窗";
        req(ok, "窗口与程序集重命名、删除联动与唯一窗口保护");

        // .ec 模块发布（明文 + 加密）、符号检查、引用/去重/重定位/移除
        IdeProjectDoc mod;
        CodeCommitResult mc1, mc2, mc3, mc4;
        bool mok = create_new_project(ProjectTemplateKind::WinModule, "核心工具模块", {}, mod);
        mod.raw.userInfo.major = 2; mod.raw.userInfo.minor = 3; mod.raw.userInfo.author = "自检作者";
        mok = mok &&
            commit_constants_source(mod.raw, edk::ids::ResourceKind::Constant, ".版本 2\n.常量 模块圆周率, 3.14, 公开\n.常量 私有常量, 1\n", mc1) &&
            commit_datatypes_source(mod.raw, ".版本 2\n.数据类型 二维点, 公开\n    .成员 X, 整数型\n.数据类型 私有结构\n    .成员 M, 整数型\n", sdk, mc2) &&
            commit_assembly_source(mod.raw, 0, ".版本 2\n.程序集 工具集\n.子程序 模块求距, 整数型, 公开\n.参数 甲, 整数型\n返回 (甲)\n.子程序 内部, 整数型\n返回 (0)\n", sdk, mc3);
        const size_t ci = insert_new_assembly(mod.raw, true, "几何器");
        mok = mok && commit_assembly_source(mod.raw, ci, ".版本 2\n.类 几何器, , 公开\n.子程序 面积, 整数型, 公开\n返回 (1)\n", sdk, mc4);
        eobjparse::PublishModuleOptions po, eo;
        po.stripUserInfoAuthor = eo.stripUserInfoAuthor = false;
        eo.protectWithPassword = true; eo.passwordUtf8 = "ec_pass_99"; eo.hintUtf8 = "测试提示";
        auto pb = eobjparse::PublishModuleArchive(mod.raw, po);
        auto eb = eobjparse::PublishModuleArchive(mod.raw, eo);
        const fs::path p_ec = tmp / "core_tools.ec", e_ec = tmp / "core_tools_enc.ec", m_ec = tmp / "core_tools_moved.ec";
        if (pb && eb) {
            write_test_file(p_ec, {reinterpret_cast<const char*>(pb->data()), pb->size()});
            write_test_file(e_ec, {reinterpret_cast<const char*>(eb->data()), eb->size()});
            fs::copy_file(p_ec, m_ec, fs::copy_options::overwrite_existing, ec);
        }
        const std::string pu8 = fs_path_to_utf8(p_ec), eu8 = fs_path_to_utf8(e_ec), mu8 = fs_path_to_utf8(m_ec);
        EcModuleSummary s_miss, s_pl, s_np, s_bp, s_ok;
        std::string merr;
        mok = mok && pb && eb &&
            !inspect_ec_module_file(fs_path_to_utf8(tmp / "absent.ec"), "", s_miss, merr) && !s_miss.file_exists &&
            inspect_ec_module_file(pu8, "", s_pl, merr) && s_pl.name == "核心工具模块" && s_pl.version == "2.3" &&
            s_pl.public_subs.size() == 1 && s_pl.public_classes.size() == 1 && s_pl.public_types.size() == 1 && s_pl.public_consts.size() == 1 &&
            !inspect_ec_module_file(eu8, "", s_np, merr) && s_np.needs_password && s_np.password_hint == "测试提示" &&
            !inspect_ec_module_file(eu8, "bad", s_bp, merr) && s_bp.wrong_password &&
            inspect_ec_module_file(eu8, "ec_pass_99", s_ok, merr) && s_ok.loaded;

        IdeProjectDoc h0, h1, h2, h3, h4;
        const std::string he = fs_path_to_utf8(tmp / "mod_host.e");
        mok = mok && create_new_project(ProjectTemplateKind::WinConsole, "模块宿主", {}, h0) &&
            save_project_to_file(h0, he, merr) && load_project_from_file(he, "", h1, merr) &&
            add_module_reference(h1.raw, pu8, "", merr) && !add_module_reference(h1.raw, pu8, "", merr) &&
            save_project_to_file(h1, he, merr) && load_project_from_file(he, "", h2, merr) &&
            h2.raw.moduleRecords.modules.size() == 1 && h2.raw.moduleRecords2.countMatchesPrimary &&
            !relocate_module_reference(h2.raw, 0, fs_path_to_utf8(tmp / "nope.ec"), merr) &&
            relocate_module_reference(h2.raw, 0, mu8, merr) &&
            save_project_to_file(h2, he, merr) && load_project_from_file(he, "", h3, merr) &&
            h3.raw.moduleRecords.modules[0].path == mu8 &&
            remove_module_reference(h3.raw, 0, merr) && save_project_to_file(h3, he, merr) &&
            load_project_from_file(he, "", h4, merr) && h4.raw.moduleRecords.modules.empty();
        req(mok, "真实 .ec 模块发布、加密检查、引用去重、重定位与移除往返");

        // 图片、声音与任意二进制资源格式探测、4字节长度前缀编码、表提交与 CRUD 往返
        static constexpr uint8_t kPng[]  = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 1};
        static constexpr uint8_t kJpg[]  = {0xFF, 0xD8, 0xFF, 0xE0, 0};
        static constexpr uint8_t kWebp[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
        static constexpr uint8_t kWav[]  = {'R', 'I', 'F', 'F', 0x24, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
        static constexpr uint8_t kMp3[]  = {'I', 'D', '3', 3, 0};
        static constexpr uint8_t kBin[]  = {0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02};
        IdeProjectDoc rdoc, r1, r2;
        uint32_t pid = 0, sid = 0, bid = 0, did = 0, pid2 = 0;
        std::string rerr;
        BinaryResourceItem pic{0, edk::ids::ResourceKind::Picture, "应用图标", "PNG图", true, {kPng, kPng + sizeof(kPng)}};
        BinaryResourceItem snd{0, edk::ids::ResourceKind::Sound, "按键音", "WAV音", false, {kWav, kWav + sizeof(kWav)}};
        BinaryResourceItem rawbin{0, edk::ids::ResourceKind::Picture, "配置包", "任意二进制", false, {kBin, kBin + sizeof(kBin)}};
        const std::string rp = fs_path_to_utf8(tmp / "binary_res.e");
        bool rok = std::strcmp(detect_binary_resource_format(kPng, sizeof(kPng), edk::ids::ResourceKind::Picture), "PNG") == 0 &&
            std::strcmp(detect_binary_resource_format(kJpg, sizeof(kJpg), edk::ids::ResourceKind::Picture), "JPEG") == 0 &&
            std::strcmp(detect_binary_resource_format(kWebp, sizeof(kWebp), edk::ids::ResourceKind::Picture), "WEBP") == 0 &&
            std::strcmp(detect_binary_resource_format(kWav, sizeof(kWav), edk::ids::ResourceKind::Sound), "WAV") == 0 &&
            std::strcmp(detect_binary_resource_format(kMp3, sizeof(kMp3), edk::ids::ResourceKind::Sound), "MP3") == 0 &&
            std::strcmp(detect_binary_resource_format(kBin, sizeof(kBin), edk::ids::ResourceKind::Picture), "二进制数据") == 0 &&
            create_new_project(ProjectTemplateKind::WinForm, "资源自检", {}, rdoc) &&
            upsert_binary_resource(rdoc.raw, pic, pid, rerr) && !upsert_binary_resource(rdoc.raw, pic, did, rerr) &&
            upsert_binary_resource(rdoc.raw, snd, sid, rerr) && pid != sid &&
            upsert_binary_resource(rdoc.raw, rawbin, bid, rerr) && bid != pid && bid != sid;
        // 跨类型重名拦截（声音名不可与图片名冲突）
        BinaryResourceItem dup_cross{0, edk::ids::ResourceKind::Sound, "应用图标", "", false, {kWav, kWav + sizeof(kWav)}};
        rok = rok && !upsert_binary_resource(rdoc.raw, dup_cross, did, rerr);
        pic.id = pid; pic.data.push_back(0xABu); pic.remark = "更新";
        // 统一对话框编辑声音资源时传入 Picture kind 仍应保留原 0x38 Sound 类型与 ID
        BinaryResourceItem snd_edit = snd;
        snd_edit.id = sid; snd_edit.kind = edk::ids::ResourceKind::Picture; snd_edit.remark = "新备注";
        uint32_t sid2 = 0;
        rok = rok && upsert_binary_resource(rdoc.raw, pic, pid2, rerr) && pid2 == pid &&
            upsert_binary_resource(rdoc.raw, snd_edit, sid2, rerr) && sid2 == sid &&
            save_project_to_file(rdoc, rp, rerr) && load_project_from_file(rp, "", r1, rerr);
        const auto pics = list_binary_resources(r1.raw, edk::ids::ResourceKind::Picture);
        const auto snds = list_binary_resources(r1.raw, edk::ids::ResourceKind::Sound);
        const auto all_res = list_all_binary_resources(r1.raw);
        bool raw_prefix_ok = false;
        for (const auto& c : r1.raw.resource.constants) {
            if (c.id == pid) {
                raw_prefix_ok = (c.rawValue.size() == pic.data.size() + 4u) &&
                                (eobjparse::ReadU32At(c.rawValue, 0u) == pic.data.size());
            }
        }
        // 资源表格式化同时输出图片与声音且显示纯载荷字节数；commit_resources_source 改名保留载荷与 0x28/0x38 ID
        const std::string rsrc = ec::core::format_resources_source(r1.raw);
        rok = rok && raw_prefix_ok && pics.size() == 2 && all_res.size() == 3 &&
            pics[0].data == pic.data && pics[0].remark == "更新" &&
            pics[1].data == rawbin.data &&
            snds.size() == 1 && snds[0].data == snd.data && snds[0].remark == "新备注" &&
            rsrc.find(".图片资源 应用图标, " + std::to_string(pic.data.size())) != std::string::npos &&
            rsrc.find(".声音资源 按键音, " + std::to_string(snd.data.size())) != std::string::npos;
        {
            std::string renamed_src = rsrc;
            const size_t pos = renamed_src.find("按键音");
            if (pos != std::string::npos) renamed_src.replace(pos, std::strlen("按键音"), "点击音效");
            CodeCommitResult rcr;
            rok = rok && commit_resources_source(r1.raw, renamed_src, rcr) && rcr.ok;
            const auto snds_after = list_binary_resources(r1.raw, edk::ids::ResourceKind::Sound);
            rok = rok && snds_after.size() == 1 && snds_after[0].id == sid &&
                snds_after[0].name == "点击音效" && snds_after[0].data == snd.data;
        }
        rok = rok &&
            delete_binary_resource(r1.raw, pid, rerr) && !delete_binary_resource(r1.raw, pid, rerr) &&
            delete_binary_resource(r1.raw, bid, rerr) &&
            save_project_to_file(r1, rp, rerr) && load_project_from_file(rp, "", r2, rerr) &&
            list_binary_resources(r2.raw, edk::ids::ResourceKind::Picture).empty() &&
            list_binary_resources(r2.raw, edk::ids::ResourceKind::Sound).size() == 1;
        req(rok, "图片/声音/任意二进制资源魔数探测、4字节长度前缀、表提交与增删改往返");
    }

    // UniversalApp 常量编辑破坏布局/删样式返回 E6005 且不污染工程，且不隐式解析 Win32 窗口方法
    {
        CoreLibraryMeta rt; rt.guid = edk::abi::kErtLibraryGuid; rt.major_ver = 1;
        IdeProjectDoc udoc;
        bool ok = create_new_project(ProjectTemplateKind::UniversalApp, "全平台校验", rt, udoc) &&
            udoc.raw.resource.constants.size() == 2u;
        udoc.raw.resource.constants[0].decodedValue.text =
            R"({"version":1,"window":{"title":"主界面","width":480,"height":320,"children":[{"type":"button","name":"按钮1","rect":[12,12,96,32]}]}})";
        udoc.raw.resource.constants[0].rawValue = eobjparse::sections::EncodeConstantValue(
            udoc.raw.resource.constants[0].decodedValue, udoc.raw.Charset());
        ok = ok && sync_universal_form(udoc.raw, 0, sdk) && udoc.raw.resource.forms[0].units.size() == 2u;
        const std::string c0 = udoc.raw.resource.constants[0].name, c1 = udoc.raw.resource.constants[1].name;
        const std::string orig_layout = udoc.raw.resource.constants[0].decodedValue.text;
        const uint32_t orig_alloc = udoc.raw.program.allocatedId;

        CodeCommitResult cr1, cr2, cr3, cr4;
        const std::string bad_json = ".版本 2\n.常量 " + c0 + ", \"{bad\"\n.常量 " + c1 + ", \"\"\n";
        ok = ok && !commit_constants_source(udoc.raw, edk::ids::ResourceKind::Constant, bad_json, cr1, &sdk) &&
            !cr1.ok && has_commit_error_code(cr1, "E6005") &&
            udoc.raw.program.allocatedId == orig_alloc && udoc.raw.resource.constants[0].decodedValue.text == orig_layout;

        const std::string valid_fmt = ec::core::format_constants_source(udoc.raw, edk::ids::ResourceKind::Constant);
        std::string no_style;
        for (size_t s = 0; s <= valid_fmt.size(); ) {
            const size_t nl = valid_fmt.find('\n', s);
            const std::string_view ln = nl == std::string::npos ? std::string_view(valid_fmt).substr(s)
                                                                : std::string_view(valid_fmt).substr(s, nl - s);
            if (!ln.contains(c1)) { no_style.append(ln); if (nl != std::string::npos) no_style.push_back('\n'); }
            if (nl == std::string::npos) break;
            s = nl + 1;
        }
        ok = ok && !commit_constants_source(udoc.raw, edk::ids::ResourceKind::Constant, no_style, cr2, &sdk) &&
            has_commit_error_code(cr2, "E6005") && udoc.raw.resource.constants.size() == 2u &&
            commit_constants_source(udoc.raw, edk::ids::ResourceKind::Constant, valid_fmt + ".常量 业务配置, 99, 公开\n", cr3, &sdk) &&
            cr3.ok && udoc.raw.resource.constants.size() == 3u &&
            !commit_assembly_source(udoc.raw, 0, ".程序集 窗口程序集_主界面\n.子程序 _主界面_创建完毕\n取窗口句柄 ()\n", sdk, cr4);
        req(ok, "UniversalApp 常量回滚(E6005)与禁用隐式 Win32 方法");
    }

    // 程序树程序集可见性：保留用户无基类类模块，隐藏模块声明桩、__HIDDEN_TEMP_MOD__ 与隐藏类壳
    {
        IdeProjectDoc pdoc;
        (void)create_new_project(ProjectTemplateKind::WinConsole, "可见性", {}, pdoc);
        const size_t u_cls = insert_new_assembly(pdoc.raw, true, "用户类");
        auto push = [&](uint32_t id, const char* nm, uint32_t base, uint32_t cf) {
            eobjparse::sections::Assembly a; a.id = id; a.name = nm; a.baseClass = base; a.classFlags = cf;
            pdoc.raw.program.assemblies.push_back(a);
            return pdoc.raw.program.assemblies.size() - 1;
        };
        const size_t u_ff  = push(allocate_project_id(pdoc.raw, 0x49000000u), "用户公开类", 0xFFFFFFFFu, 1u);
        const size_t h_tmp = push(allocate_project_id(pdoc.raw, edk::ids::kKindAssembly), "__HIDDEN_TEMP_MOD__", 0u, 0u);
        const size_t h_sh  = push(allocate_project_id(pdoc.raw, 0x49000000u), "隐藏类壳", 0u, 2u);
        const size_t m_cls = push(0x49020100u, "模块类", pdoc.raw.program.assemblies[u_cls].id, 0u);
        const size_t m_a   = push(0x09020200u, "模块集1", 0u, 0u);
        const size_t m_b   = push(0x09030555u, "模块集2", 0u, 0u);
        eobjparse::sections::ModuleRecord mr; mr.name = "示例模块";
        mr.ranges.push_back({0x49020100u, 1u}); mr.ranges.push_back({0x09020200u, 2u});
        pdoc.raw.moduleRecords.present = true; pdoc.raw.moduleRecords.modules.push_back(mr);
        const auto vis = compute_program_tree_assembly_visibility(pdoc.raw);
        req(vis.size() == pdoc.raw.program.assemblies.size() &&
                vis[0] == 1 && vis[u_cls] == 1 && vis[u_ff] == 1 &&
                vis[h_tmp] == 0 && vis[h_sh] == 0 && vis[m_cls] == 0 && vis[m_a] == 0 && vis[m_b] == 0,
            "程序树可见性保留用户类并隐藏模块桩与隐藏类壳");
    }

    // 程序配置元数据（ICO/备注/调试参数/插件/AuxInfo3/UTF-8 加密 .ec）+ 模块密码/继续公开/磁盘刷新
    {
        std::vector<uint8_t> ico(62u, 0u);
        ico[2] = 1; ico[4] = 1; ico[6] = 16; ico[7] = 16; ico[14] = 40; ico[18] = 22; ico[22] = 40;
        const fs::path ico_p = tmp / "pc_icon.ico";
        write_test_file(ico_p, {reinterpret_cast<const char*>(ico.data()), ico.size()});

        IdeProjectDoc pdoc, pre;
        eobjparse::bytes loaded_ico;
        std::string err, desc, rem;
        bool ok = create_new_project(ProjectTemplateKind::WinDll, "程序配置", {}, pdoc) &&
            load_project_icon_from_file(fs_path_to_utf8(ico_p), loaded_ico, err) &&
            format_project_icon_summary(loaded_ico).contains("1 帧");
        pdoc.raw.userInfo.programDescription = join_program_description_and_remark("主描述", "DLL备注");
        pdoc.raw.userInfo.compilerPlugin = "myplugin";
        pdoc.raw.userInfo.exportPublicClassMethods = true; pdoc.raw.userInfo.exportPublicClassMethodsRaw = 1;
        pdoc.raw.program.programIcon = loaded_ico; pdoc.raw.program.debugCommand = "--port=8080";
        const std::string pp = fs_path_to_utf8(tmp / "pc_meta.e");
        ok = ok && save_project_to_file(pdoc, pp, err) && load_project_from_file(pp, "", pre, err);
        split_program_description_and_remark(pre.raw.userInfo.programDescription, desc, rem);
        req(ok && desc == "主描述" && rem == "DLL备注" &&
                pre.raw.program.programIcon.size() == loaded_ico.size() &&
                std::memcmp(pre.raw.program.programIcon.data(), loaded_ico.data(), loaded_ico.size()) == 0 &&
                pre.raw.program.debugCommand == "--port=8080" && pre.raw.userInfo.compilerPlugin == "myplugin" &&
                pre.raw.userInfo.exportPublicClassMethods,
            "程序配置图标、备注、调试参数、插件与导出选项往返");

        // AuxInfo3 编译密码 + UTF-8 受保护 .ec 中文密码/提示无乱码
        IdeProjectDoc mdoc, mre, uec, uec_re;
        LoadProjectInfo einfo{};
        const std::string mp = fs_path_to_utf8(tmp / "mod_aux3.e"), up = fs_path_to_utf8(tmp / "utf8_mod.ec");
        bool aok = create_new_project(ProjectTemplateKind::WinModule, "模块加密", {}, mdoc) &&
            apply_module_protection_change(mdoc.raw, "", "ModKey", "ModKey", true, "密码提示", err) &&
            save_project_to_file(mdoc, mp, err) && load_project_from_file(mp, "", mre, err) &&
            mre.raw.auxInfo3.password == "ModKey" && mre.raw.auxInfo3.hint == "密码提示" &&
            create_new_project(ProjectTemplateKind::WinModule, "UTF8模块", {}, uec);
        uec.raw.systemInfo.charset = eobjparse::text::Charset::Utf8;
        uec.raw.protectedModule = uec.raw.wasEncrypted = true;
        uec.source_password = "模块中文密钥"; uec.raw.modulePasswordHint = "中文提示";
        aok = aok && save_project_to_file(uec, up, err) &&
            load_project_from_file(up, "模块中文密钥", uec_re, err, &einfo) &&
            einfo.was_encrypted && einfo.password_hint == "中文提示";
        req(aok, "AuxInfo3 编译密码与 UTF-8 加密 .ec 中文密码提示往返");

        // 会话密码优先级 + ModuleRecord::flags&1 继续公开往返 + refresh_module_reference 磁盘变更
        IdeProjectDoc mod, host, rt1, rt2;
        const std::string ec_p = fs_path_to_utf8(tmp / "ab_enc_mod.ec"), h_p = fs_path_to_utf8(tmp / "ab_host.e");
        bool ab = create_new_project(ProjectTemplateKind::WinModule, "加密模块V1", {}, mod);
        mod.raw.systemInfo.fileType = eobjparse::sections::FileType::Module;
        mod.raw.systemInfo.charset = eobjparse::text::Charset::Utf8;
        mod.raw.protectedModule = mod.raw.wasEncrypted = true;
        mod.source_password = "EcSecret";
        ab = ab && save_project_to_file(mod, ec_p, err) &&
            create_new_project(ProjectTemplateKind::WinConsole, "宿主", {}, host) &&
            add_module_reference(host.raw, ec_p, "EcSecret", err) &&
            resolve_build_password(host).empty();
        host.source_password = "SrcPw";
        ab = ab && resolve_build_password(host) == "SrcPw";
        remember_module_password(host, ec_p, "EcSecret");
        std::string slash = ec_p; std::replace(slash.begin(), slash.end(), '\\', '/');
        ab = ab && lookup_module_password(host, slash) == "EcSecret" && resolve_build_password(host) == "EcSecret";
        host.module_passwords.clear(); host.module_passwords["other_mod"] = "Stale";
        ab = ab && resolve_build_password(host) == "SrcPw";
        host.module_passwords.clear(); host.module_passwords["ab_enc_mod"] = "StemPw";
        ab = ab && resolve_build_password(host) == "StemPw";

        host.source_password.clear(); host.module_passwords.clear();
        remember_module_password(host, ec_p, "EcSecret");
        ab = ab && save_project_to_file(host, h_p, err) && !set_module_reexport(host, 99u, true, &err) &&
            set_module_reexport(host, 0u, true, &err) && (host.raw.moduleRecords.modules[0].flags & 1u) != 0u &&
            save_project_to_file(host, h_p, err) && load_project_from_file(h_p, "", rt1, err) &&
            (rt1.raw.moduleRecords.modules[0].flags & 1u) != 0u &&
            set_module_reexport(rt1, 0u, false, &err) &&
            save_project_to_file(rt1, h_p, err) && load_project_from_file(h_p, "", rt2, err) &&
            (rt2.raw.moduleRecords.modules[0].flags & 1u) == 0u;
        IdeProjectDoc leg = rt2; leg.raw.moduleRecords.modules[0].legacy = true;
        ab = ab && !set_module_reexport(leg, 0u, true, &err);

        remember_module_password(rt2, ec_p, "EcSecret"); rt2.dirty = false;
        ModuleRefreshResult r_same, r_stale, r_new;
        ab = ab && refresh_module_reference(rt2, 0u, "", r_same, err) && !r_same.changed && !rt2.dirty;
        mod.raw.userInfo.programName = "加密模块V2"; mod.source_password = "EcNewPw";
        ab = ab && save_project_to_file(mod, ec_p, err) &&
            !refresh_module_reference(rt2, 0u, "", r_stale, err) && r_stale.wrong_password &&
            lookup_module_password(rt2, ec_p).empty() &&
            refresh_module_reference(rt2, 0u, "EcNewPw", r_new, err) && r_new.changed &&
            rt2.raw.moduleRecords.modules[0].name == "加密模块V2" &&
            lookup_module_password(rt2, ec_p) == "EcNewPw";
        req(ab, "加密模块密码优先级、继续公开标志往返与磁盘刷新");

        // 多加密模块独立密码映射 + --module-password CLI 参数拼接
        IdeProjectDoc mod2, multi_host;
        const std::string ec_p2 = fs_path_to_utf8(tmp / "ab_enc_mod2.ec");
        bool mp_ok = create_new_project(ProjectTemplateKind::WinModule, "加密模块B", {}, mod2);
        mod2.raw.systemInfo.fileType = eobjparse::sections::FileType::Module;
        mod2.raw.systemInfo.charset = eobjparse::text::Charset::Utf8;
        mod2.raw.protectedModule = mod2.raw.wasEncrypted = true;
        mod2.source_password = "SecondPw";
        mp_ok = mp_ok && save_project_to_file(mod2, ec_p2, err) &&
            create_new_project(ProjectTemplateKind::WinConsole, "多加密宿主", {}, multi_host) &&
            add_module_reference(multi_host.raw, ec_p, "EcNewPw", err) &&
            add_module_reference(multi_host.raw, ec_p2, "SecondPw", err);
        remember_module_password(multi_host, ec_p, "EcNewPw");
        remember_module_password(multi_host, ec_p2, "SecondPw");
        const auto mod_pws = resolve_build_module_passwords(multi_host);
        mp_ok = mp_ok && mod_pws.size() == 2u &&
            mod_pws[0].first == "加密模块V2" && mod_pws[0].second == "EcNewPw" &&
            mod_pws[1].first == "加密模块B" && mod_pws[1].second == "SecondPw";
        const auto args = build_easycl_compile_args(
            "snap.e", "orig.e", "out.exe", BuildMode::Static, BuildArch::X64, false, {}, false, nullptr, "", mod_pws);
        size_t mp_flag_count = 0;
        for (size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == "--module-password") ++mp_flag_count;
        }
        mp_ok = mp_ok && mp_flag_count == 2u;
        req(mp_ok, "多加密 .ec 独立密码解析与 --module-password 参数透传");

        // 原生自更新器：STORE + DEFLATE 解压、中文路径覆盖、Zip-Slip 拦截（零 PowerShell）
        {
            auto make_single_zip = [](const fs::path& zpath, const std::string& name,
                                      uint16_t method, const std::vector<uint8_t>& comp,
                                      uint32_t uncomp_sz, uint32_t crc) {
                std::vector<uint8_t> buf;
                auto w16 = [&](uint16_t v) { buf.push_back(v & 0xFFu); buf.push_back((v >> 8) & 0xFFu); };
                auto w32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) buf.push_back((v >> (k * 8)) & 0xFFu); };
                w32(0x04034b50u); w16(20); w16(0x0800u); w16(method); w16(0); w16(0);
                w32(crc); w32(static_cast<uint32_t>(comp.size())); w32(uncomp_sz);
                w16(static_cast<uint16_t>(name.size())); w16(0);
                buf.insert(buf.end(), name.begin(), name.end());
                buf.insert(buf.end(), comp.begin(), comp.end());
                const uint32_t cd_off = static_cast<uint32_t>(buf.size());
                w32(0x02014b50u); w16(20); w16(20); w16(0x0800u); w16(method); w16(0); w16(0);
                w32(crc); w32(static_cast<uint32_t>(comp.size())); w32(uncomp_sz);
                w16(static_cast<uint16_t>(name.size())); w16(0); w16(0); w16(0); w16(0); w32(0); w32(0);
                buf.insert(buf.end(), name.begin(), name.end());
                const uint32_t cd_sz = static_cast<uint32_t>(buf.size()) - cd_off;
                w32(0x06054b50u); w16(0); w16(0); w16(1); w16(1); w32(cd_sz); w32(cd_off); w16(0);
                std::ofstream out(zpath, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            };
            const fs::path upd_stage = tmp / utf8_to_fs_path("更新暂存_中文");
            const fs::path upd_app   = tmp / utf8_to_fs_path("安装目录_中文");
            fs::create_directories(upd_stage, ec);
            fs::create_directories(upd_app / utf8_to_fs_path("子目录"), ec);
            {
                std::ofstream old_f(upd_app / utf8_to_fs_path("子目录/说明.txt"), std::ios::binary | std::ios::trunc);
                old_f << "old";
            }
            const std::string payload = "new-v0.0.27";
            // CRC32("new-v0.0.27") = 0xE7102E3F? 用标准 IEEE 802.3 多项式现场计算，避免硬编码出错
            uint32_t crc = 0xFFFFFFFFu;
            for (unsigned char ch : payload) {
                crc ^= ch;
                for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
            }
            crc ^= 0xFFFFFFFFu;
            make_single_zip(upd_stage / "01_store.zip", "子目录/说明.txt", 0,
                            std::vector<uint8_t>(payload.begin(), payload.end()),
                            static_cast<uint32_t>(payload.size()), crc);
            // 标准 raw DEFLATE 编码 "hello" (5 bytes, CRC32 = 0x3610A686): cb 48 cd c9 c9 07 00
            make_single_zip(upd_stage / "02_deflate.zip", "deflated.txt", 8,
                            {0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x07, 0x00}, 5u, 0x3610A686u);
            std::string ulog, uerr;
            bool uok = ide::core::apply_staged_update_directory(
                fs_path_to_utf8(upd_stage), fs_path_to_utf8(upd_app), ulog, uerr);
            auto read_str = [](const fs::path& p) {
                std::ifstream f(p, std::ios::binary);
                return std::string((std::istreambuf_iterator<char>(f)), {});
            };
            uok = uok &&
                  read_str(upd_app / utf8_to_fs_path("子目录/说明.txt")) == payload &&
                  read_str(upd_app / "deflated.txt") == "hello";
            // Zip-Slip 负向拦截
            const fs::path evil_zip = tmp / "evil_slip.zip";
            make_single_zip(evil_zip, "../escape.txt", 0, {'x'}, 1u, 0x8CD6EA37u);
            std::string slip_err;
            uok = uok && !ide::core::extract_zip_file_native(
                fs_path_to_utf8(evil_zip), fs_path_to_utf8(upd_app), slip_err);
            req(uok, "原生自更新器 STORE/DEFLATE 解压、中文路径原子替换与 Zip-Slip 拦截");
        }
    }

    // 易模块引用全量声明桩同步：公开数据类型/类/方法/子程序/全局/DLL/常量、实时校验/补全/签名/悬停、程序树隐藏、.eproj 不泄漏与移除清理
    {
        IdeProjectDoc mod;
        CodeCommitResult c1, c2, c3, c4, c5, c6;
        const bool mod_init_ok = create_new_project(ProjectTemplateKind::WinModule, "模拟精易模块", {}, mod) &&
            commit_constants_source(mod.raw, edk::ids::ResourceKind::Constant,
                ".版本 2\n.常量 模块标识, \"JY-OK\", 公开\n.常量 私有模块常量, 1\n", c1) &&
            commit_datatypes_source(mod.raw,
                ".版本 2\n.数据类型 精易_模块信息, 公开\n"
                "    .成员 模块名, 文本型\n"
                "    .成员 模块句柄, 整数型\n"
                ".数据类型 私有内部结构\n"
                "    .成员 内部值, 整数型\n", sdk, c2) &&
            commit_globals_source(mod.raw,
                ".版本 2\n.全局变量 模块全局计数, 整数型, 公开\n"
                ".全局变量 私有全局, 整数型\n", sdk, c3) &&
            commit_dll_commands_source(mod.raw,
                ".版本 2\n.DLL命令 模块外部API, 整数型, 公开\n"
                ".DLL库 kernel32.dll\n.DLL入口 GetTickCount\n"
                ".DLL参数 值, 整数型\n", sdk, c4) &&
            commit_assembly_source(mod.raw, 0,
                ".版本 2\n.程序集 进程操作集\n"
                ".子程序 进程_名取ID, 整数型, 公开\n"
                ".参数 进程名, 文本型\n"
                ".参数 是否区分大小写, 逻辑型, 可空\n"
                "返回 (0)\n\n"
                ".子程序 进程_ID取模块, 整数型, 公开\n"
                ".参数 进程ID, 整数型, 可空\n"
                ".参数 模块信息数组, 精易_模块信息, 参考 可空 数组\n"
                "返回 (0)\n\n"
                ".子程序 模块调试输出, , 公开\n"
                ".参数 内容, 通用型\n\n"
                ".子程序 异步可错拉取, 文本型, 公开\n"
                "    .属性 异步, 真\n"
                "    .属性 可错误, 真\n"
                "返回 (\"ok\")\n\n"
                ".子程序 内部辅助, 整数型\n"
                "返回 (0)\n", sdk, c5);
        const size_t mod_cls_idx = insert_new_assembly(mod.raw, true, "类_测试器");
        const bool mod_cls_ok = commit_assembly_source(mod.raw, mod_cls_idx,
            ".版本 2\n.类 类_测试器, , 公开\n"
            ".子程序 取名称, 文本型, 公开\n"
            "返回 (\"ok\")\n"
            ".子程序 私有方法, 整数型\n"
            "返回 (0)\n", sdk, c6);
        req(mod_init_ok && mod_cls_ok, "易模块夹具构建（常量/类型/全局/DLL/子程序/类）");

        eobjparse::PublishModuleOptions pub_opt;
        pub_opt.stripUserInfoAuthor = false;
        auto ec_bytes = eobjparse::PublishModuleArchive(mod.raw, pub_opt);
        const fs::path ec_file = tmp / "mock_jy.ec";
        if (ec_bytes) {
            write_test_file(ec_file, {reinterpret_cast<const char*>(ec_bytes->data()), ec_bytes->size()});
        }
        const std::string ec_u8 = fs_path_to_utf8(ec_file);

        IdeProjectDoc host;
        std::string err;
        const bool add_ok = ec_bytes.has_value() &&
            create_new_project(ProjectTemplateKind::WinConsole, "模块宿主联调", {}, host) &&
            add_module_reference(host.raw, ec_u8, "", err) &&
            host.raw.moduleRecords.modules.size() == 1u &&
            !host.raw.moduleRecords.modules[0].ranges.empty() &&
            host.raw.auxInfo2.present;
        req(add_ok, "易模块引用全量声明桩同步（ranges 与 AuxInfo2 生成）");

        const std::string host_src =
            ".版本 2\n"
            ".程序集 程序集1\n"
            ".程序集变量 pt, 精易_模块信息, , \"0\"\n"
            ".程序集变量 测试对象, 类_测试器\n\n"
            ".子程序 _启动子程序, 整数型\n"
            ".局部变量 进程ID, 整数型\n"
            ".局部变量 mun, 整数型\n"
            ".局部变量 名, 文本型\n\n"
            "进程ID ＝ 进程_名取ID (“QQ.exe”, )\n"
            "mun ＝ 进程_ID取模块 (进程ID, pt)\n"
            "模块调试输出 (mun)\n"
            "名 ＝ pt [1].模块名\n"
            "名 ＝ 测试对象.取名称 ()\n"
            "名 ＝ #模块标识\n"
            "模块全局计数 ＝ 模块外部API (1)\n"
            "返回 (0)\n";
        CodeCommitResult hcr;
        const bool commit_ok = add_ok && commit_assembly_source(host.raw, 0, host_src, sdk, hcr) && hcr.ok &&
            std::none_of(hcr.diagnostics.begin(), hcr.diagnostics.end(),
                         [](const CodeCompileDiagnostic& d) { return d.kind == 0; });
        if (!commit_ok) {
            for (const auto& d : hcr.diagnostics) {
                std::fprintf(stderr, "  [host_commit] L%d %s: %s\n", d.line, d.code.c_str(), d.message.c_str());
            }
        }
        req(commit_ok, "易模块宿主代码提交（精易_模块信息 数组、类方法、常量/全局/DLL）");

        // 实时单行校验：精确复现工单语句均零错误零误警
        const auto* h_asm = &host.raw.program.assemblies[0];
        auto live_ok = [&](std::string_view stmt) {
            const auto d = validate_live_statement(host.raw, h_asm, sdk, host_src, "_启动子程序", stmt);
            if (!d.ok || d.is_warning) {
                std::fprintf(stderr, "  [live_fail] %.*s -> ok=%d warn=%d %s: %s\n",
                    static_cast<int>(stmt.size()), stmt.data(), d.ok ? 1 : 0, d.is_warning ? 1 : 0,
                    d.code.c_str(), d.message.c_str());
            }
            return d.ok && !d.is_warning;
        };
        const bool all_live_ok = commit_ok &&
            live_ok("进程ID ＝ 进程_名取ID (“QQ.exe”, )") &&
            live_ok("mun ＝ 进程_ID取模块 (进程ID, pt)") &&
            live_ok("模块调试输出 (mun)") &&
            live_ok("名 ＝ pt [1].模块名") &&
            live_ok("名 ＝ 测试对象.取名称 ()") &&
            live_ok("名 ＝ #模块标识") &&
            live_ok("模块全局计数 ＝ 模块外部API (1)");
        req(all_live_ok, "易模块实时单行语句校验零错误零误警");

        // 自动补全、参数签名提示与悬停提示（零 __HIDDEN_TEMP_MOD__ 泄漏）
        auto make_creq = [&](std::string_view line, CompletionCellRole role = CompletionCellRole::Statement) {
            CompletionRequest q;
            q.project = &host.raw;
            q.assembly = h_asm;
            q.handler = &host.raw.program.handlers[0];
            q.sdk = &sdk;
            q.live_active_source = host_src;
            q.live_active_sub = "_启动子程序";
            q.line_utf8 = line;
            q.caret_byte = line.size();
            q.role = role;
            q.manual_trigger = true;
            return q;
        };
        const auto r_types = collect_ide_completions(make_creq("精易", CompletionCellRole::TypeDecl));
        const auto r_cls_t = collect_ide_completions(make_creq("类_测试", CompletionCellRole::TypeDecl));
        const auto r_mem   = collect_ide_completions(make_creq("pt [1]."));
        const auto r_cmem  = collect_ide_completions(make_creq("测试对象."));
        const auto r_const = collect_ide_completions(make_creq("#模块"));
        const auto r_sub   = collect_ide_completions(make_creq("进程_"));
        const auto r_glb   = collect_ide_completions(make_creq("模块全局"));
        const auto r_dll   = collect_ide_completions(make_creq("模块外部"));
        const auto sig_mod = resolve_signature_help(make_creq("进程_名取ID (“QQ.exe”, "));
        HoverTipRequest hreq;
        hreq.project = &host.raw; hreq.assembly = h_asm; hreq.handler = &host.raw.program.handlers[0];
        hreq.sdk = &sdk; hreq.live_active_source = host_src; hreq.live_active_sub = "_启动子程序";
        hreq.line_utf8 = "进程ID ＝ 进程_名取ID (“QQ.exe”, )";
        hreq.hover_byte = hreq.line_utf8.find("进程_名取ID");
        const auto tip_sub = resolve_ide_hover_tip(hreq);
        const bool intel_ok = add_ok &&
            has_completion_label(r_types, "精易_模块信息") &&
            has_completion_label(r_cls_t, "类_测试器") &&
            has_completion_label(r_mem, "模块名") && has_completion_label(r_mem, "模块句柄") &&
            has_completion_label(r_cmem, "取名称") &&
            has_completion_label(r_const, "#模块标识") &&
            has_completion_label(r_sub, "进程_名取ID") && has_completion_label(r_sub, "进程_ID取模块") &&
            has_completion_label(r_glb, "模块全局计数") &&
            has_completion_label(r_dll, "模块外部API") &&
            sig_mod.active && sig_mod.active_param == 1 && sig_mod.params.size() == 2u && sig_mod.params[1].optional &&
            tip_sub.active && tip_sub.meta_line.contains("模拟精易模块") &&
            !tip_sub.meta_line.contains("__HIDDEN_TEMP_MOD__");
        if (!intel_ok) {
            std::fprintf(stderr, "  [intel] types=%d cls=%d mem=%d/%d cmem=%d const=%d sub=%d/%d glb=%d dll=%d sig=%d/%d/%zu/%d tip=%d meta='%s'\n",
                has_completion_label(r_types, "精易_模块信息"), has_completion_label(r_cls_t, "类_测试器"),
                has_completion_label(r_mem, "模块名"), has_completion_label(r_mem, "模块句柄"),
                has_completion_label(r_cmem, "取名称"), has_completion_label(r_const, "#模块标识"),
                has_completion_label(r_sub, "进程_名取ID"), has_completion_label(r_sub, "进程_ID取模块"),
                has_completion_label(r_glb, "模块全局计数"), has_completion_label(r_dll, "模块外部API"),
                sig_mod.active, sig_mod.active_param, sig_mod.params.size(),
                (sig_mod.params.size() > 1 ? (sig_mod.params[1].optional ? 1 : 0) : -1),
                tip_sub.active, tip_sub.meta_line.c_str());
        }
        req(intel_ok, "易模块自动补全、参数签名提示与悬停归属展示");

        // 程序树可见性：仅用户程序集可见，模块类桩与 __HIDDEN_TEMP_MOD__ 全隐藏
        const auto vis = compute_program_tree_assembly_visibility(host.raw);
        bool tree_hidden_ok = !vis.empty() && vis[0] == 1u;
        for (size_t i = 1; i < vis.size(); ++i) {
            if (vis[i] != 0u) tree_hidden_ok = false;
        }
        req(tree_hidden_ok, "易模块程序树隐藏模块类桩与容器");

        // .eproj 导出不泄漏模块桩，且从 .eproj 重新加载可恢复完整模块桩并通过编译
        const fs::path ez_dir = tmp / "mock_jy_ez";
        fs::path ez_manifest;
        EzSaveOptions ez_opts;
        ez_opts.write_workspace_state = false;
        ez_opts.write_gitignore = false;
        IdeProjectDoc ez_re;
        const bool ez_ok = save_project_as_ez_dir(host, sdk, ez_dir, ez_opts, err, &ez_manifest) &&
            !fs::exists(ez_dir / "src" / "types.type.ez") &&
            !fs::exists(ez_dir / "src" / "globals.global.ez") &&
            !fs::exists(ez_dir / "src" / "extern.extern.ez") &&
            !fs::exists(ez_dir / "src" / "consts.const.ez") &&
            load_project_from_ez_dir(ez_manifest, sdk, ez_re, nullptr, err) &&
            !ez_re.raw.moduleRecords.modules.empty() &&
            !ez_re.raw.moduleRecords.modules[0].ranges.empty();
        req(ez_ok, "易模块 .eproj 导出不泄漏声明桩且重载恢复");

        // .e 保存/重载 + 旧空 ranges 自动补齐 + refresh 幂等不重复 + remove_module_reference 全量清理
        const std::string host_e = fs_path_to_utf8(tmp / "mock_jy_host.e");
        IdeProjectDoc host_re, legacy_empty, legacy_re;
        auto ranges_equal = [](const std::vector<eobjparse::sections::ModuleIdRange>& a,
                               const std::vector<eobjparse::sections::ModuleIdRange>& b) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) {
                if (a[i].id != b[i].id || a[i].count != b[i].count) return false;
            }
            return true;
        };
        const bool e_rt_ok = save_project_to_file(host, host_e, err) &&
            load_project_from_file(host_e, "", host_re, err) &&
            ranges_equal(host_re.raw.moduleRecords.modules[0].ranges,
                         host.raw.moduleRecords.modules[0].ranges);
        req(e_rt_ok, "易模块 .e 保存重载保持 ranges 一致");

        // 模拟旧版 IDE 产出的空 ranges .e 文件：打开时应自动补全桩，随后 refresh 幂等不重复
        bool legacy_ok = create_new_project(ProjectTemplateKind::WinConsole, "旧空区间宿主", {}, legacy_empty);
        {
            eobjparse::sections::ModuleRecord empty_rec;
            empty_rec.version = 2u;
            empty_rec.name = "模拟精易模块";
            empty_rec.path = ec_u8;
            legacy_empty.raw.moduleRecords.present = true;
            legacy_empty.raw.moduleRecords.modules.push_back(std::move(empty_rec));
            eobjparse::sections::SyncModuleRecords2(legacy_empty.raw.moduleRecords2, 1u);
        }
        const std::string legacy_e = fs_path_to_utf8(tmp / "mock_jy_legacy_empty.e");
        ModuleRefreshResult r_idem;
        legacy_ok = legacy_ok && save_project_to_file(legacy_empty, legacy_e, err) &&
            load_project_from_file(legacy_e, "", legacy_re, err) &&
            !legacy_re.raw.moduleRecords.modules[0].ranges.empty() &&
            resolve_type_name(legacy_re.raw, sdk, "精易_模块信息") != 0u;
        const size_t dt_n_before = legacy_re.raw.program.dataTypes.size();
        const size_t h_n_before = legacy_re.raw.program.handlers.size();
        legacy_ok = legacy_ok && refresh_module_reference(legacy_re, 0u, "", r_idem, err) &&
            legacy_re.raw.program.dataTypes.size() == dt_n_before &&
            legacy_re.raw.program.handlers.size() == h_n_before;
        req(legacy_ok, "易模块旧空 ranges 打开自动补齐与 refresh 幂等");

        // 移除模块引用后彻底清理所有桩（数据类型/类/容器/子程序/全局/DLL/常量/AuxInfo2/扩展属性）
        const bool mod_attr_synced = std::any_of(
            host.raw.extendedAttributes.entries.begin(), host.raw.extendedAttributes.entries.end(),
            [](const auto& ea) { return ea.name == "异步"; }) &&
            std::any_of(
            host.raw.extendedAttributes.entries.begin(), host.raw.extendedAttributes.entries.end(),
            [](const auto& ea) { return ea.name == "可错误"; });
        const bool rm_ok = e_rt_ok && mod_attr_synced && remove_module_reference(host_re.raw, 0u, err) &&
            host_re.raw.moduleRecords.modules.empty() &&
            host_re.raw.program.dataTypes.empty() &&
            host_re.raw.program.globals.empty() &&
            host_re.raw.program.dllCommands.empty() &&
            host_re.raw.resource.constants.empty() &&
            host_re.raw.program.assemblies.size() == 1u &&
            host_re.raw.program.handlers.size() == 1u &&
            host_re.raw.auxInfo2.records.empty() &&
            host_re.raw.extendedAttributes.entries.empty();
        req(rm_ok, "易模块扩展属性(@异步/@可错误)同步与移除彻底清理");

        // 真实 bin/ecom/精易模块[v11.1.5].ec 实测（精确复现新建工程引用精易模块声明 精易_模块信息 数组）
        const fs::path real_jy = fs::path("bin") / "ecom" / utf8_to_fs_path("精易模块[v11.1.5].ec");
        if (fs::is_regular_file(real_jy, ec)) {
            IdeProjectDoc jy_host;
            std::string jerr;
            CodeCommitResult jcr;
            const std::string jy_src =
                ".版本 2\n"
                ".程序集 窗口程序集_启动窗口\n"
                ".程序集变量 pt, 精易_模块信息, , \"0\"\n"
                ".程序集变量 进程ID, 整数型\n"
                ".程序集变量 mun, 整数型\n\n"
                ".子程序 _按钮1_被单击\n"
                "进程ID ＝ 进程_名取ID (“QQ.exe”, )\n"
                "mun ＝ 进程_ID取模块 (进程ID, pt)\n"
                "输出调试文本 (到文本 (mun))\n";
            size_t asm_idx = 0;
            const bool jy_ok =
                create_new_project(ProjectTemplateKind::WinForm, "精易实测", {}, jy_host) &&
                ensure_form_assembly(jy_host.raw, 0u, asm_idx) &&
                add_module_reference(jy_host.raw, fs_path_to_utf8(real_jy), "", jerr) &&
                commit_assembly_source(jy_host.raw, asm_idx, jy_src, sdk, jcr) && jcr.ok &&
                std::none_of(jcr.diagnostics.begin(), jcr.diagnostics.end(),
                             [](const CodeCompileDiagnostic& d) { return d.kind == 0; });
            if (!jy_ok) {
                std::fprintf(stderr, "  [real_jy] err='%s' diags=%zu\n", jerr.c_str(), jcr.diagnostics.size());
                for (const auto& d : jcr.diagnostics) {
                    std::fprintf(stderr, "    L%d %s: %s\n", d.line, d.code.c_str(), d.message.c_str());
                }
            }
            req(jy_ok, "真实 精易模块[v11.1.5].ec 新建工程引用与 精易_模块信息 声明校验");
        }
    }

    // 系统配置：Windows 窗口程序启动方式（_启动子程序 vs _启动窗口）+ 自定义配色/动态GIF背景落盘与冷启动主题解析
    {
        const fs::path cfg_file = tmp / "sys_cfg_roundtrip.json";
        const std::string cfg_u8 = fs_path_to_utf8(cfg_file);

        IdeGeneralSettings gs_out;
        gs_out.entry_preference = 2u;
        gs_out.light_theme = false;
        gs_out.light_theme_explicit = true;
        std::string serr;
        const bool gs_saved = save_ide_general_settings(gs_out, &serr, cfg_u8);
        const IdeGeneralSettings gs_in = load_ide_general_settings(cfg_u8);

        IdeProjectDoc win_sub_doc;
        IdeProjectDoc win_form_doc;
        const bool sub_proj_ok = create_new_project(ProjectTemplateKind::WinForm, "子程序入口测试", {}, win_sub_doc, 2u);
        const bool form_proj_ok = create_new_project(ProjectTemplateKind::WinForm, "窗口入口测试", {}, win_form_doc, 1u);
        const bool sub_shape_ok = sub_proj_ok &&
            win_sub_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm &&
            win_sub_doc.raw.resource.forms.empty() &&
            win_sub_doc.raw.program.assemblies.size() == 1u &&
            win_sub_doc.raw.program.handlers.size() == 1u &&
            win_sub_doc.raw.program.handlers[0].name == "_启动子程序" &&
            win_sub_doc.raw.program.libraries.size() >= 2u;
        const bool form_shape_ok = form_proj_ok &&
            win_form_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm &&
            win_form_doc.raw.resource.forms.size() == 1u &&
            win_form_doc.raw.program.assemblies.empty();
        req(gs_saved && gs_in.effective_entry_preference() == 2u && sub_shape_ok && form_shape_ok,
            "Windows 窗口程序 _启动子程序 启动方式落盘与新建工程模板生效");

        IdeEditorSettings es_out;
        IdeCodeProfile prof_light;
        prof_light.name = "樱花动图";
        prof_light.base = "classic_light";
        prof_light.colors.background = "#FFF7FA";
        prof_light.colors.keyword = "#D63384";
        prof_light.backdrop.path = "C:\\themes\\sakura.gif";
        prof_light.backdrop.opacity = 28;
        prof_light.backdrop.mode = 0;
        es_out.profiles.push_back(prof_light);
        es_out.color_scheme = "custom:樱花动图";
        const bool es_saved = save_ide_editor_settings(es_out, &serr, cfg_u8);
        const IdeEditorSettings es_in = load_ide_editor_settings(cfg_u8);
        const auto* ap = es_in.active_profile();
        const bool startup_matches_profile = resolve_startup_light_theme(gs_in, es_in, false);
        req(es_saved && ap != nullptr && ap->name == "樱花动图" &&
            ap->colors.background == "#FFF7FA" && ap->colors.keyword == "#D63384" &&
            ap->backdrop.path == "C:\\themes\\sakura.gif" && ap->backdrop.opacity == 28 &&
            startup_matches_profile == true,
            "自定义配色方案与 GIF 动态背景持久化及冷启动明暗主题对齐");
    }

    // 控制台与子程序入口窗口模板：_启动子程序 默认带 `返回 (0)` 且反编译/重编译/easycl 语义校验零错误
    {
        struct EntryTemplateCase {
            ProjectTemplateKind kind;
            uint32_t            entry_pref;
            const char*         name;
            const char*         e_file;
            const char*         ez_dir;
            const char*         arch_flag;
        };
        const EntryTemplateCase cases[] = {
            {ProjectTemplateKind::WinConsole,   1u, "新建Win控制台", "tpl_win_con.e",   "tpl_win_con_ez",   "--x64"},
            {ProjectTemplateKind::LinuxConsole, 1u, "新建Linux控制台", "tpl_linux_con.e", "tpl_linux_con_ez", "--linux-x64"},
            {ProjectTemplateKind::WinForm,      2u, "新建子程序入口窗口", "tpl_win_sub.e",   "tpl_win_sub_ez",   "--x64"},
        };
        const std::string expected_fmt =
            ".程序集 程序集1\n\n"
            ".子程序 _启动子程序, 整数型, , 本子程序在程序启动后最先执行\n\n"
            "返回 (0)\n";
        const std::string ecl = resolve_easycl_path();
        const std::string tc = resolve_toolchain_root(ecl);

        bool all_ok = true;
        for (const auto& c : cases) {
            IdeProjectDoc doc;
            bool ok = create_new_project(c.kind, c.name, {}, doc, c.entry_pref) &&
                doc.raw.program.handlers.size() == 1u;
            if (ok) {
                const auto& h = doc.raw.program.handlers[0];
                const auto orig_stmts = h.code.statements;
                const std::string fmt = ec::core::format_assembly_source(doc.raw, 0, &sdk);
                ok = h.name == "_启动子程序" &&
                    h.resultType == edk::abi::Raw(edk::abi::SystemDataType::Int) &&
                    h.remark == "本子程序在程序启动后最先执行" &&
                    eobjparse::sections::CheckSourceStatementIndices(doc.raw.program).empty() &&
                    fmt == expected_fmt;

                // 验证重新编译格式化源码零诊断且与模板初始语句流逐字节一致
                CodeCommitResult cr;
                IdeProjectDoc recompiled = doc;
                ok = ok && commit_assembly_source(recompiled.raw, 0, fmt, sdk, cr) &&
                    cr.ok && cr.diagnostics.empty() &&
                    recompiled.raw.program.handlers.size() == 1u &&
                    std::ranges::equal(recompiled.raw.program.handlers[0].code.statements, orig_stmts) &&
                    eobjparse::sections::CheckSourceStatementIndices(recompiled.raw.program).empty();

                // 若本地工具链可用，分别对直接落盘的 .e 与 e26 文本工程执行 easycl check 语义校验
                if (ok && !ecl.empty() && !tc.empty()) {
                    std::string serr;
                    const std::string e_path = fs_path_to_utf8(tmp / c.e_file);
                    const fs::path ez_root = tmp / c.ez_dir;
                    fs::remove_all(ez_root, ec);
                    fs::path eproj_path;
                    EzSaveOptions ez_opts;
                    ok = save_project_to_file(doc, e_path, serr) &&
                        save_project_as_ez_dir(doc, sdk, ez_root, ez_opts, serr, &eproj_path);

                    auto run_check = [&](const std::string& target_path) {
                        std::vector<std::string> args = {
                            "check", target_path, c.arch_flag, "--toolchain", tc
                        };
                        int32_t rc = -1;
                        return ec::platform::run_process_capture(ecl, args, {}, nullptr, rc) && rc == 0;
                    };
                    ok = ok && run_check(e_path) && run_check(fs_path_to_utf8(eproj_path));
                }
            }
            all_ok = all_ok && ok;
        }
        req(all_ok, "WinConsole/LinuxConsole/WinForm(entry=2) 新建模板默认返回(0)且反编译重编译与语义检查通过");
    }

    // 移动原生程序 (实验性)：模板创建、target 字符串往返、目标互转守卫与 openeasy-mobilec 端到端编译路由
    {
        using CT = eobjparse::sections::CompileTarget;

        auto has_desktop_ui_lib = [](const eobjparse::Project& raw) {
            for (const auto& lib : raw.program.libraries) {
                if (lib.file == "win32" || lib.file == "algui" ||
                    edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid) ||
                    edk::runtime::same_id(lib.guid, edk::abi::kAlGuiLibraryGuid)) {
                    return true;
                }
            }
            return false;
        };

        IdeProjectDoc android_doc;
        IdeProjectDoc harmony_doc;
        const bool a_created = create_new_project(
            ProjectTemplateKind::AndroidNativeApp, "安卓自检应用", {}, android_doc);
        const bool h_created = create_new_project(
            ProjectTemplateKind::HarmonyNativeApp, "鸿蒙自检应用", {}, harmony_doc);

        const bool meta_ok =
            a_created && h_created &&
            android_doc.loaded && harmony_doc.loaded &&
            android_doc.project_format == ProjectFormat::EzDir &&
            harmony_doc.project_format == ProjectFormat::EzDir &&
            android_doc.raw.systemInfo.target == CT::AndroidNativeApp &&
            harmony_doc.raw.systemInfo.target == CT::HarmonyNativeApp &&
            eobjparse::sections::IsMobileNativeTarget(CT::AndroidNativeApp) &&
            eobjparse::sections::IsMobileNativeTarget(CT::HarmonyNativeApp) &&
            !eobjparse::sections::IsMobileNativeTarget(CT::UniversalApp) &&
            eobjparse::sections::CompileTargetName(CT::AndroidNativeApp) == "安卓原生程序 (实验性)" &&
            eobjparse::sections::CompileTargetName(CT::HarmonyNativeApp) == "鸿蒙原生程序 (实验性)" &&
            std::string_view(template_kind_title(ProjectTemplateKind::AndroidNativeApp)) == "安卓原生程序 (实验性)" &&
            std::string_view(template_kind_title(ProjectTemplateKind::HarmonyNativeApp)) == "鸿蒙原生程序 (实验性)" &&
            project_ui_kind(CT::AndroidNativeApp) == edk::runtime::UiKind::None &&
            project_ui_kind(CT::HarmonyNativeApp) == edk::runtime::UiKind::None &&
            android_doc.raw.resource.forms.size() == 1u && harmony_doc.raw.resource.forms.size() == 1u &&
            android_doc.raw.resource.forms[0].name == "主页面" &&
            harmony_doc.raw.resource.forms[0].name == "主页面" &&
            eobjparse::universal::is_mobile_page(android_doc.raw.resource.forms[0]) &&
            eobjparse::universal::is_mobile_page(harmony_doc.raw.resource.forms[0]) &&
            android_doc.mobile_page_uis.count("主页面") == 1u &&
            harmony_doc.mobile_page_uis.count("主页面") == 1u &&
            android_doc.mobile_page_uis.at("主页面").find("页面 主页面") != std::string::npos &&
            harmony_doc.mobile_page_uis.at("主页面").find("页面 主页面") != std::string::npos &&
            android_doc.raw.program.assemblies.size() == 1u &&
            android_doc.raw.program.assemblies[0].name == "主页面" &&
            harmony_doc.raw.program.assemblies.size() == 1u &&
            harmony_doc.raw.program.assemblies[0].name == "主页面" &&
            !has_desktop_ui_lib(android_doc.raw) && !has_desktop_ui_lib(harmony_doc.raw) &&
            eobjparse::universal::form_target_error(android_doc.raw.resource, CT::AndroidNativeApp).empty() &&
            eobjparse::universal::form_target_error(harmony_doc.raw.resource, CT::HarmonyNativeApp).empty() &&
            !eobjparse::universal::form_target_error(android_doc.raw.resource, CT::WindowsForm).empty() &&
            !project_target_change_error(android_doc.raw, CT::WindowsForm).empty() &&
            !project_target_change_error(harmony_doc.raw, CT::UniversalApp).empty();
        // 往移动原生工程中强塞 Win32 桌面窗体时仍必须被隔离守卫拦截
        eobjparse::sections::ProgramResource bad_mobile_res = android_doc.raw.resource;
        eobjparse::sections::Form fake_win32_form;
        fake_win32_form.id = 0x52010099u;
        fake_win32_form.name = "非法桌面窗体";
        eobjparse::sections::FormUnit fake_win32_root;
        fake_win32_root.dataType = 0x00010001u;
        fake_win32_form.units.push_back(fake_win32_root);
        bad_mobile_res.forms.push_back(fake_win32_form);
        const bool win32_blocked = !eobjparse::universal::form_target_error(bad_mobile_res, CT::AndroidNativeApp).empty();
        req(meta_ok && win32_blocked, "安卓/鸿蒙移动原生程序 (实验性) 模板创建、默认主页面、标题与桌面 UI 隔离守卫");

        // 新建第二页面 + .ui.ez 保存与重载往返验证（含删除重建页面 root.id 不冲突与 allocatedId 递增）
        std::string new_page_name;
        size_t new_form_idx = 0, new_asm_idx = 0;
        const bool page2_ok =
            insert_new_mobile_page(android_doc, new_page_name, new_form_idx, new_asm_idx) &&
            new_page_name == "页面2" && new_form_idx == 1u && new_asm_idx == 1u &&
            android_doc.raw.resource.forms.size() == 2u &&
            eobjparse::universal::is_mobile_page(android_doc.raw.resource.forms[1]) &&
            android_doc.raw.resource.forms[0].units[0].id != android_doc.raw.resource.forms[1].units[0].id &&
            edk::ids::Low24(android_doc.raw.program.allocatedId) >
                edk::ids::Low24(android_doc.raw.program.handlers.back().id) &&
            android_doc.mobile_page_uis.count("页面2") == 1u &&
            android_doc.mobile_page_uis.at("页面2").find("页面 页面2") != std::string::npos &&
            android_doc.mobile_page_uis.at("页面2").find("@程序集: 页面2") != std::string::npos;
        IdeProjectDoc del_recreate_doc = android_doc;
        del_recreate_doc.raw.resource.forms.erase(del_recreate_doc.raw.resource.forms.begin());
        std::string page3_name;
        size_t page3_fi = 0, page3_ai = 0;
        const bool page_id_no_collide =
            insert_new_mobile_page(del_recreate_doc, page3_name, page3_fi, page3_ai) &&
            del_recreate_doc.raw.resource.forms.size() == 2u &&
            del_recreate_doc.raw.resource.forms[0].units[0].id !=
                del_recreate_doc.raw.resource.forms[1].units[0].id;
        req(page2_ok && page_id_no_collide, "移动原生工程 insert_new_mobile_page 新建页面、ID 唯一性与 .ui.ez 配对生成");

        SdkMetadataIndex empty_sdk;
        const fs::path mobile_rt_dir = tmp / "mobile_roundtrip_demo";
        EzSaveOptions mobile_save_opts;
        std::string mobile_save_err;
        fs::path mobile_rt_manifest;
        IdeProjectDoc reloaded_mobile;
        std::string mobile_load_err;
        const bool mobile_io_ok =
            save_project_as_ez_dir(android_doc, empty_sdk, mobile_rt_dir, mobile_save_opts, mobile_save_err, &mobile_rt_manifest) &&
            fs::is_regular_file(mobile_rt_dir / utf8_to_fs_path("src/主页面.ui.ez"), ec) &&
            fs::is_regular_file(mobile_rt_dir / utf8_to_fs_path("src/页面2.ui.ez"), ec) &&
            load_project_from_ez_dir(mobile_rt_manifest, empty_sdk, reloaded_mobile, nullptr, mobile_load_err) &&
            reloaded_mobile.raw.resource.forms.size() == 2u &&
            reloaded_mobile.raw.resource.forms[0].name == "主页面" &&
            reloaded_mobile.mobile_page_uis.count("主页面") == 1u &&
            reloaded_mobile.mobile_page_uis.count("页面2") == 1u;
        req(mobile_io_ok, "移动原生多页面 .eproj + *.ui.ez 保存与重载往返一致");

        // 真实移动示例工程（易镜体态实验室）加载保存往返：
        // 验证 emit_ui_dsl=false 仍强制写 .ui.ez、保留 packageName/target/entry/移动支持库 及 .win.ez 的 .移动程序/@状态
        {
            auto read_utf8_text = [](const fs::path& p) -> std::string {
                std::ifstream ifs(p, std::ios::binary);
                if (!ifs) return {};
                return std::string((std::istreambuf_iterator<char>(ifs)), {});
            };
            fs::path example_src;
            const fs::path rel_example = fs::path("mobile_rt") / "examples" / utf8_to_fs_path("易镜体态实验室");
            if (fs::is_directory(rel_example, ec) && !ec) {
                example_src = rel_example;
            } else {
                fs::path probe = utf8_to_fs_path(ec::platform::executable_dir());
                for (int depth = 0; depth <= 6 && !probe.empty(); ++depth) {
                    const fs::path cand = probe / rel_example;
                    if (fs::is_directory(cand, ec) && !ec) {
                        example_src = cand;
                        break;
                    }
                    const fs::path parent = probe.parent_path();
                    if (parent == probe) break;
                    probe = parent;
                }
            }
            if (!example_src.empty()) {
                const fs::path posture_dir = tmp / utf8_to_fs_path("posture_lab_integrity");
                std::error_code cp_ec;
                fs::remove_all(posture_dir, cp_ec);
                cp_ec.clear();
                fs::create_directories(posture_dir, cp_ec);
                if (!cp_ec) {
                    fs::copy(example_src, posture_dir,
                             fs::copy_options::recursive | fs::copy_options::overwrite_existing, cp_ec);
                }
                const fs::path posture_eproj = posture_dir / utf8_to_fs_path("易镜体态实验室.eproj");
                IdeProjectDoc posture_doc;
                IdeProjectDoc posture_reloaded;
                std::string posture_load_err;
                std::string posture_save_err;
                std::string posture_reload_err;
                fs::path posture_saved_manifest;
                EzSaveOptions posture_save_opts;
                posture_save_opts.emit_ui_dsl = false;
                posture_save_opts.write_workspace_state = false;
                posture_save_opts.write_gitignore = false;

                const bool loaded_ok =
                    !cp_ec &&
                    load_project_from_ez_dir(posture_eproj, empty_sdk, posture_doc, nullptr, posture_load_err) &&
                    posture_doc.raw.resource.forms.size() >= 1u &&
                    posture_doc.mobile_page_uis.count("主页面") == 1u;
                const bool saved_ok =
                    loaded_ok &&
                    save_project_as_ez_dir(posture_doc, empty_sdk, posture_eproj, posture_save_opts,
                                           posture_save_err, &posture_saved_manifest);
                const std::string saved_eproj_txt = read_utf8_text(posture_eproj);
                const std::string saved_win_txt = read_utf8_text(posture_dir / utf8_to_fs_path("src/主页面.win.ez"));
                const std::string saved_ui_txt = read_utf8_text(posture_dir / utf8_to_fs_path("src/主页面.ui.ez"));
                const bool ui_ext_ok =
                    fs::is_regular_file(posture_dir / utf8_to_fs_path("src/主页面.ui.ez"), ec) &&
                    !fs::exists(posture_dir / utf8_to_fs_path("src/主页面.ui.json"), ec) &&
                    saved_ui_txt.contains("@后端: mobile") &&
                    saved_ui_txt.contains("页面 主页面");
                const bool eproj_ok =
                    saved_eproj_txt.contains("\"packageName\"") &&
                    saved_eproj_txt.contains("com.openeasy.mobile.posturelab") &&
                    saved_eproj_txt.contains("\"MobileApp\"") &&
                    saved_eproj_txt.contains("src/主页面.win.ez") &&
                    saved_eproj_txt.contains("src/主页面.ui.ez") &&
                    saved_eproj_txt.contains("mobile_core") &&
                    saved_eproj_txt.contains("mobile_ui") &&
                    saved_eproj_txt.contains("mobile_stdlib") &&
                    saved_eproj_txt.contains("miniert");
                const bool win_ok =
                    saved_win_txt.contains(".移动程序") &&
                    saved_win_txt.contains("com.openeasy.mobile.posturelab") &&
                    saved_win_txt.contains(".引用支持库") &&
                    saved_win_txt.contains("@状态") &&
                    saved_win_txt.contains(".子程序 初始化");
                const bool reload2_ok =
                    saved_ok &&
                    load_project_from_ez_dir(posture_eproj, empty_sdk, posture_reloaded, nullptr, posture_reload_err) &&
                    posture_reloaded.raw.resource.forms.size() >= 1u &&
                    posture_reloaded.mobile_page_uis.count("主页面") == 1u;
                req(loaded_ok && saved_ok && ui_ext_ok && eproj_ok && win_ok && reload2_ok,
                    "移动示例工程 易镜体态实验室 加载保存往返保留 .ui.ez / packageName / 移动支持库 / .移动程序 / @状态");
            }
        }

        const bool target_rt_ok =
            easy_lang::compile_target_from_string("AndroidApp") == CT::AndroidNativeApp &&
            easy_lang::compile_target_from_string("AndroidNativeApp") == CT::AndroidNativeApp &&
            easy_lang::compile_target_from_string("MobileApp") == CT::AndroidNativeApp &&
            easy_lang::compile_target_to_string(CT::AndroidNativeApp) == "AndroidApp" &&
            easy_lang::compile_target_from_string("HarmonyApp") == CT::HarmonyNativeApp &&
            easy_lang::compile_target_from_string("HarmonyNativeApp") == CT::HarmonyNativeApp &&
            easy_lang::compile_target_to_string(CT::HarmonyNativeApp) == "HarmonyApp";
        req(target_rt_ok, "easy_lang AndroidApp/HarmonyApp 目标字符串往返");

        // 脚手架落盘 + 端到端 openeasy-mobilec 构建路由（含磁盘工程与未保存内存工程）
        const fs::path android_dir = tmp / "mobile_android_demo";
        const fs::path harmony_dir = tmp / "mobile_harmony_demo";
        fs::path android_eproj, harmony_eproj;
        std::string sc_err_a, sc_err_h;
        const bool scaffold_ok =
            scaffold_mobile_native_project_dir(CT::AndroidNativeApp, "安卓自检应用", android_dir, android_eproj, sc_err_a) &&
            scaffold_mobile_native_project_dir(CT::HarmonyNativeApp, "鸿蒙自检应用", harmony_dir, harmony_eproj, sc_err_h) &&
            fs::is_regular_file(android_eproj, ec) &&
            fs::is_regular_file(android_dir / utf8_to_fs_path("src/主页面.win.ez"), ec) &&
            fs::is_regular_file(android_dir / utf8_to_fs_path("src/主页面.ui.ez"), ec) &&
            fs::is_regular_file(harmony_eproj, ec) &&
            fs::is_regular_file(harmony_dir / utf8_to_fs_path("src/主页面.win.ez"), ec) &&
            fs::is_regular_file(harmony_dir / utf8_to_fs_path("src/主页面.ui.ez"), ec);
        req(scaffold_ok, "移动原生 e26 脚手架目录生成 (.eproj + src/主页面.win.ez + src/主页面.ui.ez)");

        // 验证 run_easycl_build 将 AndroidNativeApp / HarmonyNativeApp 路由到 openeasy-mobilec
        IdeProjectDoc saved_android = android_doc;
        saved_android.path_utf8 = fs_path_to_utf8(android_eproj);
        IdeProjectDoc saved_harmony = harmony_doc;
        saved_harmony.path_utf8 = fs_path_to_utf8(harmony_eproj);

        BuildRequest mobile_req;
        mobile_req.use_saved_settings = false;
        const BuildResult a_res = run_easycl_build(saved_android, mobile_req);
        const BuildResult h_res = run_easycl_build(saved_harmony, mobile_req);

        BuildRequest unsaved_req;
        unsaved_req.use_saved_settings = false;
        unsaved_req.output_path_utf8 = fs_path_to_utf8(tmp / "mobile_unsaved_out");
        const BuildResult unsaved_res = run_easycl_build(android_doc, unsaved_req);

        const bool missing_tool_clean =
            !a_res.ok && a_res.summary.contains("openeasy-mobilec") &&
            !h_res.ok && h_res.summary.contains("openeasy-mobilec");
        const bool compiled_e2e_ok =
            a_res.ok && h_res.ok && unsaved_res.ok &&
            a_res.output_path_utf8.ends_with("GeneratedMobileApp.kt") &&
            h_res.output_path_utf8.ends_with("GeneratedMobileApp.ets") &&
            unsaved_res.output_path_utf8.ends_with("GeneratedMobileApp.kt") &&
            fs::is_regular_file(utf8_to_fs_path(a_res.output_path_utf8), ec) &&
            fs::file_size(utf8_to_fs_path(a_res.output_path_utf8), ec) > 0u &&
            fs::is_regular_file(utf8_to_fs_path(h_res.output_path_utf8), ec) &&
            fs::file_size(utf8_to_fs_path(h_res.output_path_utf8), ec) > 0u &&
            fs::is_regular_file(utf8_to_fs_path(unsaved_res.output_path_utf8), ec) &&
            fs::file_size(utf8_to_fs_path(unsaved_res.output_path_utf8), ec) > 0u;

        // If openeasy-mobilec exists in the local workspace, require full E2E compilation success.
        bool repo_has_mobilec = false;
        {
            fs::path probe = utf8_to_fs_path(ec::platform::executable_dir());
            for (int depth = 0; depth <= 5 && !probe.empty(); ++depth) {
                if (fs::is_regular_file(probe / "mobile_rt" / "compiler" / "target" / "debug" / "openeasy-mobilec.exe", ec) ||
                    fs::is_regular_file(probe / "mobile_rt" / "compiler" / "target" / "release" / "openeasy-mobilec.exe", ec)) {
                    repo_has_mobilec = true;
                    break;
                }
                const fs::path parent = probe.parent_path();
                if (parent == probe) break;
                probe = parent;
            }
        }
        req(repo_has_mobilec ? compiled_e2e_ok : (compiled_e2e_ok || missing_tool_clean),
            "移动原生程序 build_project 路由到 openeasy-mobilec 并生成 .kt/.ets 源码");
    }
}

} // namespace easycore_ide::core_selftest
