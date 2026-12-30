#include "ide_selftest_common.hpp"

namespace easycore_ide {

int run_nonwin_projects_verify(IdeApp& app, const char* shot_dir_utf8) {
    (void)shot_dir_utf8;
    namespace fs = std::filesystem;
    selftest_detail::IdeVerifyContext ctx{"[verify-nonwin]"};
    auto& req = ctx;
    std::error_code ec;
    const fs::path temp_dir = fs::temp_directory_path(ec) / "easy_ide_algui_nonwin";
    fs::remove_all(temp_dir, ec);
    fs::create_directories(temp_dir, ec);

    const std::string easycl_path = core::resolve_easycl_path();
    const bool has_easycl = !easycl_path.empty();
#ifdef _WIN32
    req(has_easycl, "解析 easycl 路径");
#endif

    auto edit_tab = [&](const std::string& key, const char* src) {
        open_doc_by_key(app, key);
        alg_widget ce = app.active_code_editor();
        int32_t err_ln = 0;
        if (!ce || !algui_code_editor_load_source(ce, src, &err_ln) || err_ln != 0) return false;
        for (auto& d : app.doc_list) if (d.editor == ce) { d.dirty = true; break; }
        app.project_doc.dirty = true;
        return true;
    };
    auto run_easycl = [&](const std::vector<std::string>& args, std::string* out = nullptr) {
        int32_t code = -1;
        (void)ec::platform::run_process_capture(easycl_path, args, core::fs_path_to_utf8(temp_dir),
            [&](const std::string& l) { if (out) { *out += l; *out += '\n'; } }, code);
        return code;
    };

    // 1. WinConsole（结构体+循环+判断+动静态编译实跑）
    {
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinConsole, "控制台实测");
        const bool ed_ok =
            edit_tab("code:datatypes", ".版本 2\n.数据类型 统计包, 公开\n    .成员 总和, 整数型\n    .成员 计数, 整数型\n") &&
            edit_tab("code:globals", ".版本 2\n.全局变量 步长, 整数型, 公开\n") &&
            edit_tab("code:constants", ".版本 2\n.常量 偏移, 5, 公开\n") &&
            edit_tab("code:main",
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 包, 统计包\n.局部变量 i, 整数型\n.局部变量 终, 整数型\n"
                "步长 ＝ 3\n.计次循环首 (4, i)\n    包.总和 ＝ 包.总和 ＋ i\n    包.计数 ＝ 包.计数 ＋ 1\n.计次循环尾 ()\n"
                ".判断开始 (包.总和 ＝ 10)\n    终 ＝ 累乘 (包.总和, 步长)\n.默认\n    终 ＝ -1\n.判断结束\n"
                "标准输出 (1, \"WINCON_OK=\" ＋ 到文本 (终) ＋ \",CNT=\" ＋ 到文本 (包.计数))\n返回 (0)\n\n"
                ".子程序 累乘, 整数型, 公开\n.参数 a, 整数型\n.参数 b, 整数型\n返回 (a × b ＋ #偏移)\n");
        const std::string con_e = core::fs_path_to_utf8(temp_dir / "con.e");
        const bool sv_ok = ed_ok && save_current_project(app, false, con_e);
        request_open_eproject(app, con_e, false);
        bool run_ok = true;
        if (has_easycl) {
            const std::string dyn = core::fs_path_to_utf8(temp_dir / "con_dyn.exe");
            const std::string sta = core::fs_path_to_utf8(temp_dir / "con_sta.exe");
            const auto rd = build_current_project(app, core::BuildMode::Dynamic, dyn);
            const auto rs = build_current_project(app, core::BuildMode::Static, sta);
            int32_t rc1 = -1, rc2 = -1; std::string o1, o2;
            run_ok = rd.ok && rs.ok &&
                ec::platform::run_process_capture(dyn, {}, core::fs_path_to_utf8(temp_dir), [&](const std::string& l) { o1 += l; }, rc1) &&
                ec::platform::run_process_capture(sta, {}, core::fs_path_to_utf8(temp_dir), [&](const std::string& l) { o2 += l; }, rc2) &&
                rc1 == 0 && rc2 == 0 && o1.contains("WINCON_OK=35,CNT=4") && o2.contains("WINCON_OK=35,CNT=4");
        }
        req(sv_ok && app.project_doc.raw.program.handlers.size() == 2 && run_ok, "WinConsole 编辑、重载与动静态编译执行");
    }

