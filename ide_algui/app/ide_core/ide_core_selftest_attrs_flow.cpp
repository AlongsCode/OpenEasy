#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "eobjparse/text.hpp"
#include "platform/ec_platform_cpp.h"

namespace easycore_ide::core_selftest {

void run_core_tests_attrs_flow(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;

    // 条件编译（重复条件/同名字程序与 DLL/补全/.条件判断开始 嵌套与非法分支）
    {
        IdeProjectDoc doc, loaded;
        create_new_project(ProjectTemplateKind::WinConsole, "条件编译", {}, doc);
        doc.raw.compileConditions.present = true;
        doc.raw.compileConditions.labels = {"专业版"};
        doc.raw.compileConditions.macros = {"PRO, LOG"};
        doc.raw.compileConditions.activeIndex = 0;

        const char* dlls =
            ".版本 2\n.DLL命令 取长度, 整数型\n    .属性 启用条件, Windows\n"
            ".DLL库 kernel32.dll\n.DLL入口 lstrlenA\n.DLL参数 字符串, 文本型\n"
            ".DLL命令 取长度, 平台正整数型\n    .属性 启用条件, Linux\n"
            ".DLL库 libc.so.6\n.DLL入口 strlen\n.DLL参数 字符串, 文本型\n";
        const char* code =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (选实现 ())\n"
            ".子程序 选实现, 整数型\n    .属性 启用条件, PRO=真\n    .属性 启用条件, TEST=假\n"
            "    .属性 启用条件, Windows\n返回 (41)\n"
            ".子程序 选实现, 整数型\n    .属性 启用条件, Linux\n返回 (42)\n";
        CodeCommitResult cr; std::string err;
        const auto path = fs_path_to_utf8(tmp / "conditions.e");
        req(commit_dll_commands_source(doc.raw, dlls, sdk, cr) &&
            commit_assembly_source(doc.raw, 0, code, sdk, cr) &&
            save_project_to_file(doc, path, err) && load_project_from_file(path, "", loaded, err) &&
            loaded.raw.extendedAttributes.entries.size() == 6 &&
            loaded.raw.program.handlers.size() == 3 && loaded.raw.program.dllCommands.size() == 2,
            "重复启用条件与同名条件 DLL/子程序保存重载");

        const auto attrs_before = loaded.raw.extendedAttributes.entries;
        req(commit_dll_commands_source(loaded.raw, ec::core::format_dll_commands_source(loaded.raw, &sdk), sdk, cr) &&
            commit_assembly_source(loaded.raw, 0, ec::core::format_assembly_source(loaded.raw, 0, &sdk), sdk, cr) &&
            loaded.raw.extendedAttributes.entries == attrs_before,
            "条件变体反编译二次提交保持属性归属");

        CompletionRequest q; q.project = &doc.raw; q.sdk = &sdk; q.manual_trigger = true;
        q.role = CompletionCellRole::AttrValue; q.attr_name = "启用条件";
        const auto vals = collect_ide_completions(q);
        q.line_utf8 = "PRO 且 (Lin)"; q.caret_byte = q.line_utf8.size() - 1;
        const auto suf = collect_ide_completions(q);
        req(has_completion_label(vals, "PRO=真") && has_completion_label(vals, "LINUX=真") &&
            has_completion_label(vals, "WINDOWS=真") && has_completion_label(vals, "X86=真") &&
            !suf.items.empty() && has_completion_label(suf, "LINUX=真") &&
            suf.replace_start == q.line_utf8.find("Lin") &&
            !commit_assembly_source(doc.raw, 0,
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.属性 启用条件, Windows 或\n返回 (0)\n", sdk, cr),
            "启用条件补全与非法表达式拦截");

        IdeProjectDoc flow;
        create_new_project(ProjectTemplateKind::WinConsole, "条件判断", {}, flow);
        flow.raw.compileConditions.target = eobjparse::sections::MacroTarget{.windowsX64 = true};
        const std::string head = ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n";
        const std::string fsrc = head +
            ".条件判断开始 (Windows 且 x64)\n标准输出 (1, \"64\")\n"
            ".条件默认\n.条件判断开始 (Linux)\n不存在的其他平台命令 ()\n.条件判断结束\n.条件判断结束\n返回 (0)\n";
        const auto fpath = fs_path_to_utf8(tmp / "cond_flow.e");
        req(commit_assembly_source(flow.raw, 0, fsrc, sdk, cr) &&
            save_project_to_file(flow, fpath, err) && load_project_from_file(fpath, "", loaded, err) &&
            ec::core::format_assembly_source(loaded.raw, 0, &sdk).contains(".条件判断开始 (Linux)") &&
            !commit_assembly_source(flow.raw, 0, head + ".条件判断开始 (真)\n.条件默认\n.条件判断 (真)\n.条件判断结束\n", sdk, cr),
            "嵌套 .条件判断开始 保存重载与默认后分支拦截");
    }

    // 旧版宏前缀备注迁移（打开不脏/不改盘，8 种组合语义等价，畸形保持原样）
    {
        IdeProjectDoc seed, opened, rel;
        CodeCommitResult cr; std::string err;
        const auto f1 = fs_path_to_utf8(tmp / "legacy_cond.e"), f2 = fs_path_to_utf8(tmp / "upgraded_cond.e");
        create_new_project(ProjectTemplateKind::WinConsole, "旧备注", {}, seed);
        commit_assembly_source(seed.raw, 0,
            ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.属性 启用条件, pro 或 VIP\n.局部变量 计数, 整数型\n返回 (0)\n", sdk, cr);
        seed.raw.program.handlers.front().remark = "  $(PRO,VIP)$(!TEST)  账号初始化";
        seed.raw.program.handlers.front().localVariables.front().remark = "$(_DEBUG) 计数说明";
        seed.raw.program.assemblies.front().remark = "价格 $(PRO)";
        save_project_to_file(seed, f1, err);
        const auto sha = ec::platform::sha256_file_hex(f1);
        req(load_project_from_file(f1, "", opened, err) && !opened.dirty &&
            sha == ec::platform::sha256_file_hex(f1) &&
            opened.legacy_condition_remarks.size() == 2 &&
            opened.raw.program.handlers.front().remark == "账号初始化" &&
            opened.raw.program.assemblies.front().remark == "价格 $(PRO)" &&
            save_project_to_file(opened, f2, err) && load_project_from_file(f2, "", rel, err) &&
            rel.legacy_condition_remarks.empty(),
            "旧版 $(...) 备注打开迁移不标脏且保存后幂等");

        eobjparse::sections::CompileConditions cc;
        const auto pfx = cc.ParseLegacyPrefix("$(PRO,VIP)$(!TEST) 说明");
        bool eq = pfx && pfx->expressions.size() == 2;
        cc.activeIndex = 0;
        for (const auto* m : {"", "PRO", "VIP", "TEST", "PRO,TEST", "VIP,TEST", "PRO,VIP", "PRO,VIP,TEST"}) {
            cc.macros = {m};
            eq = eq && (cc.IncludesRemark("$(PRO,VIP)$(!TEST) 说明") ==
                        (*cc.Evaluate(pfx->expressions[0]) && *cc.Evaluate(pfx->expressions[1])));
        }
        req(eq && !cc.ParseLegacyPrefix("价格 $(PRO)") && !cc.ParseLegacyPrefix("$(PRO,)") &&
            !cc.ParseLegacyPrefix("$(失败=真)"),
            "旧版宏前缀 8 种组合等价与畸形文本保留");
    }

    // 0x12 ExtendedAttributes + JSON 映射属性 + 内联列悬停 + Handler .属性 易包同步 0x0D
    {
        IdeProjectDoc doc, rel;
        create_new_project(ProjectTemplateKind::WinConsole, "扩展属性", {}, doc);
        const char* dt_src =
            ".版本 2\n.数据类型 用户信息, 公开\n    .属性 易包, 核心.模型\n"
            "    .成员 姓名, 文本型\n        .属性 JSON名, user_name\n        .属性 空值省略, 真\n"
            "    .成员 密码, 文本型\n        .属性 忽略JSON\n";
        const char* asm_src =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型, 公开, 示例\n"
            "    .属性 易包, “模块包”\n    .属性 可错误, 真\n"
            ".局部变量 j, JSON\n.局部变量 u, 用户信息\nj.从结构 (u)\nj.到结构 (u)\n返回 (0)\n";
        CodeCommitResult cr; std::string err;
        const std::string p = fs_path_to_utf8(tmp / "ext_attrs.e");
        req(commit_datatypes_source(doc.raw, dt_src, sdk, cr) && cr.ok &&
            commit_assembly_source(doc.raw, 0, asm_src, sdk, cr) && cr.ok &&
            save_project_to_file(doc, p, err) && load_project_from_file(p, "", rel, err) &&
            rel.raw.extendedAttributes.entries.size() == 6 &&
            rel.raw.packageInfo.packageNames.size() >= 1 && rel.raw.packageInfo.packageNames[0] == "模块包",
            "0x12 扩展属性与 Handler .属性 易包同步 0x0D 往返");

        const std::string fasm = ec::core::format_assembly_source(rel.raw, 0, &sdk);
        req(ec::core::format_datatypes_source(rel.raw, &sdk).find(".属性 忽略JSON, 真") != std::string::npos &&
            fasm.find(".属性 易包, “模块包”") != std::string::npos && fasm.find(", 模块包,") == std::string::npos,
            "扩展属性格式化不重复输出 5 字段易包头");

        CompletionRequest areq; areq.project = &rel.raw; areq.sdk = &sdk; areq.manual_trigger = true;
        areq.role = CompletionCellRole::AttrName; areq.attr_target = edk::attrs::TargetMask::Member; areq.line_utf8 = "JSON";
        const auto ares = collect_ide_completions(areq);
        HoverTipRequest hmem; hmem.project = &rel.raw; hmem.sdk = &sdk;
        hmem.decl_kind = HoverDeclKind::Member; hmem.column = 4;
        hmem.row_cells = {"用户名", "文本型", "", "", "JSON名", "user_name", ""};
        const auto hres = resolve_ide_hover_tip(hmem);
        req(has_completion_label(ares, "JSON名") && !has_completion_label(ares, "异步") &&
            hres.active && hres.title == "@JSON名" && hres.signature == "= user_name",
            "成员属性按 TargetMask 过滤与内联属性列悬停");
    }

    // 现代流程控制 v2.0（@异步/@可错误/.尝试/.出错/.并发/异步 语句）与拒绝矩阵 + 重复声明诊断
    if (sdk.find_command("异步") && sdk.find_command("异步延时") && sdk.find_command("返回错误")) {
        IdeProjectDoc doc;
        create_new_project(ProjectTemplateKind::WinConsole, "现代流程", {}, doc);
        const char* src =
            ".版本 2\n.程序集 程序集1\n"
            ".子程序 获取, 文本型\n    .属性 异步, 真\n    .属性 可错误, 真\n"
            ".参数 id, 整数型\n    .属性 路径参数, id\n"
            ".如果真 (id ≤ 0)\n    返回错误 (“错”, 400)\n.如果真结束\n异步延时 (1)\n返回 (“ok”)\n"
            ".子程序 后台\n    .属性 异步, 真\n异步延时 (1)\n"
            ".子程序 _启动子程序, 整数型\n    .属性 异步, 真\n.局部变量 r1, 文本型\n.局部变量 r2, 文本型\n"
            ".尝试\n    .并发 (3000)\n        r1 ＝ 获取 (1)\n        r2 ＝ 获取 (2)\n    .并发结束\n"
            ".出错 (错误)\n    标准输出行 (错误.代码)\n.尝试结束\n异步 后台 ()\n返回 (0)\n";
        CodeCommitResult cr;
        req(commit_assembly_source(doc.raw, 0, src, sdk, cr) && cr.ok, "v2.0 现代异步/可错误/并发编译");
        const std::string fmt = ec::core::format_assembly_source(doc.raw, 0, &sdk);
        req(fmt.find(".出错 (错误)\n") != std::string::npos && fmt.find(".并发 (3000)\n") != std::string::npos &&
            fmt.find("异步 后台 ()") != std::string::npos && fmt.find(".局部变量 错误,") == std::string::npos,
            "v2.0 流程反编译往返且不泄漏合成 catch 变量");

        const char* bad_bodies[] = {
            "x ＝ 异步 子任务 ()", "异步 (子任务 ())", "异步 123", "异步 易错 ()", "异步 改值 (x)",
            "x ＝ 易错 ()", "返回错误 (“错”, 400)", ".尝试\n    x ＝ 易错 ()\n.尝试结束",
            ".尝试\n    x ＝ 易错 ()\n.出错 (错误)\n    错误 ＝ 错误\n.尝试结束",
            ".并发 (1000)\n    x ＝ 子任务 ()\n.并发结束",
            ".并发\n    x ＝ 子任务 ()\n    x ＝ 子任务 ()\n.并发结束",
            ".并发\n    x ＝ 子任务 ()\n    y ＝ x ＋ 1\n.并发结束",
            ".并发\n    改值 (x)\n.并发结束",
            ".并发\n    返回 (0)\n.并发结束",
            ".并发\n    .并发\n        x ＝ 子任务 ()\n    .并发结束\n.并发结束",
        };
        bool reject_ok = true;
        for (const char* b : bad_bodies) {
            IdeProjectDoc d; create_new_project(ProjectTemplateKind::WinConsole, "错检", {}, d);
            const std::string s =
                ".版本 2\n.程序集 程序集1\n.子程序 子任务, 整数型\n返回 (1)\n"
                ".子程序 易错, 整数型\n    .属性 可错误, 真\n返回错误 (“错”, 500)\n"
                ".子程序 改值\n.参数 a, 整数型, 参考\na ＝ 1\n"
                ".子程序 _启动子程序, 整数型\n.局部变量 x, 整数型\n.局部变量 y, 整数型\n" +
                std::string(b) + "\n返回 (0)\n";
            CodeCommitResult br;
            if (commit_assembly_source(d.raw, 0, s, sdk, br) || br.diagnostics.empty()) reject_ok = false;
        }
        CodeCommitResult dup_cr;
        const bool dup_ok = !commit_assembly_source(doc.raw, 0,
            ".版本 2\n.程序集 程序集1\n.程序集变量 a, 整数型\n.程序集变量 a, 整数型\n"
            ".子程序 重复, 整数型\n.属性 异步, 真\n.属性 异步, 真\n.参数 p, 整数型\n.局部变量 p, 整数型\n返回 (1)\n"
            ".子程序 重复, 整数型\n返回 (2)\n", sdk, dup_cr) && dup_cr.diagnostics.size() >= 4;
        req(reject_ok && dup_ok, "现代流程拒绝矩阵与重复声明诊断");
    }

    // 未命名占位声明清空属性锚点 + 严格属性类型/目标/重复/未知告警校验
    {
        IdeProjectDoc doc;
        create_new_project(ProjectTemplateKind::WinConsole, "属性校验", {}, doc);
        CodeCommitResult cr;
        req(commit_assembly_source(doc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.程序集变量 甲, 整数型\n.程序集变量 , 整数型\n"
                ".属性 启用条件, Windows\n.子程序 _启动子程序, 整数型\n返回 (0)\n", sdk, cr) &&
            cr.ok && doc.raw.extendedAttributes.entries.empty() &&
            !commit_datatypes_source(doc.raw,
                ".版本 2\n.数据类型 节点\n    .成员 键, 文本型\n    .成员 , 整数型\n    .属性 别名, bad\n", sdk, cr) &&
            !cr.diagnostics.empty() && cr.diagnostics.front().code == "E4006",
            "未命名占位声明行清空属性锚点");

        auto has_code = [](const CodeCommitResult& r, int kind, std::string_view code) {
            return std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [&](const auto& d) {
                return d.kind == kind && d.code == code;
            });
        };
        auto check_asm = [&](const char* body, int kind, const char* code, bool expect_ok) {
            CodeCommitResult r;
            const bool ok = commit_assembly_source(doc.raw, 0,
                std::string(".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n") + body + "\n返回 (0)\n", sdk, r);
            return ok == expect_ok && has_code(r, kind, code);
        };
        CodeCommitResult dll_bad, g_dup, dt_dup;
        req(check_asm(".属性 超时, abc", 0, "E1020", false) &&
            check_asm(".属性 超时, -5", 0, "E1020", false) &&
            check_asm(".局部变量 x, 文本型\n.属性 边界编码, GBK", 0, "E1019", false) &&
            check_asm(".属性 边界编码, GBK", 0, "10246", false) &&
            check_asm(".属性 超食, 5000", 1, "W1019", true) &&
            !commit_dll_commands_source(doc.raw, ".版本 2\n.DLL命令 坏, 整数型\n.属性 边界编码, BAD\n.DLL库 k.dll\n.DLL入口 f\n", sdk, dll_bad) &&
            has_code(dll_bad, 0, "E1020") &&
            !commit_globals_source(doc.raw, ".版本 2\n.全局变量 g, 整数型\n.属性 K, 1\n.属性 K, 2\n", sdk, g_dup) &&
            has_code(g_dup, 0, "E3005") &&
            !commit_datatypes_source(doc.raw, ".版本 2\n.数据类型 U\n.属性 易包, A\n.属性 易包, B\n.成员 x, 整数型\n", sdk, dt_dup) &&
            has_code(dt_dup, 0, "E4007"),
            "扩展属性严格校验（E1020/E1019/10246/W1019/E3005/E4007）");

        // @对齐长度（pack）仅在自定义数据类型上补全并校验（自然|1|2|4|8|16）
        CompletionRequest qn_dt; qn_dt.project = &doc.raw; qn_dt.sdk = &sdk; qn_dt.manual_trigger = true;
        qn_dt.role = CompletionCellRole::AttrName; qn_dt.attr_target = edk::attrs::TargetMask::DataType;
        CompletionRequest qn_fn = qn_dt; qn_fn.attr_target = edk::attrs::TargetMask::Handler;
        CompletionRequest qv_pk = qn_dt; qv_pk.role = CompletionCellRole::AttrValue; qv_pk.attr_name = "对齐长度";
        const auto cn_dt = collect_ide_completions(qn_dt);
        const auto cn_fn = collect_ide_completions(qn_fn);
        const auto cv_pk = collect_ide_completions(qv_pk);
        CodeCommitResult dt_ok, dt_bad;
        req(has_completion_label(cn_dt, "对齐长度") && !has_completion_label(cn_fn, "对齐长度") &&
            has_completion_label(cv_pk, "自然") && has_completion_label(cv_pk, "1") &&
            has_completion_label(cv_pk, "2") && has_completion_label(cv_pk, "8") &&
            commit_datatypes_source(doc.raw, ".版本 2\n.数据类型 BmpHdr\n    .属性 对齐长度, 2\n    .成员 bfType, 无符号短整数型\n", sdk, dt_ok) &&
            dt_ok.ok &&
            !commit_datatypes_source(doc.raw, ".版本 2\n.数据类型 BadPack\n    .属性 对齐长度, 3\n    .成员 x, 整数型\n", sdk, dt_bad) &&
            has_code(dt_bad, 0, "E1020") &&
            check_asm(".属性 对齐长度, 4", 0, "E1019", false),
            "@对齐长度 数据类型补全、枚举选项与非法值/目标拦截");

        // @调用约定（calling_convention）仅在子程序与 DLL 命令上补全并校验（默认|C调用|系统调用|快速调用|对象调用|向量调用 + 英文别名）
        CompletionRequest qn_dll = qn_dt; qn_dll.attr_target = edk::attrs::TargetMask::DllCommand;
        CompletionRequest qv_cc = qn_fn; qv_cc.role = CompletionCellRole::AttrValue; qv_cc.attr_name = "调用约定";
        const auto cn_dll = collect_ide_completions(qn_dll);
        const auto cv_cc = collect_ide_completions(qv_cc);
        CodeCommitResult cc_dll_ok, cc_dll_fast_ok, cc_dll_bad, cc_dt_bad, cc_fn_ok;
        req(has_completion_label(cn_fn, "调用约定") && has_completion_label(cn_dll, "调用约定") &&
            !has_completion_label(cn_dt, "调用约定") &&
            has_completion_label(cv_cc, "默认") && has_completion_label(cv_cc, "C调用") &&
            has_completion_label(cv_cc, "系统调用") && has_completion_label(cv_cc, "快速调用") &&
            has_completion_label(cv_cc, "对象调用") && has_completion_label(cv_cc, "向量调用") &&
            commit_assembly_source(doc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n    .属性 调用约定, C调用\n    返回 (0)\n", sdk, cc_fn_ok) &&
            cc_fn_ok.ok &&
            commit_dll_commands_source(doc.raw,
                ".版本 2\n.DLL命令 CFunc, 整数型\n    .属性 调用约定, cdecl\n    .DLL库 test.dll\n    .DLL入口 c_func\n", sdk, cc_dll_ok) &&
            cc_dll_ok.ok &&
            commit_dll_commands_source(doc.raw,
                ".版本 2\n.DLL命令 FastFunc, 整数型\n    .属性 调用约定, fastcall\n    .DLL库 test.dll\n    .DLL入口 fast_fn\n", sdk, cc_dll_fast_ok) &&
            cc_dll_fast_ok.ok &&
            !commit_dll_commands_source(doc.raw,
                ".版本 2\n.DLL命令 BadCc, 整数型\n    .属性 调用约定, pascal\n    .DLL库 test.dll\n    .DLL入口 f\n", sdk, cc_dll_bad) &&
            has_code(cc_dll_bad, 0, "E1020") &&
            !commit_datatypes_source(doc.raw,
                ".版本 2\n.数据类型 BadCcDt\n    .属性 调用约定, C调用\n    .成员 x, 整数型\n", sdk, cc_dt_bad) &&
            has_code(cc_dt_bad, 0, "E1019"),
            "@调用约定 子程序/DLL命令补全、枚举选项与非法值/目标拦截");

        // @静态调用（static_link）仅在 DLL 命令上补全并校验（真|假）
        CodeCommitResult sl_ok, sl_bad, sl_fn_bad;
        req(has_completion_label(cn_dll, "静态调用") && !has_completion_label(cn_fn, "静态调用") &&
            !has_completion_label(cn_dt, "静态调用") &&
            commit_dll_commands_source(doc.raw,
                ".版本 2\n.DLL命令 StaticAdd, 整数型\n    .属性 静态调用, 真\n    .属性 调用约定, C调用\n    .DLL库 mymath\n    .DLL入口 mylib_Add\n", sdk, sl_ok) &&
            sl_ok.ok &&
            !commit_dll_commands_source(doc.raw,
                ".版本 2\n.DLL命令 BadStatic, 整数型\n    .属性 static_link, maybe\n    .DLL库 mymath\n    .DLL入口 f\n", sdk, sl_bad) &&
            has_code(sl_bad, 0, "E1020") &&
            !commit_assembly_source(doc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n    .属性 静态调用, 真\n    返回 (0)\n", sdk, sl_fn_bad) &&
            has_code(sl_fn_bad, 0, "E1019"),
            "@静态调用 DLL命令补全、布尔值校验与目标拦截");
    }

    // 旧版 krnln .ec 与现代 ERT .ec 识别 + 引用升级 + FormatContext::resolve_cmd 回退
    {
        const fs::path ec_dir = tmp / "ec_upgrade";
        fs::create_directories(ec_dir, ec);
        IdeProjectDoc ert_m, leg_m, host;
        create_new_project(ProjectTemplateKind::WinModule, "现代模块", {}, ert_m);
        create_new_project(ProjectTemplateKind::WinModule, "旧版模块", {}, leg_m);
        ert_m.raw.systemInfo.fileType = leg_m.raw.systemInfo.fileType = eobjparse::sections::FileType::Module;
        leg_m.raw.program.libraries[0].raw.clear();
        leg_m.raw.program.libraries[0].file = "krnln";
        leg_m.raw.program.libraries[0].guid = edk::abi::kCoreLibraryGuid;
        const auto p_ert = ec_dir / "modern.ert.ec", p_leg = ec_dir / "legacy_mod.ec";
        const auto b1 = eobjparse::WriteProjectBytes(ert_m.raw), b2 = eobjparse::WriteProjectBytes(leg_m.raw);
        std::ofstream(p_ert, std::ios::binary).write(reinterpret_cast<const char*>(b1.data()), static_cast<std::streamsize>(b1.size()));
        std::ofstream(p_leg, std::ios::binary).write(reinterpret_cast<const char*>(b2.data()), static_cast<std::streamsize>(b2.size()));

        EcModuleSummary s1, s2; std::string e1, e2, uerr;
        create_new_project(ProjectTemplateKind::WinConsole, "Host", {}, host);
        host.raw.moduleRecords.present = true;
        host.raw.moduleRecords.modules.push_back({.name = "旧版模块", .path = "$legacy_mod.ec"});
        req(inspect_ec_module_file(fs_path_to_utf8(p_ert), "", s1, e1) && s1.runtime_kind == EcRuntimeKind::Ert &&
            !s1.suspected_decompiled_recompiled &&
            inspect_ec_module_file(fs_path_to_utf8(p_leg), "", s2, e2) && s2.is_legacy_unencrypted() &&
            !s2.suspected_decompiled_recompiled &&
            derive_ert_module_output_path(fs_path_to_utf8(p_leg)).ends_with("legacy_mod.ert.ec") &&
            update_upgraded_module_reference(host.raw, 0, fs_path_to_utf8(p_ert), fs_path_to_utf8(ec_dir / "host.e"), uerr) &&
            host.raw.moduleRecords.modules[0].path == "$modern.ert.ec",
            "ERT/旧版 .ec 识别、路径推导与 $ 相对引用更新");

        // 疑似反编译后重编译模块探测（反编译匿名占位备注特征）
        IdeProjectDoc decomp_m;
        create_new_project(ProjectTemplateKind::WinModule, "反编译重编译模块", {}, decomp_m);
        decomp_m.raw.systemInfo.fileType = eobjparse::sections::FileType::Module;
        if (!decomp_m.raw.program.assemblies.empty()) {
            decomp_m.raw.program.assemblies[0].name.clear();
            decomp_m.raw.program.assemblies[0].remark = "_-@M<匿名程序集_1>";
        }
        const auto p_decomp = ec_dir / "decompiled_mod.ec";
        const auto b_decomp = eobjparse::WriteProjectBytes(decomp_m.raw);
        std::ofstream(p_decomp, std::ios::binary).write(
            reinterpret_cast<const char*>(b_decomp.data()), static_cast<std::streamsize>(b_decomp.size()));
        EcModuleSummary s_decomp;
        std::string e_decomp;
        req(inspect_ec_module_file(fs_path_to_utf8(p_decomp), "", s_decomp, e_decomp) &&
            s_decomp.suspected_decompiled_recompiled && !s_decomp.archive_warnings.empty(),
            "疑似反编译后重编译 .ec 模块特征探测");

        eobjparse::Project p{};
        p.program.handlers.push_back({.id = 0x04000011u, .name = ""});
        p.program.dllCommands.push_back({.id = 0x0A000022u, .name = ""});
        ec::core::detail::FormatContext fc(p, nullptr, nullptr, nullptr);
        const bool fb_ok = fc.resolve_cmd(0xFFFEu, 0x04000011u) == "子程序_17" &&
                           fc.resolve_cmd(0xFFFDu, 0x0A000022u) == "DLL命令_34";
        fc.sym_names[0x04000011u] = "_sub_11";
        fc.sym_names[0x0A000022u] = "_dll_22";
        req(fb_ok && fc.resolve_cmd(0xFFFEu, 0x04000011u) == "_sub_11" &&
            fc.resolve_cmd(0xFFFDu, 0x0A000022u) == "_dll_22",
            "FormatContext::resolve_cmd 无名私有符号回退");
    }
}

} // namespace easycore_ide::core_selftest
