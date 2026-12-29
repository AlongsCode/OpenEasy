#include "easy_lang/ez_compiler.hpp"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/lexer.hpp"
#include "easy_lang/source_map.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const char* expr, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << "[失败] 行 " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void write_file_utf8(const std::filesystem::path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    CHECK(ofs.good());
}

// 词法分析：全半角运算符、数字/字符串/注释、日期时间 vs 数组、UTF-8 偏移与报错
void test_lexer() {
    using namespace easy_lang;
    const std::string op_src = "a ＝ 1 ＋ 2 × 3 ÷ 4 ＊ 5 ＼ 6 ％ 7\nx ≠ y 且 a ≤ b 或 非 (c ≥ d && e || f) ≈ ？=";
    const LexResult r = lex_source(op_src);
    CHECK(r.ok && r.diagnostics.empty());
    const std::vector<TokenKind> expected = {
        TokenKind::Ident, TokenKind::Equal, TokenKind::Number, TokenKind::Plus,
        TokenKind::Number, TokenKind::Mul, TokenKind::Number, TokenKind::Div,
        TokenKind::Number, TokenKind::Mul, TokenKind::Number, TokenKind::IDiv,
        TokenKind::Number, TokenKind::Mod, TokenKind::Number,
        TokenKind::Ident, TokenKind::NotEqual, TokenKind::Ident, TokenKind::And,
        TokenKind::Ident, TokenKind::LessEqual, TokenKind::Ident, TokenKind::Or, TokenKind::Not,
        TokenKind::LParen, TokenKind::Ident, TokenKind::GreaterEqual, TokenKind::Ident,
        TokenKind::And, TokenKind::Ident, TokenKind::Or, TokenKind::Ident, TokenKind::RParen,
        TokenKind::Like, TokenKind::Like,
    };
    CHECK(r.tokens.size() == expected.size() + 1);
    for (size_t i = 0; i < std::min(expected.size(), r.tokens.size()); ++i) CHECK(r.tokens[i].kind == expected[i]);
    CHECK(r.tokens[5].length == 2u && r.tokens[5].raw(op_src) == "×");
    CHECK(r.tokens[9].length == 3u && r.tokens[9].raw(op_src) == "＊");
    CHECK(r.tokens[15].line == 2u && r.tokens[15].col == 1u && r.tokens[15].raw(op_src) == "x");

    const std::string lit_src =
        "\xEF\xBB\xBF" "1_000 3.14_15 0xFF_FF 0b1010_0101\n"
        "\"hi\\n\\u4E2D\" “外“内”文” // c1\n真 假 ' c2\nx ‘c3\ny ’c4";
    const LexResult lr = lex_source(lit_src);
    CHECK(lr.ok && lr.tokens[0].offset == 3u && lr.tokens[0].text == "1000" && !lr.tokens[0].is_float);
    CHECK(lr.tokens[1].text == "3.1415" && lr.tokens[1].is_float);
    CHECK(lr.tokens[2].number_base == NumberBase::Hex && lr.tokens[2].text == "0xFFFF");
    CHECK(lr.tokens[3].number_base == NumberBase::Binary && lr.tokens[3].text == "0b10100101");
    CHECK(lr.tokens[4].text == "hi\n中" && lr.tokens[5].text == "外“内”文");
    CHECK(lr.tokens[6].kind == TokenKind::Comment && lr.tokens[7].kind == TokenKind::BoolTrue && lr.tokens[8].kind == TokenKind::BoolFalse);
    CHECK(lr.tokens[9].kind == TokenKind::Comment && lr.tokens[11].kind == TokenKind::Comment && lr.tokens[13].kind == TokenKind::Comment);

    LexOptions verbatim_opts;
    verbatim_opts.ascii_string_escapes = false;
    CHECK(lex_source("p ＝ \"C:\\data\\new\"", verbatim_opts).tokens[2].text == "C:\\data\\new");
    CHECK(!lex_source("1__0").ok && !lex_source("0x_FF").ok && !lex_source("0b102").ok && !lex_source("\"unterm").ok);

    // 特殊形式与 [DateTime] vs [JSON array] 区分
    const std::string sp = "#枚举.红 #窗口::样式．中 启动线程(&回调,0) iext::表 t＝[2026年12月22日 18时30分0秒] arr＝[1, 2] elem＝arr[1] {\"k\":1}";
    const LexResult sr = lex_source(sp);
    CHECK(sr.ok && sr.tokens[0].text == "枚举.红" && sr.tokens[1].text == "窗口::样式.中");
    CHECK(sr.tokens[4].kind == TokenKind::SubAddr && sr.tokens[4].text == "回调");
    CHECK(sr.tokens[9].kind == TokenKind::ColonColon);
    CHECK(sr.tokens[13].kind == TokenKind::DateTime);
    CHECK(sr.tokens[16].kind == TokenKind::LBracket && sr.tokens[17].kind == TokenKind::Number);
    CHECK(sr.tokens[24].kind == TokenKind::LBracket && sr.tokens[27].kind == TokenKind::LBrace);

    double serial = 0.0;
    CHECK(parse_ole_datetime("2026年12月22日 12时0分0秒", serial) && std::fabs(serial - 46378.5) < 1e-6);
    CHECK(!parse_ole_datetime("1, 2, 3", serial) && !parse_ole_datetime("2026年2月30日", serial));

    LexOptions nl_opts;
    nl_opts.keep_newlines = true;
    nl_opts.keep_comments = false;
    const auto mr = lex_source("甲＝1\r\n乙&&丙||&模块::回调 // 跳过", nl_opts);
    CHECK(mr.ok && mr.tokens.size() == 10 && mr.tokens[3].kind == TokenKind::Newline &&
          mr.tokens[4].offset == 9u && mr.tokens[4].line == 2u &&
          mr.tokens[8].kind == TokenKind::SubAddr && mr.tokens[8].text == "模块::回调");
}

