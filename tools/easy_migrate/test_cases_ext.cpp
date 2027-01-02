#include "migration.hpp"
#include "ez_export.hpp"
#include "easy_lang/ez_compiler.hpp"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/ui_dsl.hpp"
#include "easy_libmeta/meta_json_io.hpp"
#include "edk/form_layout.hpp"
#include <edk/lib_package.hpp>
#include "eobjparse/universal_controls.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_window_types.hpp"
#include "eobjparse/binary_io.hpp"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "test_helpers.hpp"

using namespace migrate;
#define REQ EM_TEST_REQ

namespace migrate::test_detail {

Result run_extended_unit_tests() {
    // 9. 旧版 DLL @边界编码=GBK 注入（GBK .e / GBK .ec / UTF-8 .e / Linux）
    {
        auto make_base = [](eobjparse::text::Charset cs, sec::FileType ft, sec::CompileTarget target) {
            Project p;
            p.hasSystemInfo = true; p.systemInfo.charset = cs; p.systemInfo.fileType = ft; p.systemInfo.target = target;
            p.hasProgram = true;
            p.program.libraries.push_back({.guid = edk::abi::kCoreLibraryGuid, .wellFormed = true, .file = "krnln", .name = "核心库"});
            p.program.libraryRequirements.push_back({1u, 1u, 1u});
            auto blobs = sec::EncodeLibraryRequirements(p.program.libraryRequirements);
            p.program.libMinCmdCountsRaw = std::move(blobs.commandCounts);
            p.program.libMinTypeCountsRaw = std::move(blobs.typeCounts);
            p.program.libMinConstCountsRaw = std::move(blobs.constantCounts);
            p.program.assemblies.push_back({.id = 0x09000001u, .name = "程序集1"});
            return p;
        };

        auto raw_gbk = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        raw_gbk.program.dataTypes = {
            {.id = 0x41000001u, .memberCount = 1, .memberList = {make_var(0x35000002u, edk::abi::sdt_text, "名")}, .name = "内层"},
            {.id = 0x41000002u, .memberCount = 1, .memberList = {make_var(0x35000004u, 0x41000001u, "内")}, .name = "外层"},
            {.id = 0x41000003u, .memberCount = 1, .memberList = {make_var(0x35000006u, 0x41000004u, "下")}, .name = "环A"},
            {.id = 0x41000004u, .memberCount = 1, .memberList = {make_var(0x35000007u, 0x41000003u, "回")}, .name = "环B"},
            {.id = 0x41000005u, .memberCount = 2, .memberList = {make_var(0x35000008u, 0x41000005u, "自"), make_var(0x35000009u, edk::abi::sdt_text, "文")}, .name = "自引文本"},
            {.id = 0x41000006u, .memberCount = 1, .memberList = {make_var(0x3500000Au, edk::abi::sdt_int, "x")}, .name = "纯数"},
        };
        raw_gbk.program.dllCommands = {
            make_dll(0x0A000001u, "T1", edk::abi::sdt_int, {make_var(0x45000001u, edk::abi::sdt_text, "s")}),
            make_dll(0x0A000002u, "T2", edk::abi::sdt_text, {}),
            make_dll(0x0A000003u, "T3", 0u, {make_var(0x45000003u, edk::abi::sdt_all, "any")}),
            make_dll(0x0A000004u, "T4", edk::abi::sdt_int, {make_var(0x45000004u, 0x41000002u, "item")}),
            make_dll(0x0A000005u, "T5", 0u, {make_var(0x45000005u, 0x41000005u, "node")}),
            make_dll(0x0A000006u, "N1", 0u, {make_var(0x45000006u, 0x41000003u, "node")}),
            make_dll(0x0A000007u, "N2", 0u, {make_var(0x45000007u, 0x41000006u, "pt")}),
            make_dll(0x0A000008u, "K1", edk::abi::sdt_int, {make_var(0x45000008u, edk::abi::sdt_text, "w")}),
            make_dll(0x0A000009u, "K2", edk::abi::sdt_int, {make_var(0x45000009u, edk::abi::sdt_text, "u")}),
        };
        eobjparse::WriteProjectOptions wopt{.rebuildVariableTables = true};
        const auto init_b = eobjparse::WriteProjectBytes(raw_gbk, wopt);
        auto p = eobjparse::LoadProjectBytes(init_b);
        REQ(p.has_value(), "构建测试 GBK .e 失败");
        p->extendedAttributes.Add({.targetId = 0x0A000008u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "边界编码", .value = "UTF-16"});
        p->extendedAttributes.Add({.targetId = 0x0A000009u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "BOUNDARY_ENCODING", .value = "UTF-8"});
        Report rep;
        REQ(inject_legacy_dll_boundary_encoding(*p, p->Charset(), &rep) == 5u, "GBK DLL 注入数量错");
        REQ(inject_legacy_dll_boundary_encoding(*p, p->Charset(), &rep) == 0u, "重复注入应为幂等");
        const auto rt_b = eobjparse::WriteProjectBytes(*p, wopt);
        const auto rt = eobjparse::LoadProjectBytes(rt_b);
        REQ(rt && rt->extendedAttributes.entries == p->extendedAttributes.entries, "0x12 属性往返不一致");
        REQ(rt->extendedAttributes.FindFirst(0x0A000004u, 0u, "边界编码")->value == "GBK" &&
            !rt->extendedAttributes.FindFirst(0x0A000006u, 0u, "边界编码") &&
            rt->extendedAttributes.FindFirst(0x0A000008u, 0u, "边界编码")->value == "UTF-16", "DLL 边界编码规则错");

        // UTF-8 与非 Windows 目标不注入
        auto utf8_p = make_base(eobjparse::text::Charset::Utf8, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        utf8_p.program.dllCommands.push_back(make_dll(0x0A020001u, "U1", edk::abi::sdt_text, {}));
        auto linux_p = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::LinuxConsole);
        linux_p.program.dllCommands.push_back(make_dll(0x0A030001u, "L1", edk::abi::sdt_int, {make_var(0x45030001u, edk::abi::sdt_text, "s")}));
        REQ(inject_legacy_dll_boundary_encoding(utf8_p, utf8_p.Charset()) == 0u &&
            inject_legacy_dll_boundary_encoding(linux_p, linux_p.Charset()) == 0u, "UTF-8/Linux 不应注入 GBK 编码");

        // 9b. 旧版 DLL 前导 "@" (cdecl) 迁移：剥离 "@" 并自动注入 @调用约定 = C调用（可与 @边界编码 共存；已有 @调用约定 则不破坏 @foo@8）
        auto cc_p = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        auto d_strstr = make_dll(0x0A040001u, "API_查找文本", edk::abi::sdt_int,
                                 {make_var(0x45040001u, edk::abi::sdt_int, "原始文本"),
                                  make_var(0x45040002u, edk::abi::sdt_text, "查找内容")});
        d_strstr.library = "ntdll.dll";
        d_strstr.api = "@strstr";
        auto d_atoi = make_dll(0x0A040002u, "API_atoi", edk::abi::sdt_int,
                               {make_var(0x45040003u, edk::abi::sdt_int, "ptr")});
        d_atoi.api = "@atoi";
        auto d_fast = make_dll(0x0A040003u, "API_Fast", edk::abi::sdt_int,
                               {make_var(0x45040004u, edk::abi::sdt_int, "a"),
                                make_var(0x45040005u, edk::abi::sdt_int, "b")});
        d_fast.api = "@fast_add@8";
        auto d_std = make_dll(0x0A040004u, "API_Std", edk::abi::sdt_int, {});
        d_std.api = "GetTickCount";
        cc_p.program.dllCommands = {d_strstr, d_atoi, d_fast, d_std};
        cc_p.extendedAttributes.Add({.targetId = 0x0A040003u, .targetKind = sec::AttrTargetKind::DllCommand,
                                     .name = "调用约定", .value = "快速调用"});
        Report cc_rep;
        REQ(migrate_legacy_dll_cdecl_prefix(cc_p, &cc_rep) == 2u && cc_rep.dll_calling_convention_migrated == 2u,
            "旧版 @ cdecl 迁移数量错");
        REQ(migrate_legacy_dll_cdecl_prefix(cc_p, &cc_rep) == 0u, "旧版 @ cdecl 迁移应幂等");
        REQ(inject_legacy_dll_boundary_encoding(cc_p, cc_p.Charset(), &cc_rep) == 1u,
            "带文本参数的 @strstr 应同时注入 @边界编码");
        REQ(cc_p.program.dllCommands[0].api == "strstr" &&
            cc_p.extendedAttributes.FindFirst(0x0A040001u, 0u, "调用约定")->value == "C调用" &&
            cc_p.extendedAttributes.FindFirst(0x0A040001u, 0u, "边界编码")->value == "GBK",
            "@strstr 应同时剥离 @ 并声明 @调用约定=C调用 与 @边界编码=GBK");
        REQ(cc_p.program.dllCommands[1].api == "atoi" &&
            cc_p.extendedAttributes.FindFirst(0x0A040002u, 0u, "调用约定")->value == "C调用" &&
            !cc_p.extendedAttributes.FindFirst(0x0A040002u, 0u, "边界编码"),
            "无文本参数的 @atoi 仅应声明 @调用约定=C调用");
        REQ(cc_p.program.dllCommands[2].api == "@fast_add@8" &&
            cc_p.extendedAttributes.FindFirst(0x0A040003u, 0u, "调用约定")->value == "快速调用",
            "显式 @调用约定=快速调用 不得剥离 MSVC 修饰名 @fast_add@8");
        REQ(cc_p.program.dllCommands[3].api == "GetTickCount" &&
            !cc_p.extendedAttributes.FindFirst(0x0A040004u, 0u, "调用约定"),
            "普通 stdcall DLL 命令不应注入 @调用约定");
    }

    // 10. Easy 文本工程 to-ez 导出（控制台/同目录隔离、Win32 窗体+.win32.bin、AlGUI 页面/样式过滤、libs/ 离线加载）
    {
        auto read_str = [](const fs::path& p) {
            std::ifstream ifs(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        };
        auto read_bin = [](const fs::path& p) {
            std::ifstream ifs(p, std::ios::binary);
            return std::vector<u8>((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        };
        const fs::path tmp_base = fs::temp_directory_path() / ("em_toez_" + std::to_string(::GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(tmp_base, ec);
        fs::create_directories(tmp_base, ec);
        struct Guard { fs::path d; ~Guard() { std::error_code e; fs::remove_all(d, e); } } g{tmp_base};

        // (a) 离线 lib.meta.json + 控制台工程独立/同目录导出往返
        const fs::path meta_dir = tmp_base / "meta";
        fs::create_directories(meta_dir, ec);
        easy_libmeta::LibraryMeta ert_m{.guid = edk::abi::kErtLibraryGuid, .name = "ERT", .file_stem = "ert", .version = {1, 2, 0}};
        ert_m.commands = {
            {.index = 0, .name = "调试输出", .category = 1, .args = {{"内容", "", 0, 0, edk::abi::sdt_all, 0u, std::nullopt}}},
            {.index = 1, .name = "返回", .category = 1, .args = {{"值", "", 0, 0, edk::abi::sdt_all, 0u, std::nullopt}}},
        };
        REQ(easy_libmeta::save_library_meta_file(meta_dir / "ert.meta.json", ert_m, true), "写 ert.meta.json 失败");

        Project proj;
        proj.hasSystemInfo = true; proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        proj.systemInfo.target = sec::CompileTarget::WindowsConsole; proj.systemInfo.fileType = sec::FileType::Source;
        core::set_ert_source_version(proj.systemInfo);
        proj.hasUserInfo = true; proj.userInfo.programName = "控制台示例";
        proj.userInfo.programDescription = "示例描述\r\n@备注:\r\n内部备注";
        proj.userInfo.major = 2; proj.userInfo.minor = 1;
        proj.hasProgram = true; proj.program.programIcon = {0x00u, 0x00u, 0x01u, 0x00u};
        proj.program.libraries.push_back(make_lib("ert", edk::abi::kErtLibraryGuid, "ERT", true, 1, 2));
        proj.compileConditions = {.present = true, .activeIndex = 1, .labels = {"默认", "专业版"}, .macros = {"", "PRO"}};
        proj.program.dataTypes.push_back(make_dt(0x41000001u, "订单信息", {make_var(0x35000001u, edk::abi::sdt_int, "编号")}, 1u));
        proj.program.globals.push_back(make_var(0x05000001u, 0x41000001u, "当前订单"));
        proj.program.assemblies.push_back(make_asm(0x09000001u, "启动程序集", {0x04000001u}));
        std::vector<u32> so;
        const auto sbody = join_stmts({make_call_stmt(0, 0, {make_text_arg("hello")}), make_call_stmt(1, 0, {make_number_arg(0.0)})}, &so);
        proj.program.handlers.push_back(make_handler(0x04000001u, 0x09000001u, "_启动子程序", sbody, so, 8u, edk::abi::sdt_int));
        proj.program.mainMethod = 0x04000001u;
        proj.program.dllCommands.push_back(make_dll(0x0A000001u, "消息框A", edk::abi::sdt_int, {make_var(0x45000001u, edk::abi::sdt_text, "内容")}, 2u));
        proj.extendedAttributes.present = true;
        proj.extendedAttributes.Add({.targetId = 0x0A000001u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "边界编码", .value = "GBK"});
        proj.resource.present = true;
        const std::vector<u8> png_data = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au, 0x01u, 0x02u};
        proj.resource.constants = {
            make_const(0x08000002u, edk::ids::ResourceKind::Constant, 1u | sec::kConstantLongTextFlag, "长模板", sec::ConstantValue::Kind::Text, "一\n二"),
            make_const(0x28000003u, edk::ids::ResourceKind::Picture, 1u, "图标", sec::ConstantValue::Kind::Binary, "",
                       edk::bytes(png_data.data(), png_data.size())),
        };

        core::SdkMetadataIndex sdk;
        Report rep;
        REQ(load_ert_target_metadata(proj, meta_dir, sdk, rep) && sdk.resolve_command_name(0u, 0u) == "调试输出", "离线元数据加载失败");
        const fs::path out_dir = tmp_base / "console_ez";
        auto sum = export_project_to_ez(proj, out_dir, &sdk, &rep);
        REQ(sum && fs::is_regular_file(out_dir / easy_lang::utf8_to_fs_path("控制台示例.eproj")), "独立导出清单缺失");
        REQ(!export_project_to_ez(proj, out_dir, &sdk, nullptr), "不应覆盖已有目录");
        easy_lang::EzManifest lm;
        const auto skel = easy_lang::load_ez_project_skeleton(out_dir, &lm);
        REQ(skel.ok && lm.standard == "easy" && lm.conditions.active == "专业版" && skel.project.program.dllCommands.size() == 1, "重载骨架失败");
        const std::string exported_eproj = read_str(out_dir / easy_lang::utf8_to_fs_path("控制台示例.eproj"));
        REQ(exported_eproj.find("\"standard\": \"easy\"") != std::string::npos, "导出 .eproj 应使用 standard: easy");
        REQ(read_str(out_dir / easy_lang::utf8_to_fs_path("assets/长模板.txt")) == "一\n二" &&
            read_bin(out_dir / easy_lang::utf8_to_fs_path("assets/图标.png")) == png_data, "外置资源字节不符");
        {
            easy_lang::EzCompileLoadResult reloaded;
            easy_lang::EzCompileLoadOptions ropts;
            ropts.skip_statement_bodies = true;
            REQ(easy_lang::load_ez_project_for_compile(out_dir, reloaded, ropts) && reloaded.ok, "编译态重载外置资源失败");
            bool found_long = false, found_icon = false;
            for (const auto& rc : reloaded.project.resource.constants) {
                if (rc.name == "长模板") {
                    found_long = (rc.decodedValue.kind == sec::ConstantValue::Kind::Text &&
                                  rc.decodedValue.text == "一\n二" &&
                                  (rc.type & sec::kConstantLongTextFlag) != 0u);
                } else if (rc.name == "图标") {
                    found_icon = (rc.kind == edk::ids::ResourceKind::Picture &&
                                  rc.decodedValue.kind == sec::ConstantValue::Kind::Binary &&
                                  rc.decodedValue.binary.size() == png_data.size() &&
                                  std::memcmp(rc.decodedValue.binary.data(), png_data.data(), png_data.size()) == 0 &&
                                  rc.rawValue.size() == png_data.size() + 4u &&
                                  eobjparse::ReadU32At(rc.rawValue, 0u) == png_data.size());
                }
            }
            REQ(found_long && found_icon, "骨架重载后的长文本/二进制资源解码或 4 字节长度前缀不符");
        }

        // 同目录导出：不触碰同级 demo.png，且拒绝覆盖已存在 .eproj/.src
        const fs::path col_dir = tmp_base / "colocated";
        fs::create_directories(col_dir, ec);
        std::ofstream(col_dir / "demo.png", std::ios::binary) << "KEEP";
        const fs::path col_eproj = col_dir / "app.eproj";
        REQ(export_project_to_ez(proj, col_eproj, &sdk, nullptr, {"app", false}), "同目录导出失败");
        REQ(!export_project_to_ez(proj, col_eproj, &sdk, nullptr, {"app", false}), "不应覆盖已有 .eproj");
        easy_lang::EzProjectScan col_scan;
        REQ(easy_lang::load_ez_project_skeleton(col_eproj, &lm, &col_scan).ok && lm.source_dir == "app.src", "同目录重载失败");
        REQ(std::ranges::find(col_scan.asset_files, "demo.png") == col_scan.asset_files.end() && read_str(col_dir / "demo.png") == "KEEP", "误扫或改写了同级文件");

        // (b) Win32 窗体导出（.ui.ez + 菜单分隔条 + .win32.bin 属性文件 + 往返）
        Project wproj;
        wproj.hasSystemInfo = true; wproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        wproj.systemInfo.target = sec::CompileTarget::WindowsForm; wproj.systemInfo.fileType = sec::FileType::Source;
        wproj.hasUserInfo = true; wproj.userInfo.programName = "Win32表单";
        wproj.hasProgram = true; wproj.resource.present = true;
        wproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"},
                                   {.guid = edk::abi::kWin32LibraryGuid, .wellFormed = true, .file = "win32"}};
        core::SdkMetadataIndex wsdk;
        wsdk.replace_library_metadata(1, {}, {
            {0x20001u, 1, 0, false, true, false, "窗口", "Window"},
            {0x20002u, 1, 0, false, true, false, "按钮", "Button"},
        }, {}, {.slot = 1, .file_stem = "win32", .name = "Win32", .guid = edk::abi::kWin32LibraryGuid});
        wproj.program.assemblies.push_back({.id = 0x19000001u, .owner = 0x52000001u, .name = "窗口程序集_主窗口"});
        sec::FormUnit root{.id = 0x06000001u, .dataType = 0x20001u, .width = 800, .height = 600,
                           .childIds = {0x16000002u}, .properties = {0xDEu, 0xADu}, .complete = true};
        sec::FormUnit btn{.id = 0x16000002u, .dataType = 0x20002u, .parent = root.id, .left = 20, .top = 30, .width = 96, .height = 32,
                          .name = "按钮1", .properties = {1u, 2u, 3u}, .complete = true};
        wproj.resource.forms.push_back({.id = 0x52000001u, .name = "主窗口", .record = {.assemblyId = 0x19000001u},
                                        .units = {root, btn},
                                        .menus = {{.id = 0x26000001u, .name = "文件", .level = 0, .caption = "文件", .complete = true},
                                                  {.id = 0x26000002u, .level = 1, .caption = "-", .complete = true}}});
        const fs::path w_dir = tmp_base / "win32_ez";
        auto wsum = export_project_to_ez(wproj, w_dir, &wsdk);
        REQ(wsum && wsum->sidecar_blobs.size() == 2u, "Win32 属性文件导出失败");
        const std::string wui = read_str(w_dir / easy_lang::utf8_to_fs_path("src/主窗口.ui.ez"));
        const auto wj1 = easy_lang::eui_to_json(wui);
        const auto wj2 = wj1.ok ? easy_lang::eui_to_json(easy_lang::json_to_eui(wj1.output).output) : easy_lang::UiConvertResult{};
        REQ(wj1.ok && wj2.ok && easy_lang::ui_json_structurally_equal(wj1.output, wj2.output), "Win32 .ui.ez 往返失败");
        REQ(read_bin(w_dir / easy_lang::utf8_to_fs_path("forms/主窗口.按钮1.win32.bin")) == std::vector<u8>({1u, 2u, 3u}), ".win32.bin 字节不符");

        // (c) AlGUI 窗体与页面（@样式 + 过滤内部布局/样式常量）
        Project aproj;
        aproj.hasSystemInfo = true; aproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        aproj.systemInfo.target = sec::CompileTarget::UniversalApp; aproj.systemInfo.fileType = sec::FileType::Source;
        aproj.hasUserInfo = true; aproj.userInfo.programName = "全平台示例";
        aproj.hasProgram = true; aproj.resource.present = true;
        aproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"},
                                   {.guid = "12345678123456781234567812345678", .wellFormed = true, .file = "algui"}};
        aproj.resource.constants = {
            {.id = 0x08000010u, .kind = edk::ids::ResourceKind::Constant, .name = "主界面布局",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = R"({"version":1,"window":{"title":"咖啡","width":440,"height":680,"layout":"column","children":[]}})"}, .complete = true},
            {.id = 0x08000011u, .kind = edk::ids::ResourceKind::Constant, .name = "主界面样式",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = ":root { --brand: #D94819; }"}, .complete = true},
            {.id = 0x08000012u, .kind = edk::ids::ResourceKind::Constant, .name = "应用版本",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = "1.0.0"}, .complete = true},
        };
        aproj.program.assemblies.push_back({.id = 0x19000001u, .owner = 0x52000001u, .name = "窗口程序集_主界面"});
        auto& af = aproj.resource.forms.emplace_back();
        af.id = 0x52000001u; af.name = "主界面"; af.record.assemblyId = 0x19000001u;
        af.units.emplace_back().id = 0x06000001u;
        eobjparse::universal::set_resources(af, 0x08000010u, 0x08000011u, false);
        const fs::path a_dir = tmp_base / "algui_ez";
        auto asum = export_project_to_ez(aproj, a_dir, nullptr);
        REQ(asum && asum->sidecar_blobs.empty(), "AlGUI 不应生成 .win32.bin");
        const std::string aconsts = read_str(a_dir / "src/consts.const.ez");
        REQ(aconsts.find("应用版本") != std::string::npos && aconsts.find("主界面布局") == std::string::npos, "内部 AlGUI 常量泄露到 const.ez");

        // (d) 规范 libs/<name>/lib.meta.json 包布局与 path_is_within 安全边界
        const fs::path libs_root = tmp_base / "pkg" / "libs";
        const fs::path ert_fne = libs_root / "ert" / "native" / "win32" / "ert.fne";
        const fs::path ext_fne = libs_root / "demoext" / "native" / "win32" / "demoext.fne";
        const fs::path evil_fne = tmp_base / "pkg_evil" / "ert.fne";
        for (const auto& p : {ert_fne, ext_fne, evil_fne}) {
            fs::create_directories(p.parent_path(), ec);
            std::ofstream(p, std::ios::binary) << "stub";
        }
        const fs::path c_libs = fs::canonical(libs_root, ec), c_ert = fs::canonical(ert_fne, ec), c_evil = fs::canonical(evil_fne, ec);
        REQ(edk::pkg::is_package_libs_root(libs_root) && fs::canonical(edk::pkg::find_fne_in_root(c_libs, "ert.fne", "win32"), ec) == c_ert, "libs/ 布局解析错");
        REQ(path_is_within(c_libs, c_ert) && !path_is_within(c_libs, c_libs) && !path_is_within(c_libs, c_evil), "path_is_within 边界失效");

        easy_libmeta::LibraryMeta ext_m{.guid = "22223333444455556666777788889999", .name = "演示扩展库", .file_stem = "demoext", .version = {1, 1, 0}};
        ext_m.commands.push_back({.index = 0, .name = "扩展问候", .category = 1});
        REQ(easy_libmeta::save_library_meta_file(libs_root / "ert" / "lib.meta.json", ert_m, true) &&
            easy_libmeta::save_library_meta_file(libs_root / "demoext" / "lib.meta.json", ext_m, true), "写 libs/ meta 失败");
        Project pkg_p;
        pkg_p.hasProgram = true;
        pkg_p.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .file = "ert"}, {.guid = ext_m.guid, .file = "demoext"}};
        core::SdkMetadataIndex pkg_sdk;
        Report pkg_rep;
        REQ(load_ert_target_metadata(pkg_p, libs_root, pkg_sdk, pkg_rep) && pkg_sdk.find_command("扩展问候"), "离线 libs/<name>/lib.meta.json 未加载");
    }

    // 11. 同名新旧双类型（如 数据报 UDP2 隐藏 / UDP 可见）消歧 + 真歧义 fail-closed
    {
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        const u32 win_flag = edk::abi::Raw(edk::abi::DataTypeState::WindowUnit);
        const u32 hid_flag = edk::abi::Raw(edk::abi::DataTypeState::Hidden);
        auto make_udp_type = [&](u32 type_id, u16 slot, bool hidden, std::string eng) {
            core::SdkTypeMeta tm{type_id, slot, win_flag | (hidden ? hid_flag : 0u), false, true, hidden, "数据报", std::move(eng)};
            tm.properties.push_back({type_id, 9u, edk::abi::sdt_int, 0,
                                     static_cast<int16_t>(edk::abi::PropertyKind::Int), false, 0, 0, "", "", {}, "端口", "port"});
            tm.events.push_back({.name = "数据到达"});
            return tm;
        };

        auto old_types = old_env.sdk.types();
        old_types.push_back(make_udp_type(0x10023u, 0, true, "UDP2"));
        old_types.push_back(make_udp_type(0x10024u, 0, false, "UDP"));
        old_types.push_back({0x10030u, 0, 0u, false, false, false, "冲突型", "Dup"});
        old_env.sdk.replace_library_metadata(0, old_env.sdk.commands(), std::move(old_types), {},
                                             {.slot = 0, .guid = edk::abi::kCoreLibraryGuid});

        auto ert_types = std::vector<core::SdkTypeMeta>{};
        for (const auto& t : target_env.sdk.types())
            if (t.library_slot == 0) ert_types.push_back(t);
        ert_types.push_back({0x10030u, 0, 0u, false, false, false, "冲突型", "Dup"});
        auto ert_cmds = std::vector<core::SdkCommandMeta>{};
        for (const auto& c : target_env.sdk.commands())
            if (c.library_slot == 0) ert_cmds.push_back(c);
        target_env.sdk.replace_library_metadata(0, std::move(ert_cmds), std::move(ert_types), {},
                                                {.slot = 0, .guid = edk::abi::kErtLibraryGuid});

        auto win_types = std::vector<core::SdkTypeMeta>{};
        for (const auto& t : target_env.sdk.types())
            if (t.library_slot == 1) win_types.push_back(t);
        win_types.push_back(make_udp_type(0x20023u, 1, true, "UDP2"));
        win_types.push_back(make_udp_type(0x20024u, 1, false, "UDP"));
        win_types.push_back({0x20030u, 1, 0u, false, false, false, "冲突型", "Dup"});
        auto win_cmds = std::vector<core::SdkCommandMeta>{};
        for (const auto& c : target_env.sdk.commands())
            if (c.library_slot == 1) win_cmds.push_back(c);
        target_env.sdk.replace_library_metadata(1, std::move(win_cmds), std::move(win_types), {},
                                                {.slot = 1, .guid = edk::abi::kWin32LibraryGuid});

        const auto* old_udp2 = old_env.sdk.find_type_by_id(0x10023u);
        const auto* old_udp = old_env.sdk.find_type_by_id(0x10024u);
        const auto* old_dup = old_env.sdk.find_type_by_id(0x10030u);
        REQ(old_udp2 && old_udp && old_dup, "测试 UDP/冲突型元数据缺失");

        const auto r_udp = resolve_type(*old_udp, target_env);
        REQ(r_udp && (*r_udp)->type_id == 0x20024u, "可见数据报 UDP 应唯一映射到 0x20024");
        const auto r_udp2 = resolve_type(*old_udp2, target_env);
        REQ(r_udp2 && (*r_udp2)->type_id == 0x20023u, "隐藏数据报 UDP2 应唯一映射到 0x20023");

        auto no_eng_vis = *old_udp;
        no_eng_vis.english.clear();
        const auto r_vis_hidden = resolve_type(no_eng_vis, target_env);
        REQ(r_vis_hidden && (*r_vis_hidden)->type_id == 0x20024u, "无英文名可见数据报应按 Hidden 映射到 0x20024");
        auto no_eng_hid = *old_udp2;
        no_eng_hid.english.clear();
        const auto r_hid_hidden = resolve_type(no_eng_hid, target_env);
        REQ(r_hid_hidden && (*r_hid_hidden)->type_id == 0x20023u, "无英文名隐藏数据报应按 Hidden 映射到 0x20023");

        const auto r_dup = resolve_type(*old_dup, target_env);
        REQ(!r_dup && r_dup.error().contains("同名类型来源不唯一"), "跨库真实同名冲突必须 fail-closed");

        // 完整语句 + 窗体组件重绑：数据报1.端口（0x10024 -> 0x20024）与旧版 UDP2（0x10023 -> 0x20023）
        std::vector<u32> offs;
        const auto stmt = join_stmts({
            make_call_stmt(0, 0, {make_var_ref(0x16000010u, {{9u, 0x10024u}}), make_number_arg(19730.0)}),
            make_call_stmt(0, 0, {make_var_ref(0x16000011u, {{9u, 0x10023u}}), make_number_arg(19731.0)}),
        }, &offs);
        auto proj = build_project(stmt, false, offs);
        for (auto& u : proj.resource.forms.front().units) u.complete = true;
        for (auto& m : proj.resource.forms.front().menus) m.complete = true;
        proj.resource.forms.front().units.push_back({.id = 0x16000010u, .dataType = 0x10024u, .name = "数据报1",
                                                     .events = {{0, 0x04000001u}}, .complete = true});
        proj.resource.forms.front().units.push_back({.id = 0x16000011u, .dataType = 0x10023u, .name = "旧数据报",
                                                     .events = {{0, 0x04000001u}}, .complete = true});
        Report rep;
        REQ(restore_statements(proj, old_env, &target_env, rep) && !rep.needs_repair && rep.pending == 0u,
            "数据报属性语句重绑失败");
        REQ(rebind_declarations(proj, old_env, target_env, rep), "数据报窗体组件声明重绑失败");
        const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
        REQ(dec && dec->size() == 2 &&
            dec->at(0).arguments[0].accessors[0].owner == 0x20024u &&
            dec->at(0).arguments[0].accessors[0].id == 9u &&
            dec->at(1).arguments[0].accessors[0].owner == 0x20023u &&
            dec->at(1).arguments[0].accessors[0].id == 9u, "数据报属性 owner/id 重绑结果错");
        const auto& units = proj.resource.forms.front().units;
        REQ(units[units.size() - 2].dataType == 0x20024u && units[units.size() - 1].dataType == 0x20023u,
            "数据报窗体组件 dataType 重绑结果错");
    }

    // 12. 向后兼容尾部可选参数（如 指针到文本 新增可选编码参数）无损绑定 + 剥名 .ec 降级符号名持久化
    {
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        auto old_cmds = old_env.sdk.commands();
        auto old_types = old_env.sdk.types();
        core::SdkCommandMeta old_pstr{.library_slot = 0, .command_id = 50, .return_type = edk::abi::sdt_text,
                                      .arg_count = 1, .category = 1, .name = "指针到文本",
                                      .args = {{edk::abi::sdt_int_ptr, 0, "内存文本指针"}}};
        core::SdkCommandMeta old_vararg{.library_slot = 0, .command_id = 51,
                                        .state = edk::abi::Raw(edk::abi::CommandState::AllowAppendNewArg),
                                        .return_type = edk::abi::sdt_text, .arg_count = 1, .category = 1,
                                        .name = "变参命令",
                                        .args = {{edk::abi::sdt_int, 0, "a"}}};
        old_cmds.push_back(old_pstr);
        old_cmds.push_back(old_vararg);
        old_env.sdk.replace_library_metadata(0, std::move(old_cmds), std::move(old_types), {},
                                             {.slot = 0, .guid = edk::abi::kCoreLibraryGuid});

        auto replace_ert_cmds = [&](std::vector<core::SdkCommandMeta> extra) {
            std::vector<core::SdkCommandMeta> ert_cmds;
            std::vector<core::SdkTypeMeta> ert_types;
            for (const auto& c : target_env.sdk.commands())
                if (c.library_slot == 0 && c.command_id < 50) ert_cmds.push_back(c);
            for (const auto& t : target_env.sdk.types())
                if (t.library_slot == 0) ert_types.push_back(t);
            for (auto& c : extra) ert_cmds.push_back(std::move(c));
            target_env.sdk.replace_library_metadata(0, std::move(ert_cmds), std::move(ert_types), {},
                                                    {.slot = 0, .guid = edk::abi::kErtLibraryGuid});
        };

        // (a) ERT 新增尾部 DefaultValueEmpty 可选参数 -> 必须无损直连，不降级待预编译文本
        auto new_pstr = old_pstr;
        new_pstr.command_id = 579;
        new_pstr.arg_count = 2;
        new_pstr.args.push_back({edk::abi::sdt_int, edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty), "文本编码"});
        replace_ert_cmds({new_pstr});
        {
            auto proj = build_project(make_call_stmt(50, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && !rep.needs_repair && rep.pending == 0u,
                "尾部 DefaultValueEmpty 可选参数不应降级");
            const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
            REQ(dec && dec->size() == 1 && !(dec->front().flags & 0x40u) && dec->front().command == 579u,
                "指针到文本应直接重绑到 579");
        }

        // (b) 尾部新增必填参数或 HasDefaultValue（非纯 DefaultValueEmpty）参数 -> 必须降级
        for (u32 bad_state : {0u, edk::abi::Raw(edk::abi::ArgState::HasDefaultValue)}) {
            auto bad_pstr = old_pstr;
            bad_pstr.command_id = 579;
            bad_pstr.arg_count = 2;
            bad_pstr.args.push_back({edk::abi::sdt_int, bad_state, "新参数"});
            replace_ert_cmds({bad_pstr});
            auto proj = build_project(make_call_stmt(50, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u &&
                first_issue_msg(rep).contains("目标命令签名已变"),
                "新增必填或默认实参不应跳过签名检查");
        }

        // (c) 旧命令带 AllowAppendNewArg 变参标志时，新增尾部参数会错位 -> 必须降级
        auto new_vararg = old_vararg;
        new_vararg.command_id = 580;
        new_vararg.arg_count = 2;
        new_vararg.args.push_back({edk::abi::sdt_int, edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty), "追加可选"});
        replace_ert_cmds({new_vararg});
        {
            auto proj = build_project(make_call_stmt(51, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u &&
                first_issue_msg(rep).contains("目标命令签名已变"),
                "变参命令新增尾部参数必须降级");
        }

        // (d) 剥名 .ec 真正降级为待预编译文本时，被引用的无名局部变量/结构成员持久化合成名，未引用者保持空名
        {
            constexpr u32 kTypeId = 0x10000010u;
            constexpr u32 kMemUsed = 0x35000011u;
            constexpr u32 kMemUnused = 0x35000012u;
            constexpr u32 kLocUsed = 0x25000021u;
            constexpr u32 kLocUnused = 0x25000022u;
            auto stmt = make_call_stmt(2, 0, {make_var_ref(kLocUsed, {{kMemUsed, kTypeId}})});
            auto proj = build_project(stmt, false);
            proj.systemInfo.fileType = sec::FileType::Module;
            proj.systemInfo.target = sec::CompileTarget::WindowsModule;
            proj.program.dataTypes.push_back({.id = kTypeId, .name = "测试结构",
                                              .memberList = {make_var(kMemUsed, edk::abi::sdt_int, ""),
                                                             make_var(kMemUnused, edk::abi::sdt_int, "")}});
            auto& h = proj.program.handlers.front();
            h.localVariables.clear();
            h.localVariables.push_back(make_var(kLocUsed, kTypeId, ""));
            h.localVariables.push_back(make_var(kLocUnused, edk::abi::sdt_int, ""));
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u,
                "剥名 .ec 缺失命令应降级为待预编译文本");
            const auto dec = prog::DecodeStatements(h.code.statements, proj.Charset());
            REQ(dec && dec->size() == 1 && (dec->front().flags & 0x40u) &&
                dec->front().firstText.contains("_loc_25000021._mem_35000011"),
                "剥名 .ec 待预编译文本缺少合成符号名");
            REQ(h.localVariables[0].name == "_loc_25000021" && h.localVariables[1].name.empty(),
                "剥名 .ec 仅应持久化被引用的无名局部变量合成名");
            REQ(proj.program.dataTypes.front().memberList[0].name == "_mem_35000011" &&
                proj.program.dataTypes.front().memberList[1].name.empty(),
                "剥名 .ec 仅应持久化被引用的无名结构成员合成名");
        }
        // 12. 导出/格式化同名冲突自动补 :: 限定（如 用户子程序 全部关闭 与 ert::全部关闭 撞名）
        {
            Project cproj;
            cproj.hasSystemInfo = true;
            cproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
            cproj.systemInfo.target = sec::CompileTarget::WindowsForm;
            cproj.systemInfo.fileType = sec::FileType::Source;
            cproj.hasProgram = true;
            cproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"}};

            core::SdkMetadataIndex csdk;
            const u16 win_os = edk::abi::cmd_os(edk::abi::os_win);
            core::SdkCommandMeta sdk_close;
            sdk_close.library_slot = 0u;
            sdk_close.command_id = 311u;
            sdk_close.state = win_os;
            sdk_close.category = 8;
            sdk_close.name = "全部关闭";
            sdk_close.english = "CloseAll";
            core::SdkCommandMeta sdk_unique;
            sdk_unique.library_slot = 0u;
            sdk_unique.command_id = 312u;
            sdk_unique.state = win_os;
            sdk_unique.category = 8;
            sdk_unique.name = "唯一库命令";
            sdk_unique.english = "UniqueSdkCmd";
            csdk.replace_library_metadata(
                0u, {sdk_close, sdk_unique}, {}, {},
                {.slot = 0u, .file_stem = "ert", .name = "Easy Runtime", .guid = edk::abi::kErtLibraryGuid,
                 .state = static_cast<u32>(win_os) << 16});

            cproj.program.assemblies.push_back({.id = 0x09000001u, .name = "系统常规程序集", .members = {0x04000001u, 0x04000002u}});
            cproj.program.assemblies.push_back({.id = 0x19000002u, .owner = 0x52000001u, .name = "窗口程序集1", .members = {0x04000003u}});
            cproj.program.assemblies.push_back({.id = 0x49000003u, .name = "工具类", .members = {0x04000004u}});

            cproj.program.handlers.push_back({.id = 0x04000001u, .assembly = 0x09000001u, .flags = 8u, .name = "全部关闭"});
            cproj.program.handlers.push_back({.id = 0x04000002u, .assembly = 0x09000001u, .flags = 8u, .name = "普通子程序"});
            cproj.program.handlers.push_back({.id = 0x04000004u, .assembly = 0x49000003u, .flags = 8u, .name = "全部关闭"});

            auto& caller = cproj.program.handlers.emplace_back(
                sec::Handler{.id = 0x04000003u, .assembly = 0x19000002u, .name = "_全部关闭_被选择"});
            auto s1 = make_call_stmt(0x04000001u, eobjparse::program::CallLibrary::kUserSubprogram, {});
            auto s2 = make_call_stmt(311u, 0u, {});
            auto s3 = make_call_stmt(0x04000002u, eobjparse::program::CallLibrary::kUserSubprogram, {});
            auto s4 = make_call_stmt(312u, 0u, {});
            caller.code.statements.insert(caller.code.statements.end(), s1.begin(), s1.end());
            caller.code.statements.insert(caller.code.statements.end(), s2.begin(), s2.end());
            caller.code.statements.insert(caller.code.statements.end(), s3.begin(), s3.end());
            caller.code.statements.insert(caller.code.statements.end(), s4.begin(), s4.end());

            const std::string formatted = ec::core::format_assembly_source(cproj, 1u, &csdk);
            REQ(formatted.contains("系统常规程序集::全部关闭 ()"), "与库命令撞名的用户子程序未补程序集限定前缀");
            REQ(formatted.contains("ert::全部关闭 ()"), "与用户子程序撞名的库命令未补支持库限定前缀");
            REQ(formatted.contains("\n普通子程序 ()") && !formatted.contains("系统常规程序集::普通子程序"),
                "无冲突的用户子程序不应冗余加前缀");
            REQ(formatted.contains("\n唯一库命令 ()") && !formatted.contains("ert::唯一库命令"),
                "无冲突的库命令不应冗余加前缀");
            core::CodeCommitResult cr;
            REQ(core::commit_assembly_source(cproj, 1u, formatted, csdk, cr) && cr.ok,
                "格式化后的冲突消歧源码应能通过 IDE 语句编译回写");
        }
    }
    return {};
}