    // 2. WinDll（ASCII + 中文导出函数 PE32 导出表校验）
    {
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinDll, "DLL实测");
        const bool ed_ok = edit_tab("code:main",
            ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (0)\n"
            ".子程序 CalcAdd, 整数型, 公开\n.参数 甲, 整数型\n.参数 乙, 整数型\n返回 (甲 ＋ 乙 × 2)\n"
            ".子程序 导出运算, 整数型, 公开\n.参数 值, 整数型\n返回 (值 × 3 ＋ 6)\n");
        const std::string dll_e = core::fs_path_to_utf8(temp_dir / "dll.e");
        const bool sv_ok = ed_ok && save_current_project(app, false, dll_e);
        bool dll_ok = true;
        if (has_easycl) {
            const auto ddir = temp_dir / "dll-x86";
            fs::create_directories(ddir, ec);
            const std::string dp = core::fs_path_to_utf8(ddir / "test.dll");
            const auto rd = build_current_project(app, core::BuildMode::Dynamic, dp, 0);
            const auto cn_sym = eobjparse::text::EncodeFromUtf8("导出运算", app.project_doc.raw.Charset());
            std::ifstream f(core::utf8_to_fs_path(dp), std::ios::binary);
            std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), {});
            auto rd16 = [&](size_t o) -> uint16_t { return o + 2 <= buf.size() ? uint16_t(buf[o] | (buf[o + 1] << 8)) : 0; };
            auto rd32 = [&](size_t o) -> uint32_t {
                return o + 4 <= buf.size() ? (uint32_t(buf[o]) | (uint32_t(buf[o + 1]) << 8) | (uint32_t(buf[o + 2]) << 16) | (uint32_t(buf[o + 3]) << 24)) : 0;
            };
            bool has_add = false, has_cn = false;
            if (rd.ok && buf.size() > 0x100 && buf[0] == 'M' && buf[1] == 'Z') {
                const uint32_t pe = rd32(0x3C);
                if (pe + 0xF8 <= buf.size() && rd32(pe) == 0x4550u && rd16(pe + 4) == 0x14Cu) {
                    const uint16_t nsec = rd16(pe + 6), opt = rd16(pe + 20);
                    auto rva_off = [&](uint32_t rva) -> size_t {
                        for (uint16_t s = 0; s < nsec; ++s) {
                            const size_t so = pe + 24 + opt + size_t(s) * 40;
                            const uint32_t va = rd32(so + 12), vsz = std::max(rd32(so + 8), rd32(so + 16));
                            if (rva >= va && rva < va + vsz) return rd32(so + 20) + (rva - va);
                        }
                        return buf.size();
                    };
                    const size_t eo = rva_off(rd32(pe + 24 + 96));
                    if (eo + 40 <= buf.size()) {
                        const uint32_t nn = rd32(eo + 24);
                        const size_t noff = rva_off(rd32(eo + 32));
                        for (uint32_t i = 0; i < nn && noff + i * 4 + 4 <= buf.size(); ++i) {
                            const size_t o = rva_off(rd32(noff + i * 4));
                            if (o < buf.size()) {
                                const std::string sym(reinterpret_cast<const char*>(buf.data() + o));
                                if (sym == "CalcAdd") has_add = true;
                                if (sym == cn_sym) has_cn = true;
                            }
                        }
                    }
                }
            }
            dll_ok = rd.ok && has_add && has_cn;
        }
        req(sv_ok && dll_ok, "WinDll 编译及 PE32 ASCII/中文导出符号校验");
    }

    // 3. WinModule（发布 .ec 并校验剥离 _临时子程序、保留公开接口）
    {
        create_new_project_in_workspace(app, core::ProjectTemplateKind::WinModule, "模块实测");
        const bool ed_ok =
            edit_tab("code:constants", ".版本 2\n.常量 版本, \"2.6\", 公开\n") &&
            edit_tab("code:main",
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (0)\n"
                ".子程序 _临时子程序\n输出调试文本 (\"tmp\")\n"
                ".子程序 模块求距, 整数型, 公开\n.参数 横, 整数型\n.参数 纵, 整数型\n返回 (横 ＋ 纵)\n");
        insert_assembly_cmd(app, true);
        const std::string me = core::fs_path_to_utf8(temp_dir / "mod.e");
        const bool sv_ok = ed_ok && save_current_project(app, false, me);
        bool ec_ok = true;
        if (has_easycl) {
            const std::string out_ec = core::fs_path_to_utf8(temp_dir / "mod.ec");
            const auto r_ec = build_current_project(app, core::BuildMode::Dynamic, out_ec);
            core::IdeProjectDoc pec; std::string err;
            bool has_pub = false, no_tmp = true;
            if (r_ec.ok && core::load_project_from_file(out_ec, "", pec, err)) {
                for (const auto& h : pec.raw.program.handlers) {
                    if (h.name == "模块求距" && h.IsPublic()) has_pub = true;
                    if (h.name == "_临时子程序") no_tmp = false;
                }
            }
            ec_ok = r_ec.ok && pec.raw.systemInfo.fileType == eobjparse::sections::FileType::Module && has_pub && no_tmp;
        }
        req(sv_ok && ec_ok, "WinModule 编译 .ec 剥离 _临时子程序并保留公开子程序");
    }

    // 4 & 5. LinuxConsole + LinuxModule（保存重载与 easycl check/source）
    {
        auto check_linux = [&](core::ProjectTemplateKind k, const char* file, const char* src, const char* sym) {
            create_new_project_in_workspace(app, k, "Linux测");
            const std::string p = core::fs_path_to_utf8(temp_dir / file);
            if (!edit_tab("code:main", src) || !save_current_project(app, false, p)) return false;
            request_open_eproject(app, p, false);
            if (!has_easycl) return true;
            std::string sout;
            return run_easycl({"check", p}) == 0 && run_easycl({"source", p}, &sout) == 0 && sout.contains(sym);
        };
        req(check_linux(core::ProjectTemplateKind::LinuxConsole, "lcon.e",
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n标准输出 (1, \"hi\")\n返回 (0)\n", "标准输出") &&
            check_linux(core::ProjectTemplateKind::LinuxModule, "lmod.e",
                ".程序集 程序集1\n.子程序 _启动子程序\n返回 ()\n.子程序 Linux导出, 整数型, 公开\n返回 (1)\n", "Linux导出"),
            "LinuxConsole 与 LinuxModule 保存重载及 easycl check/source");
    }

    // 6. 条件编译预览置灰与跨页定义跳转（Windows <-> Linux <-> 多定义歧义）
    {
        const auto orig_arch = app.general_settings.target_arch;
        const auto orig_mode = app.build_toolbar_mode;
        app.build_toolbar_mode = core::BuildMode::Dynamic;
        app.general_settings.target_arch = "x86";
        core::IdeProjectDoc doc; core::CodeCommitResult cr;
        const bool ready = core::create_new_project(core::ProjectTemplateKind::WinConsole, "条件导航", current_core_meta(app), doc) &&
            core::commit_dll_commands_source(doc.raw,
                ".DLL命令 取长度, 整数型\n.属性 启用条件, Windows\n.DLL库 kernel32.dll\n.DLL入口 lstrlenA\n.DLL参数 s, 文本型\n"
                ".DLL命令 取长度, 平台正整数型\n.属性 启用条件, Linux\n.DLL库 libc.so.6\n.DLL入口 strlen\n.DLL参数 s, 文本型\n", app.sdk_meta, cr) &&
            core::commit_assembly_source(doc.raw, 0,
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                ".条件判断开始 (Windows)\n标准输出 (1, \"w\")\n.条件判断 (Linux)\n标准输出 (1, \"l\")\n.条件默认\n标准输出 (1, \"d\")\n.条件判断结束\n"
                "返回 (选实现 () ＋ 取长度 (\"a\"))\n"
                ".子程序 选实现, 整数型\n.属性 启用条件, Windows\n.属性 启用条件, TEST=假\n返回 (41)\n"
                ".子程序 选实现, 整数型\n.属性 启用条件, Linux\n返回 (42)\n", app.sdk_meta, cr);
        bool cond_ok = false;
        if (ready) {
            install_project_doc(app, std::move(doc), true, false);
            const auto ed = app.active_code_editor();
            auto rows = [](alg_widget page, int kind, std::string_view tok) {
                std::vector<int> out;
                for (int r = 0; r < algui_code_editor_row_count(page); ++r) {
                    if (algui_code_editor_row_decl_kind(page, r) != kind) continue;
                    const char* s = algui_code_editor_cell_text(page, r, 0);
                    if (s && std::string_view(s).contains(tok)) out.push_back(r);
                }
                return out;
            };
            auto off = [](alg_widget page, int r) { return (algui_code_editor_row_flags(page, r) & ALGUI_CODE_ROW_INACTIVE) != 0; };
            const auto calls = rows(ed, ALGUI_CODE_DECL_NONE, "取长度");
            const auto subs = rows(ed, ALGUI_CODE_DECL_SUB, "选实现");
            if (calls.size() == 1 && subs.size() == 2) {
                const int call = calls[0];
                const std::string ct = algui_code_editor_cell_text(ed, call, 0);
                const int sub_o = static_cast<int>(ct.find("选实现")), dll_o = static_cast<int>(ct.find("取长度"));
                const bool w_ok = !off(ed, subs[0]) && off(ed, subs[1]) &&
                                  resolve_definition_target(app, ed, call, 0, sub_o, false).row == subs[0];
                app.general_settings.target_arch = core::build_arch_key(core::BuildArch::LinuxX64);
                sync_status_and_title(app);
                const bool l_ok = off(ed, subs[0]) && !off(ed, subs[1]) &&
                                  resolve_definition_target(app, ed, call, 0, sub_o, false).row == subs[1];
                const bool dj = jump_to_definition_at_row(app, ed, call, 0, dll_o);
                const auto dcmds = rows(app.active_code_editor(), ALGUI_CODE_DECL_DLL_CMD, "取长度");
                int32_t dr = -1, dc = -1;
                algui_code_editor_active_cell(app.active_code_editor(), &dr, &dc);
                app.project_doc.raw.compileConditions.activeIndex = 0;
                app.project_doc.raw.compileConditions.macros = {"Windows,Linux"};
                sync_status_and_title(app);
                const bool amb = resolve_definition_target(app, ed, call, 0, sub_o, false).kind == ResolvedDefTarget::Kind::None;
                cond_ok = w_ok && l_ok && dj && dcmds.size() == 2 && dr == dcmds[1] && amb;
            }
        }
        app.general_settings.target_arch = orig_arch;
        app.build_toolbar_mode = orig_mode;
        sync_status_and_title(app);
        req(cond_ok, "条件编译置灰切换、跨页 DLL 定义跳转与多定义歧义拦截");
    }

    // 7. 代码页右键/偏移精准跳转到定义处（常量 / 图片资源 / 全局变量 / 局部变量 / 数据类型及成员 / 支持库常量）
    {
        core::IdeProjectDoc doc; core::CodeCommitResult cr;
        bool ready = core::create_new_project(core::ProjectTemplateKind::WinConsole, "右键定义跳转", current_core_meta(app), doc) &&
            core::commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, ".常量 常量_标题, \"你好\"\n", cr) &&
            core::commit_globals_source(doc.raw, ".全局变量 全局_计数, 整数型\n", app.sdk_meta, cr) &&
            core::commit_datatypes_source(doc.raw, ".数据类型 用户配置\n    .成员 端口, 整数型\n", app.sdk_meta, cr);
        if (ready) {
            eobjparse::sections::ResourceConstant pic;
            pic.id = 0x18009901u;
            pic.name = "图标_主";
            pic.kind = edk::ids::ResourceKind::Picture;
            pic.rawValue = {0x89u, 0x50u, 0x4Eu, 0x47u};
            doc.raw.resource.constants.push_back(std::move(pic));
            ready = core::commit_assembly_source(doc.raw, 0,
                ".程序集 程序集1\n"
                ".程序集变量 集_缓存, 文本型\n"
                ".子程序 _启动子程序, 整数型\n"
                ".局部变量 局_配置, 用户配置, , \"2\"\n"
                ".局部变量 局_字节, 字节集\n"
                "局_配置 [1].端口 ＝ 全局_计数\n"
                "集_缓存 ＝ #常量_标题 ＋ #换行符\n"
                "局_字节 ＝ #图标_主\n"
                "返回 (0)\n", app.sdk_meta, cr);
        }
        bool jump_ok = false;
        if (ready) {
            install_project_doc(app, std::move(doc), true, false);
            const auto main_ed = app.active_code_editor();
            auto active_key = [&]() -> std::string {
                const alg_widget aed = app.active_code_editor();
                for (const auto& d : app.doc_list) {
                    if (d.editor && d.editor == aed) return d.key;
                }
                return {};
            };
            auto find_row = [](alg_widget page, int kind, std::string_view needle) -> int32_t {
                for (int32_t r = 0; r < algui_code_editor_row_count(page); ++r) {
                    if (kind >= 0 && algui_code_editor_row_decl_kind(page, r) != kind) continue;
                    const char* s = algui_code_editor_cell_text(page, r, 0);
                    if (s && std::string_view(s).contains(needle)) return r;
                }
                return -1;
            };
            const int32_t r_local = find_row(main_ed, ALGUI_CODE_DECL_LOCAL, "局_配置");
            const int32_t r_cfg = find_row(main_ed, ALGUI_CODE_DECL_NONE, "局_配置 [1].端口");
            const int32_t r_const = find_row(main_ed, ALGUI_CODE_DECL_NONE, "#常量_标题");
            const int32_t r_res = find_row(main_ed, ALGUI_CODE_DECL_NONE, "#图标_主");
            if (r_local >= 0 && r_cfg >= 0 && r_const >= 0 && r_res >= 0) {
                const std::string s_cfg = algui_code_editor_cell_text(main_ed, r_cfg, 0);
                const std::string s_const = algui_code_editor_cell_text(main_ed, r_const, 0);
                const std::string s_res = algui_code_editor_cell_text(main_ed, r_res, 0);
                // 声明行类型列 -> 数据类型
                const bool ok_type = jump_to_definition_at_row(app, main_ed, r_local, 1, -1, false) &&
                                     active_key() == "code:datatypes";
                open_doc_by_key(app, "code:main");
                // 数组成员 a[1].端口 -> 数据类型成员
                const bool ok_mem = jump_to_definition_at_row(app, main_ed, r_cfg, 0, static_cast<int32_t>(s_cfg.find("端口")), false) &&
                                    active_key() == "code:datatypes";
                open_doc_by_key(app, "code:main");
                // 全局变量（非行首 token，右键精准偏移）
                const bool ok_glob = jump_to_definition_at_row(app, main_ed, r_cfg, 0, static_cast<int32_t>(s_cfg.find("全局_计数")), false) &&
                                     active_key() == "code:globals";
                open_doc_by_key(app, "code:main");
                // 工程常量 #常量_标题
                const bool ok_const = jump_to_definition_at_row(app, main_ed, r_const, 0, static_cast<int32_t>(s_const.find("常量_标题")), false) &&
                                      active_key() == "code:constants";
                open_doc_by_key(app, "code:main");
                // 图片资源 #图标_主 -> code:resources
                const bool ok_res = jump_to_definition_at_row(app, main_ed, r_res, 0, static_cast<int32_t>(s_res.find("图标_主")), false) &&
                                    active_key() == "code:resources";
                open_doc_by_key(app, "code:main");
                // 局部变量 & 支持库常量 #换行符
                const bool ok_loc = jump_to_definition_at_row(app, main_ed, r_cfg, 0, static_cast<int32_t>(s_cfg.find("局_配置")), false);
                const bool ok_sdk_c = jump_to_definition_at_row(app, main_ed, r_const, 0, static_cast<int32_t>(s_const.find("换行符")), false);
                jump_ok = ok_type && ok_mem && ok_glob && ok_const && ok_res && ok_loc && ok_sdk_c;
            }
        }
        req(jump_ok, "代码页右键精准跳转到定义处（常量/图片资源/全局变量/局部变量/数据类型及成员/支持库常量）");
    }

    fs::remove_all(temp_dir, ec);
    std::printf("\n[verify-nonwin] RESULT=%s\n", ctx.ok ? "PASS" : "FAIL");
    return ctx.ok ? 0 : 1;
}

} // namespace easycore_ide