// UI DSL (*.ui.ez <-> *.ui.json) 双向无损往返与路径安全校验
void test_ui_dsl_roundtrip() {
    using namespace easy_lang;
    const std::string win32_eui = R"eui(
@后端: win32
@使用 iext, eGrid
窗口 主窗口 {
    标题: "客户管理", 宽: 800, 高: 600, 可视: 真
    菜单 菜单_文件 {
        标题: "文件(&F)"
        菜单项 菜单_打开 { 标题: "打开(&O)", 快捷键: 16463 }
        分隔条 {}
        菜单 菜单_最近 { 标题: "最近", 菜单项 项1 { 标题: "demo.ez", 选中: 真 } }
    }
    按钮 按钮_确定 { 左: 20, 顶: 30, 宽: 96, 高: 32, 标题: "确定", 图标: @资源("assets/ok.png") }
    iext::超级列表框 列表1 {
        左: 20, 顶: 80, 宽: 760, 高: 480
        @私有数据: @文件("forms/主窗口.列表1.bin")
        属性 { 类型: 3, 整行选择: 真 }
    }
})eui";
    const auto wj1 = eui_to_json(win32_eui);
    const auto we2 = json_to_eui(wj1.output);
    const auto wj2 = eui_to_json(we2.output);
    CHECK(wj1.ok && we2.ok && wj2.ok && wj1.output == wj2.output);
    CHECK(wj1.output.find("\"backend\": \"win32\"") != std::string::npos);
    CHECK(wj1.output.find("\"@asset:assets/ok.png\"") != std::string::npos);
    CHECK(wj1.output.find("\"legacyBlob\": \"@file:forms/主窗口.列表1.bin\"") != std::string::npos);

    const std::string algui_eui = R"eui(
