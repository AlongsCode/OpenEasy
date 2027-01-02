#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_debug_values.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_smart_var.hpp"
#include "ide_core/ide_symbol_rename.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "ide_core/ide_window_types.hpp"
#include "eobjparse/text.hpp"

namespace easycore_ide::core_selftest {

void run_core_tests_compiler(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;

    // JSON 类型解析/无离线回退/链式下标往返/隐藏方法过滤/引号链补全与签名
    {
        IdeProjectDoc doc;
        req(create_new_project(ProjectTemplateKind::WinConsole, "JSON自检", {}, doc), "创建 JSON 测试工程");
        req(resolve_type_name(doc.raw, sdk, "JSON") == edk::abi::kJsonDataType &&
            resolve_type_name(doc.raw, sdk, "Json") == edk::abi::kJsonDataType &&
            ec::core::type_name(doc.raw, edk::abi::kJsonDataType, &sdk) == "JSON" &&
            ec::core::type_name(doc.raw, edk::abi::kJsonDataType, nullptr) == "类型_10034" &&
            format_debug_type_name(edk::abi::kJsonDataType) == "JSON",
            "JSON 类型解析与无 SDK 不伪造离线名");

        // 模拟旧版 51 类型 krnln 替换槽位 0：不伪造 JSON 或离线槽位 0 命令
        {
            SdkMetadataIndex legacy;
            std::vector<SdkCommandMeta> lcmds(694u);
            for (uint32_t i = 0; i < 694u; ++i) {
                lcmds[i].command_id = i;
                lcmds[i].category = 1;
                if (i) lcmds[i].name = "cmd_" + std::to_string(i);
            }
            std::vector<SdkTypeMeta> ltypes(51u);
            for (uint32_t i = 1; i <= 51u; ++i) {
                ltypes[i - 1].type_id = 0x00010000u | i;
                ltypes[i - 1].name = "legacy_" + std::to_string(i);
            }
            SdkLibraryInfo lli;
            lli.slot = 0; lli.file_stem = "krnln"; lli.name = "系统核心支持库";
            legacy.replace_library_metadata(0, std::move(lcmds), std::move(ltypes), {}, std::move(lli));
            req(!legacy.find_type_by_id(edk::abi::kJsonDataType) && !legacy.find_method(edk::abi::kJsonDataType, "解析") &&
                legacy.find_command_by_id(0, 0) && legacy.find_command_by_id(0, 0)->name.empty(),
                "旧版 krnln 槽位 0 替换不复活离线元信息");
        }

        const char* dt_src = ".版本 2\n.数据类型 请求上下文, 公开\n    .成员 载荷, JSON\n";
        const char* asm_src =
            ".程序集 程序集1\n"
            ".子程序 _启动子程序, 整数型\n"
            ".局部变量 j, JSON\n.局部变量 ctx, 请求上下文\n.局部变量 arr, JSON, , \"2\"\n"
            ".局部变量 s, 文本型\n.局部变量 n, 整数型\n"
            "j.解析 (“{\"user\":{\"role\":\"admin\"},\"nums\":[1,2,3]}”)\n"
            "j [\"user\"] [\"role\"] ＝ \"root\"\n"
            "j [\"nums\"] [-1] ＝ 42\n"
            "s ＝ j.取 (\"user\") [\"role\"]\n"
            "s ＝ j [\"user\"].取文本 (\"role\", \"guest\")\n"
            "ctx.载荷 [\"ok\"] ＝ 真\narr [1] [\"k\"] ＝ \"v\"\n"
            "返回 (0)\n";
        CodeCommitResult cr;
        req(commit_globals_source(doc.raw, ".版本 2\n.全局变量 全局配置, JSON, 公开\n", sdk, cr) && cr.ok &&
            commit_datatypes_source(doc.raw, dt_src, sdk, cr) && cr.ok &&
            commit_assembly_source(doc.raw, 0, asm_src, sdk, cr) && cr.ok,
            "编译 JSON 声明、链式/负下标、方法后下标与结构体/数组成员");

        std::string err;
        const std::string jpath = fs_path_to_utf8(tmp / "json_rt.e");
        IdeProjectDoc rel;
        req(save_project_to_file(doc, jpath, err) && load_project_from_file(jpath, "", rel, err), "JSON 工程保存重载");
        const std::string jfmt = ec::core::format_assembly_source(rel.raw, 0, &sdk);
        const std::string jfmt_raw = ec::core::format_assembly_source(rel.raw, 0, nullptr);
        req(jfmt.find("j [\"user\"] [\"role\"] ＝ \"root\"") != std::string::npos &&
            jfmt.find("j [\"nums\"] [-1] ＝ 42") != std::string::npos &&
            jfmt.find("j.取 (\"user\") [\"role\"]") != std::string::npos &&
            jfmt.find("类型_10034") == std::string::npos &&
            jfmt_raw.find("类型_10034") != std::string::npos &&
            commit_assembly_source(rel.raw, 0, jfmt, sdk, cr) && cr.ok,
            "JSON 反编译与二次重编译无损往返");

        auto make_req = [&](std::string_view line, CompletionCellRole role = CompletionCellRole::Statement) {
            CompletionRequest r;
            r.project = &rel.raw; r.sdk = &sdk;
            r.assembly = &rel.raw.program.assemblies[0];
            r.handler = &rel.raw.program.handlers[0];
            r.live_active_source = asm_src; r.live_active_sub = "_启动子程序";
            r.live_extra_sources = {dt_src};
            r.line_utf8 = line; r.caret_byte = line.size(); r.role = role;
            return r;
        };
        const auto rt = collect_ide_completions(make_req("js", CompletionCellRole::TypeDecl));
        const auto rd = collect_ide_completions(make_req("j."));
        const auto rq1 = collect_ide_completions(make_req("j[\"a]b[c\"]."));
        const auto rq2 = collect_ide_completions(make_req("j[“a.b”].取(“x.y”)[“z”]."));
        const auto rq3 = collect_ide_completions(make_req("ctx.载荷[\"meta.v1\"]."));
        const auto sig = resolve_signature_help(make_req("j[\"a.b\"].置 (\"k\", "));
        req(!rt.items.empty() && rt.items[0].label == "JSON" &&
            !has_completion_label(collect_ide_completions(make_req("", CompletionCellRole::TypeDecl)), "无法载入的窗口组件") &&
            has_completion_label(rd, "解析") && !has_completion_label(rd, "构造") && !has_completion_label(rd, "_链式取值") &&
            has_completion_label(rq1, "到文本") && has_completion_label(rq2, "取路径") && has_completion_label(rq3, "置") &&
            sig.active && sig.callee_name == "JSON.置" && sig.active_param == 1,
            "JSON 隐藏方法过滤、含引号/括号接收者链补全与签名");
    }

    // easycl 结构化诊断解析（错误/警告/各类声明定位标签/忽略汇总行）
    {
        IdeProjectDoc ddoc;
        ddoc.loaded = true;
        eobjparse::sections::Assembly a0; a0.id = 0x01010001u; a0.name = "程序集_导出"; a0.members.push_back(0x04010006u);
        eobjparse::sections::Handler h0; h0.id = 0x04010006u; h0.assembly = a0.id; h0.name = "导出函数";
        eobjparse::sections::DataType dt0; dt0.id = 0x05010002u; dt0.name = "学生信息";
        eobjparse::sections::DllCommand dll0; dll0.id = 0x08010003u; dll0.name = "MessageBoxW";
        ddoc.raw.program.assemblies.push_back(a0);
        ddoc.raw.program.handlers.push_back(h0);
        ddoc.raw.program.dataTypes.push_back(dt0);
        ddoc.raw.program.dllCommands.push_back(dll0);

        struct DiagCase {
            const char* line; int kind; const char* code; BuildDiagTargetKind tk;
            uint32_t id; int idx; uint32_t off;
        };
        const DiagCase cases[] = {
            {"错误(10062): 子程序“导出函数”不能返回字节集 (0x04010006 @sub)", 0, "10062", BuildDiagTargetKind::Subroutine, 0x04010006u, -1, 0},
            {"错误(10061): 参数 2 不能可空 (0x04010006 @param:1)", 0, "10061", BuildDiagTargetKind::Parameter, 0x04010006u, 1, 0},
            {"[警告！！] 变量 \"a\" 未指定类型 (0x04010006 @local:0)", 1, "D1007", BuildDiagTargetKind::LocalVariable, 0x04010006u, 0, 0},
            {"!!! 警告：局部变量“x”与程序集变量重名 (0x04010006 @local:1)", 1, "D1008", BuildDiagTargetKind::LocalVariable, 0x04010006u, 1, 0},
            {"警告(D1008): 遮蔽全局变量 (0x01010001 @asmvar:0)", 1, "D1008", BuildDiagTargetKind::AssemblyVariable, 0x01010001u, 0, 0},
            {"警告(D1007): 全局变量未指定类型 (@global:3)", 1, "D1007", BuildDiagTargetKind::GlobalVariable, 0u, 3, 0},
            {"错误(10013): 自定义数据类型“空结构”无成员变量 (0x05010002 @datatype)", 0, "10013", BuildDiagTargetKind::DataType, 0x05010002u, -1, 0},
            {"警告(D1007): 成员未指定类型 (0x05010002 @member:0)", 1, "D1007", BuildDiagTargetKind::DataTypeMember, 0x05010002u, 0, 0},
            {"警告(D1007): DLL 参数未指定类型 (0x08010003 @dllparam:1)", 1, "D1007", BuildDiagTargetKind::DllParameter, 0x08010003u, 1, 0},
            {"!!! 警告：隐式整数窄化 (子程序 导出函数，0x04010006 +0x0)", 1, "ECW", BuildDiagTargetKind::Statement, 0x04010006u, -1, 0},
            {"error: [A0001] 找不到子程序 (0x04010006 +0x18)", 0, "A0001", BuildDiagTargetKind::Statement, 0x04010006u, -1, 0x18u},
        };
        bool all_ok = true;
        for (const auto& c : cases) {
            BuildDiagnostic d; std::string clean;
            const bool p = parse_easycl_diagnostic_line(c.line, ddoc, d, clean);
            const uint32_t actual_id = (c.tk == BuildDiagTargetKind::AssemblyVariable ||
                                        c.tk == BuildDiagTargetKind::DataType ||
                                        c.tk == BuildDiagTargetKind::DataTypeMember ||
                                        c.tk == BuildDiagTargetKind::DllParameter) ? d.owner_id : d.handler_id;
            if (!p || d.kind != c.kind || d.code != c.code || d.target_kind != c.tk ||
                (c.id && actual_id != c.id) || (c.idx >= 0 && d.item_index != c.idx) ||
                (c.off && d.stmt_offset != c.off) || clean.find("@") != std::string::npos) {
                all_ok = false;
            }
        }
        BuildDiagnostic d; std::string clean;
        // 校验中文错误润色（新格式、旧英文格式与链接器错误）
        BuildDiagnostic d_cn{}, d_en{}, d_lnk{};
        std::string c_cn, c_en, c_lnk;
        const bool p_cn = parse_easycl_diagnostic_line(
            "子程序“导出函数”（第 2 条语句，字节偏移 80）编译失败：找不到子程序“DownCallback”（错误 27）（语句：调用 (&DownCallback)）",
            ddoc, d_cn, c_cn);
        const bool p_en = parse_easycl_diagnostic_line(
            "子程序“导出函数”的待编译语句（字节偏移 80）出错，cannot compile saved statement in 导出函数 (error 27, symbol DownCallback)（语句：调用 (&DownCallback)）",
            ddoc, d_en, c_en);
        const bool p_lnk = parse_easycl_diagnostic_line(
            "error LNK2019: unresolved external symbol _foo referenced in function _bar",
            ddoc, d_lnk, c_lnk);
        const bool human_ok =
            p_cn && d_cn.kind == 0 && d_cn.code == "27" &&
            d_cn.handler_id == 0x04010006u && d_cn.target_kind == BuildDiagTargetKind::Statement && d_cn.stmt_offset == 80u &&
            d_cn.message.find("字节偏移") == std::string::npos &&
            d_cn.message.find("找不到子程序") != std::string::npos &&
            p_en && d_en.kind == 0 && d_en.code == "27" &&
            d_en.handler_id == 0x04010006u && d_en.target_kind == BuildDiagTargetKind::Statement && d_en.stmt_offset == 80u &&
            d_en.message.find("cannot compile saved statement") == std::string::npos &&
            d_en.message.find("找不到子程序") != std::string::npos &&
            p_lnk && d_lnk.kind == 0 && d_lnk.message.find("链接失败：") != std::string::npos;
        req(all_ok && human_ok &&
            !parse_easycl_diagnostic_line("语义：程序集 1 / 子程序 7 / 语句 58 / 错误 0 / 警告 0", ddoc, d, clean) &&
            !parse_easycl_diagnostic_line("共 2 条错误，已显示 2 条。", ddoc, d, clean),
            "easycl 诊断行解析与可读性润色（声明标签/偏移/英文润色/汇总行过滤）");
    }

    // 0x0D PackageInfo1（易包完全由 .属性 易包 控制；备注中的逗号绝不误拆为易包）
    {
        IdeProjectDoc doc, rel;
        create_new_project(ProjectTemplateKind::WinConsole, "易包往返", {}, doc);
        const char* src =
            ".版本 2\n.程序集 程序集1\n"
            ".子程序 _启动子程序, 整数型, , 普通备注（含[4, 5，0]逗号）\n返回 (0)\n"
            ".子程序 导出加法, 整数型, 公开, 两数相加\n    .属性 易包, “数学易包”\n返回 (1)\n";
        CodeCommitResult cr;
        std::string err;
        const std::string p = fs_path_to_utf8(tmp / "epk_rt.e");
        const bool ok1 = commit_assembly_source(doc.raw, 0, src, sdk, cr) && cr.ok &&
            save_project_to_file(doc, p, err) && load_project_from_file(p, "", rel, err);
        const std::string fmt1 = ok1 ? ec::core::format_assembly_source(rel.raw, 0, &sdk) : std::string{};
        req(ok1 &&
            rel.raw.packageInfo.present && rel.raw.packageInfo.packageNames.size() == 2 &&
            rel.raw.packageInfo.packageNames[0].empty() &&
            rel.raw.packageInfo.packageNames[1] == "数学易包" &&
            rel.raw.program.handlers[0].remark == "普通备注（含[4, 5，0]逗号）" &&
            fmt1.find(".子程序 导出加法, 整数型, 公开, 两数相加") != std::string::npos &&
            fmt1.find(".属性 易包, “数学易包”") != std::string::npos,
            "0x0D PackageInfo1 易包由 .属性 易包 控制且备注逗号不误拆");

        const char* cleared =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型, , 普通备注\n返回 (0)\n"
            ".子程序 导出加法, 整数型, 公开, 两数相加\n返回 (1)\n";
        req(commit_assembly_source(rel.raw, 0, cleared, sdk, cr) && cr.ok &&
            !rel.raw.packageInfo.present && rel.raw.program.handlers[1].remark == "两数相加",
            "清空 .属性 易包 后移除 PackageInfo1 且保留备注");
    }

    // JSON 字面量 / 数字分隔符 / 64 位精确整数 / 全角运算符 / ≈ 与 ?=
    if (sdk.find_command_by_id(0, 750u) && sdk.find_command_by_id(0, 751u)) {
        IdeProjectDoc doc;
        create_new_project(ProjectTemplateKind::WinConsole, "字面量与运算符", {}, doc);
        CodeCommitResult cr;
        commit_datatypes_source(doc.raw, ".版本 2\n.数据类型 用户结构\n    .成员 姓名, 文本型\n", sdk, cr);
        const char* jlit =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
            ".局部变量 空对象, JSON\n.局部变量 空字节, 字节集\n.局部变量 完整, JSON\n"
            "空对象 ＝ {}\n空字节 ＝ {}\n"
            "完整 ＝ { \"id\": 1, name: \"易\", \"empty\": 空, \"tags\": [1, 2], \"sub\": { \"x\": 3.5 } }\n"
            "返回 (0)\n";
        req(commit_assembly_source(doc.raw, 0, jlit, sdk, cr) && cr.ok, "JSON 字面量与 {} 歧义消解编译");
        const std::string jfmt = ec::core::format_assembly_source(doc.raw, 0, &sdk);
        req(jfmt.find("空对象 ＝ {}") != std::string::npos &&
            jfmt.find("空字节 ＝ {  }") != std::string::npos &&
            jfmt.find("\"name\": \"易\"") != std::string::npos,
            "JSON 对象/数组字面量反向格式化");

        req(!commit_assembly_source(doc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 u, 用户结构\n.局部变量 j, JSON\nj ＝ { \"u\": u }\n返回 (0)\n",
                sdk, cr) &&
            !commit_assembly_source(doc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.子程序 辅, 整数型\n返回 (1)\n.子程序 _启动子程序, 整数型\n.局部变量 j, JSON\nj ＝ [&辅]\n返回 (0)\n",
                sdk, cr),
            "JSON 字面量严格拒绝自定义结构体与子程序指针");

        auto compile_num = [&](std::string_view lit) {
            CodeCommitResult r;
            const std::string s = ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (" + std::string(lit) + ")\n";
            return commit_assembly_source(doc.raw, 0, s, sdk, r) && r.ok && r.diagnostics.empty();
        };
        req(compile_num("1_024 + 0xAB_CD + 1.2_5e0_2") && !compile_num("1__2") && !compile_num("0x_FF") &&
            compile_num("0xFFFF_FFFF_FFFF_FFFE") &&
            ec::core::format_assembly_source(doc.raw, 0, &sdk).find("18446744073709551614") != std::string::npos &&
            compile_num("-9223372036854775808") &&
            ec::core::format_assembly_source(doc.raw, 0, &sdk).find("-9223372036854775808") != std::string::npos,
            "数字分隔符与 64 位整数不经 binary64 舍入往返");

        const char* fw =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
            ".局部变量 甲, 整数型\n.局部变量 乙, 整数型\n.局部变量 标志, 逻辑型\n"
            ".局部变量 矩阵, 整数型, , \"2, 3\"\n"
            "甲 ＝ (80 － 3) × 3 ％ 256\n乙 ＝ 100×2＋10÷2＋17＼5＋17％5\n"
            "标志 ＝ 甲 ＝ 231 且 (“Hello”≈“He”) 且 取反 (“He”?=“Hello”)\n返回 (甲 ＋ 乙)\n";
        req(commit_assembly_source(doc.raw, 0, fw, sdk, cr) && cr.ok && cr.diagnostics.empty() &&
            doc.raw.program.handlers[0].localVariables[3].arrayBounds == std::vector<uint32_t>({2u, 3u}),
            "紧贴全角运算符、右值等号、多维数组与 ≈/?= 编译");
    }

    // 空声明表不产出占位项 + 长文本常量 <文本长度: N> 重命名无损保留
    {
        IdeProjectDoc doc;
        create_new_project(ProjectTemplateKind::WinConsole, "声明表与长文本", {}, doc);
        req(ec::core::format_globals_source(doc.raw, &sdk) == ".版本 2\n\n" &&
            ec::core::format_datatypes_source(doc.raw, &sdk) == ".版本 2\n\n" &&
            ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant) == ".版本 2\n\n",
            "空声明表不生成示例占位行");

        const std::string json_val = "{\n  \"title\": \"日和咖啡\",\n  \"items\": [\"拿铁\"]\n}";
        eobjparse::sections::ResourceConstant rc;
        rc.id = 0x18000011u; rc.kind = edk::ids::ResourceKind::Constant; rc.name = "主界面布局";
        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        rc.decodedValue.text = json_val; rc.decodedValue.textHasNul = true;
        rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, doc.raw.Charset());
        doc.raw.resource.constants.push_back(rc);

        std::string fmt = ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant);
        const std::string ph = "<文本长度: " + std::to_string(json_val.size()) + ">";
        req(fmt.find(".常量 主界面布局, " + ph) != std::string::npos, "多行含引号常量折叠为 <文本长度: N>");
        fmt.replace(fmt.find("主界面布局"), std::string("主界面布局").size(), "主界面布局_改名");
        CodeCommitResult cr;
        req(commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, fmt + ".常量 额外, 42\n", cr) &&
            doc.raw.resource.constants.size() == 2 &&
            doc.raw.resource.constants[0].name == "主界面布局_改名" &&
            doc.raw.resource.constants[0].decodedValue.text == json_val,
            "长文本常量表内重命名无损保留原文");
    }

    // 智能未定义变量类型推导（表驱动覆盖核心推导、下标、成员、前缀路由、×/÷、&&/|| vs &sub）
    {
        IdeProjectDoc doc;
        create_new_project(ProjectTemplateKind::WinForm, "智能变量推导", {}, doc);
        eobjparse::sections::ResourceConstant rc;
        rc.id = 0x18000001u; rc.name = "应用标题"; rc.kind = edk::ids::ResourceKind::Constant;
        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text; rc.decodedValue.text = "Easy";
        doc.raw.resource.constants.push_back(rc);
        if (!doc.raw.resource.forms.empty()) {
            eobjparse::sections::FormUnit u; u.id = 0x16000010u; u.name = "编辑框1";
            if (const auto* tm = sdk.find_type_by_name("编辑框")) u.dataType = tm->type_id;
            doc.raw.resource.forms[0].units.push_back(u);
        }
        const std::string sv_src =
            ".版本 2\n.数据类型 人员\n    .成员 姓名, 文本型\n"
            ".程序集 窗口程序集_启动窗口\n.程序集变量 已定义集, 文本型\n"
            ".子程序 算价, 双精度小数型\n返回 (1)\n"
            ".子程序 取标题, 文本型\n.局部变量 已定义局, 整数型\n.局部变量 员, 人员\n返回 (\"\")\n";
        IdeGeneralSettings set;
        auto run = [&](std::string_view stmt, const IdeGeneralSettings* sp = nullptr) {
            SmartVarRequest r;
            r.statement_utf8 = stmt; r.assembly_source_utf8 = sv_src; r.sub_name_hint = "取标题";
            r.project = &doc.raw; r.sdk = &sdk; r.settings = sp ? sp : &set;
            return analyze_undefined_variables(r);
        };
        struct SvCase { const char* stmt; const char* name; const char* type; bool arr; SmartVarScope scope; };
        const SvCase cases[] = {
            {"s ＝ “中文”", "s", "文本型", false, SmartVarScope::Local},
            {"n ＝ 1_000", "n", "整数型", false, SmartVarScope::Local},
            {"f ＝ 1_234.5_6", "f", "双精度小数型", false, SmartVarScope::Local},
            {"raw ＝ { 1, 2 }", "raw", "字节集", false, SmartVarScope::Local},
            {"分段 ＝ 分割文本 (\"a,b\", \",\")", "分段", "文本型", true, SmartVarScope::Local},
            {"总计 ＝ 算价 ()", "总计", "双精度小数型", false, SmartVarScope::Local},
            {"返回 (待返)", "待返", "文本型", false, SmartVarScope::Local},
            {"数据组 [1] ＝ \"abc\"", "数据组", "文本型", true, SmartVarScope::Local},
            {"加入成员 (文本组, \"hi\")", "文本组", "文本型", true, SmartVarScope::Local},
            {"窗标题 ＝ 编辑框1.内容", "窗标题", "文本型", false, SmartVarScope::Local},
            {"名值 ＝ 员.姓名", "名值", "文本型", false, SmartVarScope::Local},
            {"常值 ＝ #应用标题", "常值", "文本型", false, SmartVarScope::Local},
            {"g_计数 ＝ 1", "g_计数", "整数型", false, SmartVarScope::Global},
            {"m_状态 ＝ 真", "m_状态", "逻辑型", false, SmartVarScope::Assembly},
            {"g_ ＝ 1", "g_", "整数型", false, SmartVarScope::Local},
            {"回调 ＝ &算价", "回调", "子程序指针", false, SmartVarScope::Local},
        };
        bool sv_ok = true;
        for (const auto& c : cases) {
            const auto v = run(c.stmt);
            if (v.size() != 1 || v[0].name != c.name || v[0].inferred_type != c.type ||
                v[0].inferred_array != c.arr || v[0].default_scope != c.scope) sv_ok = false;
        }
        const auto c_mul = run("总额 ＝ 单价×数量");
        const auto c_div = run("比率 ＝ 分子÷分母");
        const auto c_mix = run("复合 ＝ (左真&&右真) && (回调 ＝ &算价)");
        const auto c_like = run("命中 ＝ 原文≈“Hi”");
        const auto c_dup = run("甲 ＝ 甲 ＋ 1");
        const auto c_skip = run("如果真 (已定义局 ＝ 1 且 已定义集 ≠ \"\") ' 注释里未定义");
        req(sv_ok &&
            c_mul.size() == 3 && c_mul[0].inferred_type == "整数型" &&
            c_div.size() == 3 && c_div[0].inferred_type == "双精度小数型" &&
            c_mix.size() == 4 && c_mix[0].inferred_type == "逻辑型" && c_mix[3].inferred_type == "子程序指针" &&
            c_like.size() == 2 && c_like[0].inferred_type == "逻辑型" && c_like[1].inferred_type == "文本型" &&
            c_dup.size() == 1 && c_skip.empty(),
            "智能未定义变量推导（字面量/下标/成员/前缀路由/×÷/&& vs &子程序/去重）");
    }

    // @定时执行 与跨平台 定时器 类型编译
    {
        const auto* st = sdk.find_attr_schema("定时执行");
        IdeProjectDoc tdoc;
        create_new_project(ProjectTemplateKind::WinConsole, "定时器自检", {}, tdoc);
        CodeCommitResult tr;
        const char* tsrc =
            ".版本 2\n.程序集 程序集1\n.程序集变量 定时, 定时器\n"
            ".子程序 _启动子程序, 整数型\n定时.启动 (100, &滴答)\n定时.停止 ()\n停止定时任务 (&心跳)\n返回 (0)\n"
            ".子程序 滴答\n返回 ()\n"
            ".子程序 心跳, 逻辑型\n.属性 定时执行, 100\n返回 (假)\n";
        req(st && sdk.find_attr_schema("interval") == st &&
            resolve_type_name(tdoc.raw, sdk, "EasyTimer") == edk::abi::kTimerDataType &&
            commit_assembly_source(tdoc.raw, 0, tsrc, sdk, tr) && tr.ok,
            "@定时执行 Schema 与 定时器 跨平台类型编译");
    }

    // 窗口成员访问（同窗/跨窗控件、菜单、程序集变量）+ 隐式根窗口属性/方法 W2001 + 非窗口拒绝 + GBK source_charset
    {
        IdeProjectDoc fdoc;
        create_new_project(ProjectTemplateKind::WinForm, "窗口成员自检", {}, fdoc);
        size_t main_asm = 0, f2_idx = 0, f2_asm = 0;
        ensure_form_assembly(fdoc.raw, 0, main_asm);
        const auto* btn_meta = sdk.find_type_by_name("按钮");
        {
            auto& f0 = fdoc.raw.resource.forms[0];
            eobjparse::sections::FormUnit ch;
            ch.id = 0x16010010u; ch.dataType = btn_meta ? btn_meta->type_id : 0x0002000Bu;
            ch.name = "目录_命令列表"; ch.parent = f0.units.front().id;
            f0.units.push_back(std::move(ch));
            eobjparse::sections::FormMenu m;
            m.id = 0x26010020u; m.dataType = edk::ids::kFormMenuDataType; m.name = "菜单_管理"; m.caption = "管理";
            f0.menus.push_back(std::move(m));
        }
        std::string f2_name, rn_err;
        insert_new_form(fdoc.raw, f2_name, f2_idx, f2_asm, false);
        rename_form(fdoc.raw, f2_idx, "_分类窗口", rn_err);
        ensure_form_assembly(fdoc.raw, f2_idx, f2_asm);
        {
            auto& f2 = fdoc.raw.resource.forms[f2_idx];
            eobjparse::sections::FormUnit ch2;
            ch2.id = 0x16010030u; ch2.dataType = btn_meta ? btn_meta->type_id : 0x0002000Bu;
            ch2.name = "按钮_确定"; ch2.parent = f2.units.front().id;
            f2.units.push_back(std::move(ch2));
        }
        CodeCommitResult cr;
        commit_datatypes_source(fdoc.raw, ".版本 2\n.数据类型 范围结构\n    .成员 上限, 整数型\n", sdk, cr);
        const size_t cls_idx = insert_new_assembly(fdoc.raw, true);
        fdoc.raw.program.assemblies[cls_idx].name = "表格类";
        commit_assembly_source(fdoc.raw, cls_idx, ".版本 2\n.程序集 表格类\n.子程序 加入, 整数型, 公开\n返回 (1)\n", sdk, cr);
        commit_assembly_source(fdoc.raw, f2_asm,
            ".版本 2\n.程序集 " + fdoc.raw.program.assemblies[f2_asm].name +
            "\n.程序集变量 集_范围, 范围结构\n.子程序 窗口初始化\n集_范围.上限 ＝ 1\n.子程序 _共用事件\n返回 ()\n", sdk, cr);

        const std::string win_src =
            ".版本 2\n.程序集 " + fdoc.raw.program.assemblies[main_asm].name + "\n"
            ".程序集变量 , 整数型\n.程序集变量 集_表, 表格类\n"
            ".子程序 _共用事件\n可视 ＝ 真\n"
            ".子程序 测成员, 整数型\n.局部变量 计, 整数型\n"
            "窗口初始化 ()\n_启动窗口.目录_命令列表.标题 ＝ “条”\n菜单_管理.禁止 ＝ 假\n"
            "_分类窗口.按钮_确定.标题 ＝ “定”\n计 ＝ _启动窗口.集_表.加入 ()\n"
            "_分类窗口.集_范围.上限 ＝ 10\n宽度 ＝ 宽度 ＋ 10\n移动 (0, 0, 400, 300)\n返回 (计 ＋ 取窗口句柄 ())\n";
        CodeCommitResult cr_main;
        const bool ok_m = commit_assembly_source(fdoc.raw, main_asm, win_src, sdk, cr_main);
        const auto err_cnt = [&](const CodeCommitResult& r) {
            return std::count_if(r.diagnostics.begin(), r.diagnostics.end(), [](const auto& d) { return d.kind == 0; });
        };
        const auto has_w2001 = [&](const CodeCommitResult& r, std::string_view s) {
            return std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [&](const auto& d) {
                return d.kind == 1 && d.code == "W2001" && d.message.find(s) != std::string::npos;
            });
        };
        req(ok_m && cr_main.ok && err_cnt(cr_main) == 0 &&
            fdoc.raw.program.assemblies[main_asm].variableList.size() == 1 &&
            has_w2001(cr_main, "_启动窗口.宽度") && has_w2001(cr_main, "_启动窗口.移动 ()") &&
            has_w2001(cr_main, "_启动窗口.取窗口句柄 ()"),
            "同/跨窗成员、空变量行跳过与隐式根属性/方法非阻塞 W2001");

        // 显式窗口对象访问零警告；原版空根单元名下裸属性往返
        {
            eobjparse::Project copy = fdoc.raw;
            CodeCommitResult cr_ex;
            const std::string ex_src =
                ".版本 2\n.程序集 " + copy.program.assemblies[main_asm].name +
                "\n.子程序 显式, 整数型\n_启动窗口.宽度 ＝ _启动窗口.宽度 ＋ 10\n_启动窗口.移动 (0, 0, 100, 100)\n返回 (_启动窗口.取窗口句柄 ())\n";
            req(commit_assembly_source(copy, main_asm, ex_src, sdk, cr_ex) && cr_ex.ok && cr_ex.diagnostics.empty(),
                "显式窗口对象访问零 W2001 警告");
        }
        fdoc.raw.resource.forms[0].units[0].name.clear();
        const std::string fmt_classic = ec::core::format_assembly_source(fdoc.raw, main_asm, &sdk);
        CodeCommitResult cr_rt;
        req(fmt_classic.find("宽度 ＝ 宽度 ＋ 10") != std::string::npos &&
            fmt_classic.find("_启动窗口.集_表.加入") != std::string::npos &&
            fmt_classic.find("成员_") == std::string::npos &&
            commit_assembly_source(fdoc.raw, main_asm, fmt_classic, sdk, cr_rt) && cr_rt.ok && err_cnt(cr_rt) == 0,
            "空根单元名隐式根属性与窗口成员链式反编译往返");

        // 普通程序集：唯一非公开窗口子程序可裸调，多窗口重名按歧义拒绝；非窗口程序集拒绝裸 宽度
        const size_t ord_idx = insert_new_assembly(fdoc.raw, false);
        fdoc.raw.program.assemblies[ord_idx].name = "普通集";
        CodeCommitResult cr_ok, cr_amb, cr_bad1, cr_bad2;
        IdeProjectDoc uni_doc;
        create_new_project(ProjectTemplateKind::UniversalApp, "UniNoImplicit", {}, uni_doc);
        req(commit_assembly_source(fdoc.raw, ord_idx, ".版本 2\n.程序集 普通集\n.子程序 A\n窗口初始化 ()\n", sdk, cr_ok) && cr_ok.ok &&
            !commit_assembly_source(fdoc.raw, ord_idx, ".版本 2\n.程序集 普通集\n.子程序 B\n_共用事件 ()\n", sdk, cr_amb) &&
            !commit_assembly_source(fdoc.raw, cls_idx, ".版本 2\n.程序集 表格类\n.子程序 C\n宽度 ＝ 10\n", sdk, cr_bad1) &&
            !commit_assembly_source(uni_doc.raw, 0,
                ".版本 2\n.程序集 " + uni_doc.raw.program.assemblies[0].name + "\n.子程序 D\n宽度 ＝ 10\n", sdk, cr_bad2),
            "跨窗非公开子程序唯一/歧义解析及非 Win32 窗口拒绝裸根属性");

        // GBK 原件加载升级内存 UTF-8 后保留 source_charset=Gbk
        IdeProjectDoc gbk_src, loaded_gbk;
        create_new_project(ProjectTemplateKind::WinConsole, "GbkTrust", {}, gbk_src);
        gbk_src.raw.systemInfo.charset = eobjparse::text::Charset::Gbk;
        eobjparse::WriteProjectOptions wopt; wopt.targetCharset = eobjparse::text::Charset::Gbk;
        const auto gbk_bytes = eobjparse::WriteProjectBytes(gbk_src.raw, wopt);
        const fs::path gp = tmp / "legacy_gbk_trust.e";
        std::ofstream(gp, std::ios::binary).write(reinterpret_cast<const char*>(gbk_bytes.data()),
                                                  static_cast<std::streamsize>(gbk_bytes.size()));
        LoadProjectInfo linfo; std::string lerr;
        req(load_project_from_file(fs_path_to_utf8(gp), "", loaded_gbk, lerr, &linfo) &&
            linfo.upgraded_from_gbk && loaded_gbk.raw.Charset() == eobjparse::text::Charset::Utf8 &&
            loaded_gbk.source_charset == eobjparse::text::Charset::Gbk,
            "GBK 工程升级 UTF-8 后保留原始 source_charset=Gbk");

        // ERT 工程中 Win32 组件的 PropertyKind::Font（如 画板.字体）自动重绑至 win32::字体，
        // 支持链式读写 `某画板.字体.字体大小 = 18`、反编译往返与点号补全。
        {
            const auto* canvas_t = sdk.find_type_by_name("画板");
            const auto* font_t = sdk.find_type_by_name("字体");
            const auto* font_prop = canvas_t ? sdk.find_property(canvas_t->type_id, "字体") : nullptr;
            eobjparse::Project copy = fdoc.raw;
            CodeCommitResult cr_font;
            const std::string font_src =
                ".版本 2\n.程序集 " + copy.program.assemblies[main_asm].name +
                "\n.子程序 画棋子序号\n.参数 某画板, 画板\n.局部变量 字号, 整数型\n"
                "某画板.字体.字体大小 = 18\n"
                "某画板.字体.字体名称 = \"微软雅黑\"\n"
                "字号 = 某画板.字体.字体大小\n";
            const bool ok_f = commit_assembly_source(copy, main_asm, font_src, sdk, cr_font);
            const std::string fmt_f = ec::core::format_assembly_source(copy, main_asm, &sdk);
            CompletionRequest cq;
            cq.project = &copy;
            cq.sdk = &sdk;
            cq.assembly = &copy.program.assemblies[main_asm];
            cq.live_active_source = font_src;
            cq.live_active_sub = "画棋子序号";
            cq.line_utf8 = "某画板.字体.";
            cq.caret_byte = cq.line_utf8.size();
            cq.manual_trigger = true;
            const auto comp = collect_ide_completions(cq);
            const auto has_cand = [&](std::string_view n) {
                return std::ranges::any_of(comp.items, [&](const auto& it) { return it.label == n; });
            };
            req(canvas_t && font_t && font_prop && font_prop->value_type == font_t->type_id &&
                ok_f && cr_font.ok && err_cnt(cr_font) == 0 &&
                fmt_f.find("某画板.字体.字体大小 ＝ 18") != std::string::npos &&
                fmt_f.find("某画板.字体.字体名称 ＝ \"微软雅黑\"") != std::string::npos &&
                has_cand("字体大小") && has_cand("字体名称"),
                "ERT 工程组件 Font 属性重绑 win32::字体（某画板.字体.字体大小 读写/往返/补全）");
        }

        // 功能型窗口组件（WindowUnit | FunctionProvider，如 时钟）按标志位继承生命周期方法 销毁(216)，
        // 不继承视觉方法（如 移动），菜单不继承任何窗口基类方法。
        {
            const auto* timer_t = sdk.find_type_by_name("时钟");
            const auto* destroy_m = timer_t ? sdk.find_method(timer_t->type_id, "销毁") : nullptr;
            const auto* move_m = timer_t ? sdk.find_method(timer_t->type_id, "移动") : nullptr;
            const uint32_t root_t = window_root_type(&sdk);
            const uint32_t menu_t = window_menu_type(root_t);
            const auto* menu_destroy = menu_t ? sdk.find_method(menu_t, "销毁") : nullptr;
            req(timer_t && destroy_m && destroy_m->command_id == 216u &&
                move_m == nullptr && menu_destroy == nullptr,
                "FunctionProvider 组件按标志位继承 销毁(216) 且排除视觉方法与菜单");
        }

        // 原生十六进制/二进制字面量 + 复合赋值 (+=/-=/*=//=/\=/%=) + 自增/自减 (++/--) 编译与往返
        {
            IdeProjectDoc op_doc;
            create_new_project(ProjectTemplateKind::WinConsole, "OpSugar", {}, op_doc);
            const std::string src =
                ".版本 2\n"
                ".程序集 程序集1\n"
                ".子程序 _启动子程序, 整数型\n"
                ".局部变量 计数, 整数型\n"
                ".局部变量 文本值, 文本型\n"
                ".局部变量 列表, 整数型, , \"2\"\n"
                ".局部变量 兼容, 整数型\n"
                "计数 = 0x1A\n"
                "计数 += 0b101\n"
                "计数 -= 1\n"
                "计数 *= 2\n"
                "计数 \\= 3\n"
                "计数 %= 7\n"
                "计数++\n"
                "++计数\n"
                "计数--\n"
                "--计数\n"
                "计数 ＋＝ 1\n"
                "计数＋＋\n"
                "计数－－\n"
                "文本值 = \"你好\"\n"
                "文本值 += \"世界\"\n"
                "列表 [1] = 10\n"
                "列表 [1] += 5\n"
                "列表 [1]++\n"
                "兼容 = 1--2\n"
                "返回 (计数)\n";
            CodeCommitResult cr_op;
            const bool committed = commit_assembly_source(op_doc.raw, 0, src, sdk, cr_op);
            const std::string fmt_op = ec::core::format_assembly_source(op_doc.raw, 0, &sdk);
            const bool fmt_ok = fmt_op.find("计数 ＝ 26") != std::string::npos &&
                                fmt_op.find("计数 ＝ 计数 ＋ 5") != std::string::npos &&
                                fmt_op.find("计数 ＝ 计数 ＋ 1") != std::string::npos &&
                                fmt_op.find("文本值 ＝ 文本值 ＋ \"世界\"") != std::string::npos &&
                                fmt_op.find("列表 [1] ＝ 列表 [1] ＋ 5") != std::string::npos &&
                                fmt_op.find("兼容 ＝ 1 ＋ 2") != std::string::npos;
            req(committed && cr_op.ok && err_cnt(cr_op) == 0 && fmt_ok,
                "原生 0x/0b 字面量、复合赋值 (+=/-=/*=/\\=/%=) 与 ++/-- 语义编译和 legacy 1--2 兼容");
        }

        // 模块偏好持久化 (autoLoad / favorites / passwords) + 本地 ecom 命令搜索 + 缺失模块智能匹配新版
        {
            const fs::path mod_dir = tmp / "ecom_catalog_test";
            std::error_code ec;
            fs::create_directories(mod_dir, ec);

            auto write_test_ec = [&](const std::string& filename, const std::string& sub_name) -> fs::path {
                IdeProjectDoc mdoc;
                create_new_project(ProjectTemplateKind::WinModule, "精易模块", {}, mdoc);
                CodeCommitResult mcr;
                const std::string msrc =
                    ".版本 2\n.程序集 模块集\n.子程序 " + sub_name + ", 整数型, 公开\n返回 (42)\n";
                (void)commit_assembly_source(mdoc.raw, 0, msrc, sdk, mcr);
                const fs::path p = mod_dir / utf8_to_fs_path(filename);
                std::string serr;
                (void)write_project_snapshot(mdoc, fs_path_to_utf8(p), serr);
                return p;
            };
            const fs::path ec_v9 = write_test_ec("精易模块[v9.1.0].ec", "旧版接口");
            const fs::path ec_v11 = write_test_ec("精易模块[v11.1.5].ec", "进程_极速查询ID");

            const std::string settings_path = fs_path_to_utf8(tmp / "modules_pref_settings.json");
            IdeGeneralSettings gs;
            gs.modules_settings_explicit = true;
            gs.auto_load_modules = {fs_path_to_utf8(ec_v11)};
            gs.favorite_modules = {fs_path_to_utf8(ec_v11)};
            gs.saved_module_passwords[normalize_ide_module_pref_key(fs_path_to_utf8(ec_v11))] = "secret123";
            gs.hide_ecom_modules = true;
            gs.sort_modules_by_name = true;
            req(save_ide_general_settings(gs, nullptr, settings_path), "保存模块偏好至 settings.json");
            const IdeGeneralSettings loaded_gs = load_ide_general_settings(settings_path);
            const bool prefs_ok =
                loaded_gs.auto_load_modules.size() == 1u &&
                loaded_gs.favorite_modules.size() == 1u &&
                loaded_gs.hide_ecom_modules &&
                loaded_gs.sort_modules_by_name &&
                lookup_saved_module_password(loaded_gs.saved_module_passwords, fs_path_to_utf8(ec_v11)) == "secret123";

            invalidate_local_ec_module_cache();
            const auto catalog = scan_local_ec_modules({fs_path_to_utf8(mod_dir)}, loaded_gs.saved_module_passwords, true);
            const auto hits_pinyin = search_module_catalog(catalog, "jymk");
            const auto hits_cmd = search_module_catalog(catalog, "进程_极速查询ID");
            const bool search_ok = catalog.size() == 2u &&
                                   !hits_pinyin.empty() &&
                                   hits_cmd.size() == 1u &&
                                   hits_cmd.front().matched_symbol == "进程_极速查询ID";

            const auto auto_match = find_best_module_replacement(
                "精易模块", "C:\\old_dir\\精易模块[v8.0.0].ec", catalog);
            const bool match_ok = auto_match.has_value() &&
                                  auto_match->matched_file_name == "精易模块[v11.1.5].ec" &&
                                  normalize_module_stem_for_match("精易模块[v9.1.0].ec") ==
                                      normalize_module_stem_for_match("精易模块[v11.1.5].ec");
            req(prefs_ok && search_ok && match_ok,
                "模块偏好持久化、ecom 公开命令联合搜索与缺失模块按基名自动匹配最高版本");
        }

        // 符号声明改名自动同步引擎：作用域、局部遮蔽、字符串/注释/字段/常量/类型列保护
        {
            const bool valid_ok =
                is_valid_rename_identifier("E在目录找支持库文") &&
                is_valid_rename_identifier("_abc123") &&
                !is_valid_rename_identifier("") &&
                !is_valid_rename_identifier("1abc") &&
                !is_valid_rename_identifier("如果真") &&
                !is_valid_rename_identifier("整数型") &&
                !is_valid_rename_identifier("a+b");

            // 1. 子程序重命名（含流控表达式、&地址、程序集::限定、字符串/注释/字段/其他模块保护）
            const std::string sub_src =
                ".版本 2\n"
                ".程序集 易工程解包\n"
                ".子程序 E在目录找支持库文, 文本型\n"
                ".参数 目录, 文本型\n"
                ".局部变量 候选, 文本型\n"
                ".如果真 (E在目录找支持库文件 (目录) ≠ “E在目录找支持库文件”)\n"
                "    候选 ＝ 易工程解包::E在目录找支持库文件 (目录) ＋ 其他集::E在目录找支持库文件 (目录)\n"
                "    候选 ＝ 对象.E在目录找支持库文件 ＋ #E在目录找支持库文件 ' E在目录找支持库文件 ()\n"
                "    候选 ＝ E在目录找支持库文件扩展 (目录)\n"
                "    取地址 (&E在目录找支持库文件)\n"
                ".如果真结束\n";
            SymbolRenameRequest sub_req;
            sub_req.kind = SymbolRenameKind::Subroutine;
            sub_req.old_name = "E在目录找支持库文件";
            sub_req.new_name = "E在目录找支持库文";
            sub_req.owner_assembly = "易工程解包";
            const auto sub_r = rename_symbol_in_assembly_source(sub_src, sub_req, true);
            const bool sub_ok =
                sub_r.changed && sub_r.replacements == 3 &&
                sub_r.source_utf8.find(".如果真 (E在目录找支持库文 (目录) ≠ “E在目录找支持库文件”)") != std::string::npos &&
                sub_r.source_utf8.find("易工程解包::E在目录找支持库文 (目录) ＋ 其他集::E在目录找支持库文件 (目录)") != std::string::npos &&
                sub_r.source_utf8.find("对象.E在目录找支持库文件 ＋ #E在目录找支持库文件 ' E在目录找支持库文件 ()") != std::string::npos &&
                sub_r.source_utf8.find("E在目录找支持库文件扩展 (目录)") != std::string::npos &&
                sub_r.source_utf8.find("取地址 (&E在目录找支持库文)") != std::string::npos;

            // 2. 局部变量 / 参数重命名仅限当前子程序，程序集变量跳过局部遮蔽
            const std::string var_src =
                ".版本 2\n"
                ".程序集 测试集\n"
                ".程序集变量 计数, 整数型\n"
                ".子程序 甲\n"
                ".局部变量 x, 整数型\n"
                "x ＝ x ＋ 计数 ＋ 对象.x ＋ #x\n"
                ".子程序 乙\n"
                ".局部变量 x, 整数型\n"
                ".局部变量 计数, 整数型\n"
                "x ＝ 计数 ＋ 1\n"
                ".子程序 丙\n"
                "计数 ＝ 计数 ＋ 2\n";
            SymbolRenameRequest loc_req;
            loc_req.kind = SymbolRenameKind::LocalVar;
            loc_req.old_name = "x";
            loc_req.new_name = "新局部";
            loc_req.enclosing_sub = "甲";
            const auto loc_r = rename_symbol_in_assembly_source(var_src, loc_req, true);
            const bool loc_ok =
                loc_r.changed && loc_r.replacements == 2 &&
                loc_r.source_utf8.find("新局部 ＝ 新局部 ＋ 计数 ＋ 对象.x ＋ #x") != std::string::npos &&
                loc_r.source_utf8.find("x ＝ 计数 ＋ 1") != std::string::npos;

            SymbolRenameRequest asmvar_req;
            asmvar_req.kind = SymbolRenameKind::AssemblyVar;
            asmvar_req.old_name = "计数";
            asmvar_req.new_name = "总计数";
            const auto av_r = rename_symbol_in_assembly_source(var_src, asmvar_req, true);
            const bool av_ok =
                av_r.changed && av_r.replacements == 3 &&
                av_r.source_utf8.find("x ＝ x ＋ 总计数 ＋ 对象.x ＋ #x") != std::string::npos &&
                av_r.source_utf8.find("x ＝ 计数 ＋ 1") != std::string::npos &&
                av_r.source_utf8.find("总计数 ＝ 总计数 ＋ 2") != std::string::npos;

            // 3. 常量仅替换 #旧名，自定义数据类型仅替换类型列（保留备注逗号）
            const std::string ct_src =
                ".版本 2\n"
                ".程序集 类型集\n"
                ".程序集变量 项, 旧结构, , , 说明, 含逗号\n"
                ".子程序 处理, 旧结构\n"
                ".参数 入参, 旧结构\n"
                "旧常量 ＝ #旧常量 ＋ 对象.旧常量\n";
            SymbolRenameRequest const_req;
            const_req.kind = SymbolRenameKind::Constant;
            const_req.old_name = "旧常量";
            const_req.new_name = "新常量";
            const auto cr_res = rename_symbol_in_assembly_source(ct_src, const_req, false);
            const bool const_ok =
                cr_res.changed && cr_res.replacements == 1 &&
                cr_res.source_utf8.find("旧常量 ＝ #新常量 ＋ 对象.旧常量") != std::string::npos;

            SymbolRenameRequest dt_req;
            dt_req.kind = SymbolRenameKind::DataType;
            dt_req.old_name = "旧结构";
            dt_req.new_name = "新结构";
            const auto dt_res = rename_symbol_in_assembly_source(ct_src, dt_req, false);
            const bool dt_ok =
                dt_res.changed && dt_res.replacements == 3 &&
                dt_res.source_utf8.find(".程序集变量 项, 新结构, , , 说明, 含逗号") != std::string::npos &&
                dt_res.source_utf8.find(".子程序 处理, 新结构") != std::string::npos &&
                dt_res.source_utf8.find(".参数 入参, 新结构") != std::string::npos;

            const std::string tbl_src =
                ".版本 2\n"
                ".全局变量 列表, 旧结构, 公开, \"0\", 全局备注\n"
                ".成员 字段, 旧结构, , , 成员备注\n";
            const auto tbl_res = rename_type_in_decl_table_source(tbl_src, "旧结构", "新结构");
            const bool tbl_ok =
                tbl_res.changed && tbl_res.replacements == 2 &&
                tbl_res.source_utf8.find(".全局变量 列表, 新结构, 公开, \"0\", 全局备注") != std::string::npos &&
                tbl_res.source_utf8.find(".成员 字段, 新结构, , , 成员备注") != std::string::npos;

            req(valid_ok && sub_ok && loc_ok && av_ok && const_ok && dt_ok && tbl_ok,
                "符号声明改名同步引擎（子程序/参数/局部/程序集变量遮蔽/#常量/数据类型列与字面量注释保护）");

            // 窗口组件改名同步：事件处理子程序 + 窗内裸引用/限定引用 + 事件自调用 + 跨程序集窗体限定引用
            const std::string form_src =
                ".版本 2\n"
                ".程序集 窗口程序集_启动窗口\n\n"
                ".子程序 _按钮111_被单击\n"
                "按钮111.标题 ＝ “按钮111” ' 按钮111\n"
                "_启动窗口.按钮111.禁止 ＝ 假\n\n"
                ".子程序 _按钮111_鼠标左键被按下, 逻辑型\n"
                ".参数 横向位置, 整数型\n"
                "_按钮111_被单击 ()\n"
                "返回 (真)\n\n"
                ".子程序 局部遮蔽\n"
                ".局部变量 按钮111, 整数型\n"
                "按钮111 ＝ 1\n"
                "_启动窗口.按钮111.可视 ＝ 真\n";
            const auto fu_own = rename_form_unit_in_assembly_source(
                form_src, "_启动窗口", "按钮111", "按钮122", true);
            const std::string other_src =
                ".版本 2\n"
                ".程序集 程序集1\n"
                ".子程序 跨窗改标题\n"
                "_启动窗口.按钮111.标题 ＝ \"ok\"\n"
                "其他窗.按钮111.标题 ＝ \"keep\"\n"
                "按钮111 ＝ 1\n";
            const auto fu_other = rename_form_unit_in_assembly_source(
                other_src, "_启动窗口", "按钮111", "按钮122", false);
            const bool fu_ok =
                fu_own.changed && fu_own.event_handlers_renamed == 2 &&
                fu_own.source_utf8.find(".子程序 _按钮122_被单击") != std::string::npos &&
                fu_own.source_utf8.find(".子程序 _按钮111_被单击") == std::string::npos &&
                fu_own.source_utf8.find(".子程序 _按钮122_鼠标左键被按下, 逻辑型") != std::string::npos &&
                fu_own.source_utf8.find("按钮122.标题 ＝ “按钮111” ' 按钮111") != std::string::npos &&
                fu_own.source_utf8.find("_启动窗口.按钮122.禁止 ＝ 假") != std::string::npos &&
                fu_own.source_utf8.find("_按钮122_被单击 ()") != std::string::npos &&
                fu_own.source_utf8.find(".局部变量 按钮111, 整数型\n按钮111 ＝ 1\n_启动窗口.按钮122.可视 ＝ 真") != std::string::npos &&
                fu_other.changed && fu_other.ref_replacements == 1 &&
                fu_other.source_utf8.find("_启动窗口.按钮122.标题 ＝ \"ok\"") != std::string::npos &&
                fu_other.source_utf8.find("其他窗.按钮111.标题 ＝ \"keep\"") != std::string::npos &&
                fu_other.source_utf8.find("按钮111 ＝ 1") != std::string::npos;
            req(fu_ok, "窗口组件改名同步（事件子程序改名、窗内/跨窗引用、遮蔽与字符串注释保护）");
        }
    }
}

} // namespace easycore_ide::core_selftest
