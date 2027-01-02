#pragma once

#include "ez_export.hpp"
#include "migration.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define EM_TEST_REQ(cond, msg) do { if (!(cond)) return std::unexpected(msg); } while (0)

namespace migrate::test_detail {

edk::bytes make_var_ref(u32 id, const std::vector<std::pair<u32, u32>>& members = {});
edk::bytes make_text_arg(std::string_view text);
edk::bytes make_number_arg(double value);
edk::bytes make_token_u32_arg(prog::Token tok, u32 id);
edk::bytes make_call(bool expr, u32 cmd, u16 slot, const edk::bytes& recv,
                     const std::vector<edk::bytes>& args, u16 flags = 0u);
edk::bytes make_call_stmt(u32 cmd, u16 slot, const std::vector<edk::bytes>& args, u16 flags = 0u);
edk::bytes make_recv_chain(u32 var_id, const std::vector<std::pair<u32, u32>>& members = {});
edk::bytes join_stmts(const std::vector<edk::bytes>& list, std::vector<u32>* offsets_out = nullptr);
std::string_view first_issue_msg(const Report& rep);

sec::Variable make_var(u32 id, u32 type, std::string name);
sec::DllCommand make_dll(u32 id, std::string name, u32 ret_type,
                         std::vector<sec::Variable> params, u32 flags = 0u);
sec::Handler make_handler(u32 id, u32 asm_id, std::string name, edk::bytes stmts = {},
                          std::vector<u32> offs = {}, u32 flags = 0u, u32 ret = 0u);
sec::LibraryDescriptor make_lib(std::string file, std::string guid, std::string name = {},
                                bool well_formed = false, u32 major = 0, u32 minor = 0);
sec::DataType make_dt(u32 id, std::string name, std::vector<sec::Variable> members, u32 flags = 0u);
sec::Assembly make_asm(u32 id, std::string name, std::vector<u32> members = {}, u32 owner = 0u,
                       u32 base_cls = 0u, std::vector<sec::Variable> vars = {});
sec::ResourceConstant make_const(u32 id, edk::ids::ResourceKind kind, u32 type, std::string name,
                                 sec::ConstantValue::Kind vkind, std::string text, edk::bytes bin = {});

std::pair<Environment, Environment> build_envs(u32 target_cmd_arg_type, bool include_target_cmd, bool include_ext_lib);
Project build_project(const edk::bytes& stmt, bool include_ext_lib, std::vector<u32> offsets = {0});

Result run_extended_unit_tests();
Result verify_designer(const fs::path& path, const fs::path& libraries);

} // namespace migrate::test_detail