@后端: algui
@样式 { :root { --brand: #D94819; } }
窗口 主界面 {
    标题: "日喝咖啡", 宽: 440, 高: 680, 布局: "column"
    样式 { background-color: "#FFF9F0", gap: 12 }
    page_host 容器1 { 初始页面: "首页", 样式 { flex: 1 } }
    row { tab 选项卡1 { pages: [{ title: "常规" }, { title: "高级" }] } }
    container 底部栏 { button 打卡 { 文本: "打卡", 类: ["primary"], src: @资源("assets/c.png") } }
})eui";
    const auto aj1 = eui_to_json(algui_eui);
    const auto ae2 = json_to_eui(aj1.output);
    const auto aj2 = eui_to_json(ae2.output);
    CHECK(aj1.ok && ae2.ok && aj2.ok && aj1.output == aj2.output && ui_json_structurally_equal(aj1.output, aj2.output));

    // JSONC 注释、尾逗号及兼容旧字段 opaqueBlob
    const std::string jsonc_page = R"({
        // 页面定义
        "version": 1, "kind": "algui_page", "name": "详情页",
        "window": { "layout": "column", "children": [{
            "type": "image", "name": "封面", "rect": [0, 0, 320, 180,], "opaqueBlob": "@file:forms/详情.bin",
        },], },
    })";
    const auto canon = canonicalize_ui_json(jsonc_page);
    const auto pe = json_to_eui(jsonc_page);
    const auto pj = eui_to_json(pe.output);
    CHECK(canon.ok && pe.ok && pj.ok && ui_json_structurally_equal(canon.output, pj.output));
    CHECK(canon.output.find("\"legacyBlob\": \"@file:forms/详情.bin\"") != std::string::npos);

    // 路径越界拒绝
    CHECK(!eui_to_json("@后端: win32\n窗口 W { 按钮 B { 图标: @资源(\"../secret.png\") } }").ok);
    CHECK(!eui_to_json("@后端: win32\n窗口 W { 按钮 B { @私有数据: @文件(\"C:/Windows/win.ini\") } }").ok);
    CHECK(!is_safe_project_rel_path("/etc/passwd") && is_safe_project_rel_path("forms/主窗口.列表1.bin"));
}

// SourceMap 查找与 JSON 往返
void test_source_map() {
    using namespace easy_lang;
    SourceMap sm;
    sm.set_handler(0x04000001u, "_启动子程序", SourceLocation{"src\\main.ez", 5, 1});
    sm.add_statement(0x04000001u, 34, SourceLocation{"src/main.ez", 9, 5}, 12);
    sm.add_statement(0x04000001u, 0, SourceLocation{"src/main.ez", 8, 5}, 18);
    sm.add_symbol(0x16000001u, SourceLocation{"forms\\主界面.win.ez", 1, 1});
    sm.add_declaration("global:今日杯数", SourceLocation{"src/app.global.ez", 3, 1});

    CHECK(sm.find_statement(0x04000001u, 10)->line == 8);
    CHECK(!sm.find_statement(0x04000001u, 10, true).has_value());
    CHECK(format_source_location(*sm.find_statement(0x04000001u, 34)) == "src/main.ez:9:5");
    const auto bp = sm.find_breakpoint("src\\main.ez", 9);
    CHECK(bp && bp->handler_id == 0x04000001u && bp->orig_stmt_offset == 34);

    SourceMap sm2;
    CHECK(SourceMap::from_json(sm.to_json(true), sm2));
    CHECK(sm2.find_handler(0x04000001u) == sm.find_handler(0x04000001u));
    CHECK(sm2.find_symbol(0x16000001u) == sm.find_symbol(0x16000001u));
    CHECK(sm2.find_declaration("global:今日杯数") == sm.find_declaration("global:今日杯数"));
}

