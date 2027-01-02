#include "test_easy_lang_harness.hpp"

#include <fstream>
#include <iostream>
#include <sstream>

namespace easy_lang_test {

namespace {

int g_checks = 0;
int g_failures = 0;

} // namespace

void check_impl(bool cond, const char* expr, const char* file, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::cerr << "[失败] " << file << ":" << line << ": " << expr << "\n";
    }
}

int total_checks() noexcept {
    return g_checks;
}

int total_failures() noexcept {
    return g_failures;
}

void write_file_utf8(const std::filesystem::path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    CHECK(ofs.good());
}

std::string read_file_utf8(const std::filesystem::path& path, bool* ok) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (ok) *ok = false;
        return {};
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (ok) *ok = true;
    return oss.str();
}

std::vector<std::string> split_lines_utf8(std::string_view content) {
    if (content.size() >= 3u &&
        static_cast<unsigned char>(content[0]) == 0xEFu &&
        static_cast<unsigned char>(content[1]) == 0xBBu &&
        static_cast<unsigned char>(content[2]) == 0xBFu) {
        content.remove_prefix(3);
    }
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= content.size()) {
        size_t nl = content.find('\n', pos);
        const bool last = (nl == std::string_view::npos);
        if (last) nl = content.size();
        std::string_view ln = content.substr(pos, nl - pos);
        if (!ln.empty() && ln.back() == '\r') ln.remove_suffix(1);
        out.emplace_back(ln);
        if (last) break;
        pos = nl + 1;
    }
    return out;
}

