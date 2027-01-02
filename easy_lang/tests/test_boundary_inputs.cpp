#include "test_easy_lang_harness.hpp"

#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang_test {

// 异常/边界输入健壮性测试（非法 UTF-8、未闭合字符串、深度嵌套括号、空块、缺失列/制表符、非法属性语法与确定性模糊输入）
void test_malformed_and_boundary_inputs() {
    using namespace easy_lang;

    // 1. 非法/截断 UTF-8 字节序列：不得崩溃、死循环或越界读
    const std::vector<std::string> bad_utf8_samples = {
        std::string("\xC2", 1),                          // 截断 2 字节头
        std::string("\xE4\xB8", 2),                      // 截断 3 字节汉字
        std::string("\xF0\x9F\x98", 3),                  // 截断 4 字节表情
        std::string("\x80\xBF\xFE\xFF", 4),              // 孤立续字节与非法首字节
        std::string("a ＝ \"\xE4\xB8\" ＋ \xFF", 13),    // 字符串内截断 UTF-8 + 尾随非法字节
        std::string(".版本 2\n.程序集 \xE4\xB8\n.局部变量 \xF0\x9F, 整数型\n", 41),
        std::string("窗口 \xE4\xB8 { 标题: \"\xC2\" }", 24),
        std::string("a ＝ 1 \0 b ＝ 2", 13),              // 嵌入 NUL 字节
    };
    for (const auto& s : bad_utf8_samples) {
        const auto lr = lex_source(s);
        CHECK(!lr.tokens.empty() && lr.tokens.back().kind == TokenKind::EndOfFile);
        const auto slr = lex_statement_tokens(s);
        (void)slr;
        const auto ui = eui_to_json(s);
        (void)ui;
        EzManifest m;
        m.name = "bad_utf8";
        const auto skel = parse_ez_declarations(m, {{"src/bad.ez", EzFileKind::Assembly, s}});
        (void)skel;
    }

    // 2. 未闭合字符串与未闭合注释边界
    CHECK(!lex_source("\"unclosed").ok);
    CHECK(!lex_source("\"trailing_slash\\").ok);
    CHECK(!lex_source("\"bad_escape\\u12").ok);
    CHECK(!lex_source("\"line1\nline2\"").ok);
    CHECK(!lex_source("“未闭合中文").ok);
    CHECK(!lex_source("“外层“内层”仍未闭合").ok);
    CHECK(!lex_statement_tokens("甲 ＝ \"未闭合").ok);
    CHECK(!lex_statement_tokens("甲 ＝ “未闭合").ok);
    CHECK(!eui_to_json("窗口 W { 标题: \"未闭合 }").ok);
    CHECK(!eui_to_json("窗口 W { 标题: “未闭合 }").ok);
    CHECK(!eui_to_json("@样式 { .a { color: red;\n窗口 W {}").ok);
    CHECK(!eui_to_json("/* 未闭合注释\n窗口 W {}").ok);

    // 3. 深度嵌套圆括号/方括号/花括号（平衡与失衡）
    {
        std::string deep_expr;
        constexpr int kDepth = 160;
        for (int i = 0; i < kDepth; ++i) deep_expr.push_back('(');
        deep_expr += "1";
        for (int i = 0; i < kDepth; ++i) deep_expr.push_back(')');

        const auto lr = lex_source(deep_expr);
        CHECK(lr.ok && lr.tokens.size() == static_cast<size_t>(kDepth * 2 + 2));

        const auto slr = lex_statement_tokens("甲 ＝ " + deep_expr);
        CHECK(slr.ok);

        ConformanceStatementEnv env;
        std::vector<ControlFrame> stack;
        eobjparse::bytes stream;
        StatementCompileOptions opts;
        const auto cr = compile_statement_line(env, "甲 ＝ " + deep_expr, &stack, stream, opts);
        CHECK(cr.ok);

        // 失衡深括号必须安全报语法错误而非崩溃
        std::string unbalanced_open(160, '(');
        unbalanced_open += "1)";
        const auto cr_bad1 = compile_statement_line(env, "甲 ＝ " + unbalanced_open, &stack, stream, opts);
        CHECK(!cr_bad1.ok);

        std::string unbalanced_close = "(1";
        unbalanced_close.append(160, ')');
        const auto cr_bad2 = compile_statement_line(env, "甲 ＝ " + unbalanced_close, &stack, stream, opts);
        CHECK(!cr_bad2.ok);
    }
    {
        // UI DSL 深嵌套容器与失衡花括号
        std::string deep_ui = "窗口 根 {\n";
        constexpr int kUiDepth = 48;
        for (int i = 0; i < kUiDepth; ++i) deep_ui += "容器 C" + std::to_string(i) + " {\n";
        deep_ui += "标签 叶 { 文本: \"深\" }\n";
        for (int i = 0; i < kUiDepth; ++i) deep_ui += "}\n";
        deep_ui += "}\n";
        CHECK(eui_to_json(deep_ui).ok);

        std::string broken_ui = "窗口 根 {";
        for (int i = 0; i < 64; ++i) broken_ui += " 容器 C {";
        CHECK(!eui_to_json(broken_ui).ok);
    }

    // 4. 空输入与空流程块边界
    {
        const auto empty_lex = lex_source("");
        CHECK(empty_lex.ok && empty_lex.tokens.size() == 1u && empty_lex.tokens[0].kind == TokenKind::EndOfFile);
        const auto ws_lex = lex_source("   \t\r\n　\n");
        CHECK(ws_lex.ok && ws_lex.tokens.size() == 1u);
        CHECK(!eui_to_json("").ok && !eui_to_json("   \n\t  ").ok);
        CHECK(eui_to_json("窗口 空窗 {}").ok);
        CHECK(eui_to_json("页面 空页 {}").ok);

        ConformanceStatementEnv env;
        CHECK(compile_stmt_lines_sequence({"如果真 (真)", "如果真结束"}, env, false));
        CHECK(compile_stmt_lines_sequence({"如果 (真)", "否则", "如果结束"}, env, false));
        CHECK(compile_stmt_lines_sequence({"判断循环首 (假)", "判断循环尾 ()"}, env, false));
        CHECK(compile_stmt_lines_sequence({".尝试", ".出错", ".尝试结束"}, env, false));
        CHECK(!compile_stmt_lines_sequence({".出错", ".尝试结束"}, env, false));
        CHECK(!compile_stmt_lines_sequence({"否则", "如果结束"}, env, false));
        CHECK(!compile_stmt_lines_sequence({"如果真结束"}, env, false));
    }

    // 5. 缺失列、空列、多余逗号与制表符误替代逗号的声明表边界
    {
        EzManifest m;
        m.name = "boundary_decls";
        const std::string messy =
            ".版本 2\n"
            ".程序集\n"
            ".程序集变量 \n"
            ".程序集变量 无类型变量\n"
            ".子程序 \n"
            ".子程序 合法子程序, , , ,\n"
            ".参数 \n"
            ".参数 缺类型参数\n"
            ".局部变量 \n"
            ".局部变量\t制表符误分隔\t整数型\n"
            ".局部变量 多余逗号, , , , , ,\n"
            ".局部变量 畸形数组, 整数型, , \"abc,-1,\"\n";
        const auto skel = parse_ez_declarations(m, {{"src/messy.ez", EzFileKind::Assembly, messy}});
        CHECK(skel.ok);
        CHECK(skel.project.program.assemblies.size() == 1u && skel.project.program.assemblies[0].name == "messy");
        CHECK(skel.project.program.handlers.size() == 1u && skel.project.program.handlers[0].name == "合法子程序");
        CHECK(skel.project.program.handlers[0].argumentVariables.size() == 1u &&
              skel.project.program.handlers[0].argumentVariables[0].type == edk::abi::sdt_int);
        CHECK(skel.project.program.handlers[0].localVariables.size() == 3u);

        const std::string messy_const = ".版本 2\n.常量 \n.常量 空值常量, \n.图片 无路径, \n";
        const auto cskel = parse_ez_declarations(m, {{"src/c.const.ez", EzFileKind::Constants, messy_const}});
        CHECK(cskel.ok && cskel.project.resource.constants.size() == 2u);
    }

    // 6. 非法属性与 @ 指令语法边界
    {
        EzManifest m;
        m.name = "bad_attrs";
        const std::string attr_src =
            ".版本 2\n"
            ".属性 孤立属性, 真\n"
            ".程序集 属性测试\n"
            ".属性\n"
            ".属性   \n"
            ".属性 , 仅值无名\n"
            ".属性 @\n"
            ".属性 @   , 空名\n"
            ".属性 有效开关\n"
            ".属性 @有效键值, 值1\n";
        const auto skel = parse_ez_declarations(m, {{"src/attrs.ez", EzFileKind::Assembly, attr_src}});
        CHECK(skel.ok);
        for (const auto& entry : skel.project.extendedAttributes.entries) {
            CHECK(entry.targetId != 0u);
            CHECK(!entry.name.empty());
        }
        CHECK(skel.project.extendedAttributes.FindFirst(skel.project.program.assemblies[0].id, 0, "有效开关") != nullptr);
        CHECK(skel.project.extendedAttributes.FindFirst(skel.project.program.assemblies[0].id, 0, "有效键值") != nullptr);

        // UI DSL 非法 @ 指令与 @资源/@文件 语法
        CHECK(!eui_to_json("@\n窗口 W {}").ok);
        CHECK(!eui_to_json("@123\n窗口 W {}").ok);
        CHECK(!eui_to_json("@版本: abc\n窗口 W {}").ok);
        CHECK(!eui_to_json("@后端: \n窗口 W {}").ok);
        CHECK(!eui_to_json("@程序集: \n窗口 W {}").ok);
        CHECK(!eui_to_json("窗口 W { 按钮 B { 图标: @资源 } }").ok);
        CHECK(!eui_to_json("窗口 W { 按钮 B { 图标: @资源() } }").ok);
        CHECK(!eui_to_json("窗口 W { 按钮 B { 图标: @资源(123) } }").ok);
        CHECK(!eui_to_json("窗口 W { 按钮 B { 图标: @文件(\"a.bin\" } }").ok);
        CHECK(!eui_to_json("窗口 W { 按钮 B { 图标: @未知引用(\"a.bin\") } }").ok);
        CHECK(!eui_to_json("@后端: win32\n页面 非法根 {}").ok);
    }

    // 7. 确定性伪随机字节/片段压力测试（确保绝不崩溃或越界）
    {
        static constexpr std::string_view kAtoms[] = {
            ".版本 2\n", ".程序集 ", ".类 ", ".子程序 ", ".参数 ", ".局部变量 ", ".属性 ",
            ".尝试\n", ".出错 (", ".尝试结束\n", ".并发\n", ".并发结束\n",
            "如果真 (", "如果真结束\n", "窗口 ", "页面 ", "@后端: ", "@资源(\"",
            "\"", "“", "”", "(", ")", "[", "]", "{", "}", ",", "，", ":", "：",
            "=", "＝", "==", "≠", "#", "&", "//", "'", "0x", "0b", "1_2", "\t", "\n",
            "甲", "乙", "真", "假", "\xC2", "\xE4\xB8", "\xFF",
        };
        uint64_t state = 0x9E3779B97F4A7C15ull;
        auto next_u32 = [&]() -> uint32_t {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            return static_cast<uint32_t>(state);
        };
        EzManifest fuzz_m;
        fuzz_m.name = "fuzz";
        for (int iter = 0; iter < 120; ++iter) {
            std::string sample;
            const uint32_t parts = 4u + (next_u32() % 20u);
            for (uint32_t p = 0; p < parts; ++p) {
                sample += kAtoms[next_u32() % std::size(kAtoms)];
            }
            const auto lr = lex_source(sample);
            CHECK(!lr.tokens.empty() && lr.tokens.back().kind == TokenKind::EndOfFile);
            (void)lex_statement_tokens(sample);
            (void)eui_to_json(sample);
            (void)parse_ez_declarations(fuzz_m, {{"src/fuzz.ez", EzFileKind::Assembly, sample}});
        }
    }
}

} // namespace easy_lang_test
