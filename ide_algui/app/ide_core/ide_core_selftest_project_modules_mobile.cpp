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

void run_core_tests_project_modules_mobile(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;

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

                // 若本地工具链可用，分别对直接落盘的 .e 与 Easy 文本工程执行 easycl check 语义校验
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

    // 移动原生程序 (实验性)：模板创建、target 字符串往返、目标互转守卫与 openeasy-mobilec 编译路由集成测试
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

        // 脚手架写入 + openeasy-mobilec 实际编译路由测试（含磁盘工程与未保存内存工程）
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
        req(scaffold_ok, "移动原生 Easy 脚手架目录生成 (.eproj + src/主页面.win.ez + src/主页面.ui.ez)");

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
