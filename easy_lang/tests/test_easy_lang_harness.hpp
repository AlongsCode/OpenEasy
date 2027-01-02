#pragma once

#include "easy_lang/decl_line.hpp"
#include "easy_lang/ez_compiler.hpp"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/lexer.hpp"
#include "easy_lang/source_map.hpp"
#include "easy_lang/statement_compiler.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easy_lang_test {

void check_impl(bool cond, const char* expr, const char* file, int line);
int total_checks() noexcept;
int total_failures() noexcept;

void write_file_utf8(const std::filesystem::path& path, std::string_view content);
std::string read_file_utf8(const std::filesystem::path& path, bool* ok = nullptr);
std::vector<std::string> split_lines_utf8(std::string_view content);
std::string_view trim_line_sv(std::string_view s) noexcept;

class ConformanceStatementEnv final : public easy_lang::StatementCompileEnv {
public:
    ConformanceStatementEnv();

    uint32_t register_var(const std::string& name, uint32_t type_id);

    std::optional<easy_lang::ResolvedCall> find_call(std::string_view name_utf8,
                                                     std::string& out_error) override;
    std::optional<easy_lang::ResolvedReference> find_reference(std::string_view name_utf8,
                                                               bool is_lhs,
                                                               bool speculative,
                                                               std::string& out_error) override;
    std::optional<easy_lang::ResolvedMember> find_member(uint32_t owner_type,
                                                         std::string_view member_utf8,
                                                         bool is_lhs,
                                                         bool speculative,
                                                         std::string& out_error) override;
    std::optional<easy_lang::ResolvedCall> find_member_call(uint32_t owner_type,
                                                            std::string_view method_utf8,
                                                            std::string& out_error) override;
    std::optional<easy_lang::ResolvedConstant> resolve_constant(std::string_view cname,
                                                                std::string& out_error) override;
    std::optional<uint32_t> resolve_subprogram_address(std::string_view sub_name,
                                                       std::string& out_error) override;
    std::optional<uint32_t> declare_catch_local(std::string_view var_name_utf8,
                                                std::string& out_error) override;

private:
    struct VarSlot {
        uint32_t id = 0;
        uint32_t type = 0;
    };
    std::unordered_map<std::string, VarSlot> vars_;
    uint32_t next_id_ = 1u;
};

bool compile_stmt_lines_sequence(const std::vector<std::string>& lines,
                                 ConformanceStatementEnv& env,
                                 bool handler_is_fallible,
                                 std::string* out_err = nullptr);

void test_lexer();
void test_ui_dsl_roundtrip();
void test_source_map();
void test_manifest_and_workspace();
void test_decl_line_and_class_roundtrip();
void test_multifile_project_and_isolation();
void test_conditional_compilation_unification();
void test_easy_conformance_corpus();
void test_malformed_and_boundary_inputs();

} // namespace easy_lang_test

#define CHECK(expr) ::easy_lang_test::check_impl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