Result verify_designer(const fs::path& path, const fs::path& libraries) {
    std::string why;
    core::IdeProjectDoc doc;
    if (!core::load_project_from_file(utf8(path), {}, doc, why)) return std::unexpected(why);
    Environment target;
    Report report;
    app::EdkFneHost host;
    if (auto r = read_environment(doc.raw, libraries, false, target, report, &host); !r) return r;
    const auto root = core::window_root_type(doc.raw);
    if (!root || root != core::window_root_type(&target.sdk) || doc.raw.resource.forms.empty())
        return std::unexpected("窗口根类型没有关联到 Win32 库。");
    const auto* button = target.sdk.find_type_by_name("按钮");
    const auto* menu = target.sdk.find_type_by_id(core::window_menu_type(root));
    if (!button || !menu || menu->name != "菜单" || (button->type_id >> 16) != (root >> 16))
        return std::unexpected("按钮或菜单的实际类型不符。");
    {
        // 验证与合法 2 字节 UTF-8 撞码的 GBK 标题（如“停止”=CD A3 D6 B9、“全选”=C8 AB D1 A1）
        // 通过 ConvertUnitProperties 严格按 CP936 解码并写出 UTF-8，不再被误判成零宽组合符或乱码。
        auto make_btn_props = [](std::span<const u8> cap) {
            eobjparse::bytes b;
            auto put_u32 = [&](u32 v) {
                for (int k = 0; k < 4; ++k) b.push_back(static_cast<u8>((v >> (k * 8)) & 0xFFu));
            };
            put_u32(1u); // version
            put_u32(0u); // picture_mode
            put_u32(1u); // horizontal
            put_u32(1u); // vertical
            put_u32(0u); // picture blob
            put_u32(0u); // font blob
            put_u32(static_cast<u32>(cap.size()));
            for (u8 c : cap) b.push_back(c);
            return b;
        };
        const u8 gbk_stop[] = {0xCDu, 0xA3u, 0xD6u, 0xB9u}; // GBK "停止"
        const u8 utf8_stop[] = {0xE5u, 0x81u, 0x9Cu, 0xE6u, 0xADu, 0xA2u};
        eobjparse::bytes props = make_btn_props(gbk_stop);
        const eobjparse::bytes expected = make_btn_props(utf8_stop);
        if (!host.convert_unit_properties(button->type_id, props, /*to_gbk=*/false) ||
            props.size() != expected.size() ||
            std::memcmp(props.data(), expected.data(), props.size()) != 0)
            return std::unexpected("GBK 按钮“停止”私有属性转码 UTF-8 失败。");
    }
    std::vector<u32> added_unit_ids;
    for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
        auto& form = doc.raw.resource.forms[i];
        if (form.units.empty() || form.units.front().dataType != root) return std::unexpected("存档窗口根类型不符。");
        if (!host.load_form_from_project({}, form, why)) return std::unexpected(why);
        const size_t old_size = host.live_units().size();
        if (old_size != form.units.size()) return std::unexpected("窗口加载时遗漏了组件。");
        if (!host.add_unit_by_type(button->type_id, 13, 14, 80, 30, why)) return std::unexpected(why);
        if (!host.move_unit(old_size, 31, 37, 84, 36)) return std::unexpected("移动新组件失败。");
        std::vector<core::FormUnitSnapshot> snapshot;
        if (!host.export_form_snapshot(snapshot) || snapshot.size() != old_size + 1 ||
            snapshot.back().left != 31 || snapshot.back().top != 37 || snapshot.back().data_type != button->type_id)
            return std::unexpected("新组件快照不符。");
        added_unit_ids.push_back(snapshot.back().id);
        if (!core::sync_form_units_to_project(doc, i, snapshot, why)) return std::unexpected(why);
        const auto it = std::ranges::find(doc.raw.program.assemblies, form.id, &sec::Assembly::owner);
        if (it == doc.raw.program.assemblies.end()) return std::unexpected("缺少窗口程序集。");
        const auto assembly = static_cast<size_t>(it - doc.raw.program.assemblies.begin());
        const auto name = snapshot.back().name;
        const auto events = core::collect_unit_events(target.sdk, button->type_id, name);
        const auto click = std::ranges::find(events, "被单击", &core::UnitEventOption::name);
        if (click == events.end()) return std::unexpected("找不到按钮事件。");
        auto source = ec::core::format_assembly_source(doc.raw, assembly, &target.sdk) +
                      core::build_event_handler_sub_source(name, *click, target.sdk);
        core::CodeCommitResult commit;
        if (!core::commit_assembly_source(doc.raw, assembly, source, target.sdk, commit))
            return std::unexpected(commit.diagnostics.empty() ? "事件源码未提交" : commit.diagnostics.front().message);
        const auto h = std::ranges::find(doc.raw.program.handlers, core::event_handler_name(name, click->name), &sec::Handler::name);
        if (h == doc.raw.program.handlers.end()) return std::unexpected("找不到新事件处理子程序。");
        auto& updated = doc.raw.resource.forms[i];
        const auto added_it = std::ranges::find(updated.units, added_unit_ids.back(), &sec::FormUnit::id);
        if (added_it == updated.units.end()) return std::unexpected("同步后找不到新组件。");
        added_it->events = {{click->event_index, h->id}};
        if (!core::save_form_menu_rows(updated, doc.raw.program.allocatedId, {{.name = "testMenu", .caption = "测试"}}, why))
            return std::unexpected(why);
    }
    host.destroy_all_forms();
    const auto reopened = eobjparse::LoadProjectBytes(eobjparse::WriteProjectBytes(doc.raw));
    if (!reopened) return std::unexpected(reopened.error().ToString());
    for (size_t i = 0; i < reopened->resource.forms.size(); ++i) {
        const auto& form = reopened->resource.forms[i];
        const auto added_it = std::ranges::find(form.units, added_unit_ids[i], &sec::FormUnit::id);
        if (form.menus.size() != 1 || form.menus.front().dataType != menu->type_id ||
            added_it == form.units.end() || added_it->left != 31 || added_it->top != 37 ||
            added_it->events.size() != 1 || !reopened->program.FindHandler(added_it->events.front().handlerId))
            return std::unexpected("重开工程时菜单或新组件未保留。");
        if (!host.load_form_from_project({}, form, why)) return std::unexpected(why);
    }
    return {};
}

} // namespace migrate::test_detail
