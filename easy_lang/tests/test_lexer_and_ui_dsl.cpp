#include "test_easy_lang_harness.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace easy_lang_test {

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

} // namespace easy_lang_test