// 文件分类、*.eproj 与 *.workspace.json JSONC 往返及隔离检查
void test_manifest_and_workspace() {
    using namespace easy_lang;
    CHECK(classify_ez_file("src/main.ez") == EzFileKind::Assembly);
    CHECK(classify_ez_file("src/o.cls.ez") == EzFileKind::Class);
    CHECK(classify_ez_file("forms/w.win.ez") == EzFileKind::WindowAssembly);
    CHECK(classify_ez_file("src/a.global.ez") == EzFileKind::Globals);
    CHECK(classify_ez_file("src/m.type.ez") == EzFileKind::DataTypes);
    CHECK(classify_ez_file("src/c.const.ez") == EzFileKind::Constants);
    CHECK(classify_ez_file("src/n.extern.ez") == EzFileKind::ExternalLibrary);
    CHECK(classify_ez_file("forms/w.ui.ez") == EzFileKind::UiDsl);
    CHECK(classify_ez_file("forms/w.ui.json") == EzFileKind::UiJson);
    CHECK(ez_file_stem("forms/主界面.win.ez") == "主界面" && default_eproj_filename("a/b:c") == "a_b_c.eproj");
    CHECK(fs_path_to_utf8(workspace_file_for_eproj(utf8_to_fs_path("proj/示例.eproj"))) == "proj/.easy/示例.workspace.json");

    const std::string manifest_jsonc = R"({
        // 清单
        "standard": "e26", "name": "日喝咖啡", "target": "UniversalApp", "version": "1.2.3",
        "entry": { "window": "主界面", "subprogram": "_启动子程序" },
        "libraries": ["ert", "algui", { "stem": "sqlite3", "minVersion": "1.0" }],
        "conditions": { "active": "专业版", "profiles": { "默认": [], "专业版": ["PRO"] } },
        "modules": [{ "path": "modules/helper.ec", "alias": "助手" }],
        "metadata": { "author": "EasyMaxCore", "icon": "@file:assets/app.ico" },
    })";
    EzManifest m1, m2;
    std::string err;
    CHECK(parse_ez_manifest(manifest_jsonc, m1, &err));
    const std::string m_written = write_ez_manifest(m1, true);
    CHECK(m_written.find("\"sourceDir\"") == std::string::npos);
    CHECK(parse_ez_manifest(m_written, m2, &err));
    CHECK(m2.name == m1.name && m2.version == m1.version && m2.libraries == m1.libraries && m2.conditions == m1.conditions);

    EzManifest m_coloc;
    CHECK(parse_ez_manifest(R"({"standard":"e26","name":"Alpha","target":"WinConsole","sourceDir":"alpha.src/"})", m_coloc, &err));
    CHECK(m_coloc.effective_forms_dir() == "alpha.src/forms" && m_coloc.effective_assets_dir() == "alpha.src/assets");

    const std::string ws_jsonc = R"({
        "version": 1,
        "openTabs": [{ "file": "src/main.ez", "kind": "code", "pinned": true }],
        "activeTab": "src/main.ez",
        "cursors": { "src/main.ez": { "line": 12, "col": 5, "foldedSubs": ["辅助"] } },
        "breakpoints": [{ "file": "src/main.ez", "line": 15, "condition": "计数 ＞ 3" }],
        "ideEnabledLibraries": ["ert", "algui", "internet", "eGrid"],
        "activeBuildTarget": { "os": "Windows", "arch": "x64", "link": "static", "debug": true }
    })";
    EzWorkspaceState ws1, ws2;
    CHECK(parse_ez_workspace_state(ws_jsonc, ws1, &err) && parse_ez_workspace_state(write_ez_workspace_state(ws1, true), ws2, &err));
    CHECK(ws2.open_tabs == ws1.open_tabs && ws2.cursors == ws1.cursors &&
          ws2.breakpoints == ws1.breakpoints && ws2.ide_enabled_libraries == ws1.ide_enabled_libraries);

    EzManifest bad;
    CHECK(!parse_ez_manifest(R"({"standard":"e25","name":"x","target":"WinForm"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"e26","name":"x","target":"WinForm","sourceDir":"../escape"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"e26","name":"x","target":"WinForm","formsDir":"/abs/forms"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"e26","name":"x","target":"WinForm","assetsDir":"C:/assets"})", bad, &err));
}