std::string_view trim_line_sv(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

ConformanceStatementEnv::ConformanceStatementEnv() {
    register_var("甲", edk::abi::sdt_int);
    register_var("乙", edk::abi::sdt_int);
    register_var("结果", edk::abi::sdt_int);
    register_var("计数", edk::abi::sdt_int);
    register_var("载荷", edk::abi::kJsonDataType);
}

uint32_t ConformanceStatementEnv::register_var(const std::string& name, uint32_t type_id) {
    auto it = vars_.find(name);
    if (it != vars_.end()) return it->second.id;
    const uint32_t id = (edk::ids::kScopeLocal | edk::ids::kKindVariable) | next_id_++;
    vars_.emplace(name, VarSlot{id, type_id});
    return id;
}

std::optional<easy_lang::ResolvedCall> ConformanceStatementEnv::find_call(std::string_view name_utf8,
                                                                          std::string&) {
    using namespace easy_lang;
    if (name_utf8 == "返回") return default_core_call_for_syntax_key(SyntaxKey::kReturn);
    if (name_utf8 == "返回错误") return default_core_call_for_syntax_key(SyntaxKey::kReturnError);
    if (name_utf8 == "跳出循环") return default_core_call_for_syntax_key(SyntaxKey::kBreak);
    if (name_utf8 == "到循环尾") return default_core_call_for_syntax_key(SyntaxKey::kContinue);
    if (name_utf8 == "结束") return default_core_call_for_syntax_key(SyntaxKey::kEnd);

    ResolvedCall rc;
    rc.library_slot = eobjparse::program::CallLibrary::kUserSubprogram;
    if (name_utf8 == "易错查询") {
        rc.command_id = 0x04000101u;
        rc.return_type = edk::abi::sdt_int;
        rc.expected_args = 1;
        rc.is_fallible = true;
        return rc;
    }
    if (name_utf8 == "异步任务A" || name_utf8 == "异步任务B") {
        rc.command_id = (name_utf8 == "异步任务A") ? 0x04000102u : 0x04000103u;
        rc.return_type = edk::abi::sdt_int;
        rc.expected_args = 1;
        return rc;
    }
    if (name_utf8 == "后台写日志" || name_utf8 == "记录日志") {
        rc.command_id = (name_utf8 == "后台写日志") ? 0x04000104u : 0x04000105u;
        rc.return_type = 0u;
        rc.expected_args = 1;
        return rc;
    }
    rc.command_id = 0x04000200u;
    rc.return_type = edk::abi::sdt_int;
    rc.expected_args = -1;
    return rc;
}

std::optional<easy_lang::ResolvedReference> ConformanceStatementEnv::find_reference(
    std::string_view name_utf8, bool, bool, std::string& out_error) {
    auto it = vars_.find(std::string(name_utf8));
    if (it == vars_.end()) {
        out_error = "未定义变量: " + std::string(name_utf8);
        return std::nullopt;
    }
    easy_lang::ResolvedReference ref;
    ref.id = it->second.id;
    ref.type = it->second.type;
    return ref;
}

std::optional<easy_lang::ResolvedMember> ConformanceStatementEnv::find_member(
    uint32_t owner_type, std::string_view member_utf8, bool, bool, std::string& out_error) {
    if (owner_type == edk::abi::kErrorInfoDataType) {
        easy_lang::ResolvedMember m;
        m.encoded_owner_type = owner_type;
        if (member_utf8 == "代码") {
            m.member_id = 1u;
            m.value_type = edk::abi::sdt_int;
            return m;
        }
        if (member_utf8 == "信息" || member_utf8 == "来源" || member_utf8 == "调用栈") {
            m.member_id = 2u;
            m.value_type = edk::abi::sdt_text;
            return m;
        }
    }
    out_error = "未知成员: " + std::string(member_utf8);
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> ConformanceStatementEnv::find_member_call(
    uint32_t, std::string_view, std::string& out_error) {
    out_error = "未定义成员方法";
    return std::nullopt;
}

std::optional<easy_lang::ResolvedConstant> ConformanceStatementEnv::resolve_constant(
    std::string_view, std::string& out_error) {
    out_error = "未定义常量";
    return std::nullopt;
}

std::optional<uint32_t> ConformanceStatementEnv::resolve_subprogram_address(
    std::string_view, std::string& out_error) {
    out_error = "未定义子程序地址";
    return std::nullopt;
}

std::optional<uint32_t> ConformanceStatementEnv::declare_catch_local(
    std::string_view var_name_utf8, std::string&) {
    return register_var(std::string(var_name_utf8), edk::abi::kErrorInfoDataType);
}

bool compile_stmt_lines_sequence(const std::vector<std::string>& lines,
                                 ConformanceStatementEnv& env,
                                 bool handler_is_fallible,
                                 std::string* out_err) {
    using namespace easy_lang;
    StatementCompileOptions opts;
    opts.enforce_modern_keywords = true;
    opts.enforce_flow_rules = true;
    opts.handler_is_fallible = handler_is_fallible;
    opts.allow_json_literals = true;
    std::vector<ControlFrame> stack;
    eobjparse::bytes stream;
    int32_t line_no = 0;
    for (const auto& raw : lines) {
        ++line_no;
        const std::string_view t = trim_line_sv(raw);
        if (t.empty() || t.starts_with("'") || t.starts_with("//")) continue;
        opts.line_no = line_no;
        const auto res = compile_statement_line(env, t, &stack, stream, opts);
        if (!res.ok) {
            if (out_err) *out_err = res.error_message;
            return false;
        }
    }
    if (!stack.empty()) {
        if (out_err) *out_err = "控制流块未闭合";
        return false;
    }
    return true;
}

} // namespace easy_lang_test

int main() {
    easy_lang_test::test_lexer();
    easy_lang_test::test_ui_dsl_roundtrip();
    easy_lang_test::test_source_map();
    easy_lang_test::test_manifest_and_workspace();
    easy_lang_test::test_decl_line_and_class_roundtrip();
    easy_lang_test::test_multifile_project_and_isolation();
    easy_lang_test::test_conditional_compilation_unification();
    easy_lang_test::test_easy_conformance_corpus();
    easy_lang_test::test_malformed_and_boundary_inputs();

    if (easy_lang_test::total_failures() == 0) {
        std::cout << "easy_lang_tests: PASS (" << easy_lang_test::total_checks()
                  << "/" << easy_lang_test::total_checks() << " checks)\n";
        return 0;
    }
    std::cerr << "easy_lang_tests: FAIL (" << easy_lang_test::total_failures()
              << "/" << easy_lang_test::total_checks() << ")\n";
    return 1;
}