// 多文件扫描、两遍声明解析（跨文件前向引用/类继承/窗口配对）、同目录多工程隔离与导出往返
void test_multifile_project_and_isolation() {
    using namespace easy_lang;
    const auto tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tmp_root = std::filesystem::temp_directory_path() / ("easy_lang_test_" + tag);
    const auto export_root = std::filesystem::temp_directory_path() / ("easy_lang_export_" + tag);
    const auto shared_root = std::filesystem::temp_directory_path() / ("easy_lang_coloc_" + tag);

    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);
    std::filesystem::remove_all(export_root, ec);
    std::filesystem::remove_all(shared_root, ec);

    // 1. 标准目录工程：跨文件前向引用 + 类继承 + 窗口配对 + 扩展属性 + 导出往返
    write_file_utf8(tmp_root / utf8_to_fs_path("示例工程.eproj"),
                    R"({"standard":"e26","name":"示例工程","target":"WinForm","entry":{"window":"主窗口","subprogram":"_启动子程序"},"libraries":["algui"]})");
    write_file_utf8(tmp_root / ".easy" / "build" / "ignored.ez", ".版本 2\n.程序集 忽略\n");
    write_file_utf8(tmp_root / "src" / "app.global.ez", ".版本 2\n.全局变量 当前订单, 订单信息, 公开\n    .属性 @JSON名, current_order\n");
    write_file_utf8(tmp_root / "src" / "models.type.ez", ".版本 2\n.数据类型 订单信息, 公开\n    .成员 编号, 整数型\n    .成员 标签, 文本型, , \"0\"\n");
    write_file_utf8(tmp_root / "src" / "base.cls.ez", ".版本 2\n.程序集 基础实体, , 公开\n");
    write_file_utf8(tmp_root / "src" / "order.cls.ez", ".版本 2\n.程序集 订单服务, 基础实体, 公开\n.子程序 加载, 逻辑型, 公开\n    返回 (真)\n");
    write_file_utf8(tmp_root / "src" / "app.const.ez", ".版本 2\n.常量 应用名称, “示例”, 公开\n.图片 图标_确认, \"@file:assets/ok.png\", 公开\n");
    write_file_utf8(tmp_root / "src" / "native.extern.ez",
                    ".版本 2\n.DLL命令 取系统毫秒, 整数型, 公开\n    .属性 @启用条件, Windows\n    .DLL库 kernel32.dll\n    .DLL入口 GetTickCount\n    .DLL参数 缓冲, 字节型, 传址, 数组\n        .属性 @边界编码, GBK\n");
    write_file_utf8(tmp_root / "src" / "main.ez",
                    ".版本 2\n.程序集 启动程序集\n.子程序 _启动子程序, 整数型, 公开\n    .局部变量 服务, 订单服务\n    .局部变量 缓冲, 字节型, , \"16\"\n    返回 (0)\n");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.win.ez"), ".版本 2\n.程序集 窗口程序集_主窗口\n.子程序 _按钮_确定_被单击\n    返回 ()\n");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.ui.ez"), "@后端: win32\n窗口 主窗口 { 标题: \"示例\", 宽: 640, 高: 480 }\n");
    write_file_utf8(tmp_root / "assets" / "ok.png", "PNGDATA");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.列表1.bin"), "BLOB");

    EzProjectScan scan;
    std::string err;
    CHECK(scan_ez_project_dir(tmp_root, scan, &err) && scan.source_files.size() == 8 && scan.ui_files.size() == 1);
    CHECK(find_paired_ui_file(scan, "forms/主窗口.win.ez")->rel_path == "forms/主窗口.ui.ez");

    EzManifest loaded_manifest;
    const auto skel = load_ez_project_skeleton(tmp_root, &loaded_manifest);
    CHECK(skel.ok && skel.project.program.libraries.size() == 2 && skel.project.program.libraries[0].file == "ert");
    CHECK(skel.project.program.globals[0].type == skel.project.program.dataTypes[0].id);

    const eobjparse::sections::Assembly* cls_base = nullptr;
    const eobjparse::sections::Assembly* cls_order = nullptr;
    const eobjparse::sections::Assembly* win_asm = nullptr;
    for (const auto& a : skel.project.program.assemblies) {
        if (a.name == "基础实体") cls_base = &a;
        if (a.name == "订单服务") cls_order = &a;
        if (a.name == "窗口程序集_主窗口") win_asm = &a;
    }
    CHECK(cls_base && cls_order && cls_order->baseClass == cls_base->id);
    CHECK(win_asm && win_asm->IsWindow() && skel.project.resource.forms[0].record.assemblyId == win_asm->id);
    const auto* main_h = skel.project.program.FindHandler(skel.project.program.mainMethod);
    CHECK(main_h && main_h->localVariables[0].type == cls_order->id);
    CHECK(skel.project.extendedAttributes.FindFirst(skel.project.program.dllCommands[0].id, 0, "启用条件") != nullptr);
    CHECK(skel.source_map.find_declaration("datatype:订单信息")->file == "src/models.type.ez");

    CHECK(write_ez_project_skeleton(export_root, skel.project, &loaded_manifest, &err));
    const auto reloaded = load_ez_project_skeleton(export_root);
    CHECK(reloaded.ok && reloaded.project.program.assemblies.size() == skel.project.program.assemblies.size() &&
          (reloaded.project.program.dllCommands[0].parameterList[0].flags & 0x0Au) == 0x0Au);

    // 未知类型诊断 E2001
    EzManifest bad_m;
    bad_m.name = "Bad";
    const auto bad_skel = parse_ez_declarations(bad_m, {{"src/bad.global.ez", EzFileKind::Globals, ".版本 2\n.全局变量 X, 不存在\n"}});
    CHECK(!bad_skel.ok && !bad_skel.diagnostics.empty() && bad_skel.diagnostics[0].code == "E2001");

    // 跨文件重名 .数据类型（E2003）、重复 .成员（E2004）与空名 .数据类型不穿透成员到前一结构
    {
        const auto dup_dt = parse_ez_declarations(bad_m, {
            {"src/a.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 重复结构, 公开\n    .成员 编号, 整数型\n"},
            {"src/proto_gen/b.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 重复结构, 公开\n    .成员 名称, 文本型\n"},
        });
        CHECK(!dup_dt.ok && !dup_dt.diagnostics.empty() && dup_dt.diagnostics[0].code == "E2003" &&
              dup_dt.project.program.dataTypes.size() == 1 && dup_dt.project.program.dataTypes[0].memberList.size() == 1);

        const auto dup_mem = parse_ez_declarations(bad_m, {
            {"src/m.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 账单\n    .成员 金额, 整数型\n    .成员 金额, 双精度小数型\n"},
        });
        CHECK(!dup_mem.ok && !dup_mem.diagnostics.empty() && dup_mem.diagnostics[0].code == "E2004" &&
              dup_mem.project.program.dataTypes.size() == 1 && dup_mem.project.program.dataTypes[0].memberList.size() == 1);

        const auto empty_dt = parse_ez_declarations(bad_m, {
            {"src/e.type.ez", EzFileKind::DataTypes,
             ".版本 2\n.数据类型 正常结构\n    .成员 甲, 整数型\n.数据类型 \n    .成员 孤立成员, 文本型\n"},
        });
        CHECK(empty_dt.project.program.dataTypes.size() == 1 &&
              empty_dt.project.program.dataTypes[0].memberList.size() == 1 &&
              empty_dt.project.program.dataTypes[0].memberList[0].name == "甲");
    }

    // load_ez_project_for_compile 同样拦截重名 .数据类型 并记录 DataType 声明位置
    {
        const auto dt_root = std::filesystem::temp_directory_path() / "easy_lang_dt_bugfix_test";
        std::filesystem::remove_all(dt_root, ec);
        write_file_utf8(dt_root / "dt.eproj",
                        R"({"standard":"e26","name":"DtTest","target":"WinConsole","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
        write_file_utf8(dt_root / "src" / "main.ez", ".版本 2\n.程序集 启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (0)\n");
        write_file_utf8(dt_root / "src" / "proto_gen" / "user.type.ez",
                        ".版本 2\n.数据类型 用户模型, 公开\n    .成员 编号, 整数型\n");
        EzCompileLoadResult ok_res;
        EzCompileLoadOptions copts;
        copts.require_manifest = true;
        CHECK(load_ez_project_for_compile(dt_root / "dt.eproj", ok_res, copts) && ok_res.ok);
        bool found_dt_loc = false;
        for (const auto& dl : ok_res.decl_locations) {
            if (dl.kind == EzDeclLocation::Kind::DataType && dl.location.file == "src/proto_gen/user.type.ez") {
                found_dt_loc = true;
                break;
            }
        }
        CHECK(found_dt_loc);

        write_file_utf8(dt_root / "src" / "types.type.ez",
                        ".版本 2\n.数据类型 用户模型, 公开\n    .成员 冲突, 文本型\n");
        EzCompileLoadResult dup_res;
        CHECK(!load_ez_project_for_compile(dt_root / "dt.eproj", dup_res, copts) && !dup_res.ok &&
              !dup_res.diagnostics.empty() && dup_res.diagnostics[0].code == "E2003");
        std::filesystem::remove_all(dt_root, ec);
    }

    // 2. 同目录多 .eproj 隔离（alpha.src vs beta.src 与无关兄弟目录）
    const auto alpha_eproj = shared_root / "alpha.eproj";
    const auto beta_eproj = shared_root / "beta.eproj";
    write_file_utf8(alpha_eproj, R"({"standard":"e26","name":"Alpha","target":"WinConsole","sourceDir":"alpha.src","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
    write_file_utf8(beta_eproj, R"({"standard":"e26","name":"Beta","target":"WinConsole","sourceDir":"beta.src","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
    write_file_utf8(shared_root / "alpha.src" / "main.ez", ".版本 2\n.程序集 Alpha启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (0)\n");
    write_file_utf8(shared_root / "beta.src" / "main.ez", ".版本 2\n.程序集 Beta启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (1)\n");
    write_file_utf8(shared_root / "beta.src" / "secret.global.ez", ".版本 2\n.全局变量 Beta专属, 整数型, 公开\n");
    write_file_utf8(shared_root / utf8_to_fs_path("图库/rogue.ez"), ".版本 2\n.程序集 外部误扫\n");

    CHECK(resolve_eproj_manifest(shared_root / "alpha.src" / "main.ez") == alpha_eproj);
    CHECK(resolve_eproj_manifest(shared_root / utf8_to_fs_path("图库/rogue.ez")).empty());

    EzCompileLoadResult alpha_res, beta_res, missing_res;
    EzCompileLoadOptions compile_opts;
    compile_opts.require_manifest = true;
    CHECK(load_ez_project_for_compile(alpha_eproj, alpha_res, compile_opts) && alpha_res.ok);
    CHECK(alpha_res.project.program.globals.empty() && alpha_res.project.program.assemblies.size() == 1);
    CHECK(load_ez_project_for_compile(shared_root / "beta.src" / "main.ez", beta_res, compile_opts) && beta_res.ok);
    CHECK(beta_res.manifest_path == beta_eproj && beta_res.project.program.globals[0].name == "Beta专属");
    std::filesystem::create_directories(export_root / "empty_missing", ec);
    CHECK(!load_ez_project_for_compile(export_root / "empty_missing", missing_res, compile_opts) &&
          !missing_res.diagnostics.empty() && missing_res.diagnostics[0].code == "E1002");

    std::filesystem::remove_all(tmp_root, ec);
    std::filesystem::remove_all(export_root, ec);
    std::filesystem::remove_all(shared_root, ec);
}

} // namespace

int main() {
    test_lexer();
    test_ui_dsl_roundtrip();
    test_source_map();
    test_manifest_and_workspace();
    test_multifile_project_and_isolation();

    if (g_failures == 0) {
        std::cout << "easy_lang_tests: PASS (" << g_checks << "/" << g_checks << " checks)\n";
        return 0;
    }
    std::cerr << "easy_lang_tests: FAIL (" << g_failures << "/" << g_checks << ")\n";
    return 1;
}
