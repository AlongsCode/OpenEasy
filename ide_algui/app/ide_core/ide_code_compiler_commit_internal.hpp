#pragma once

#include "ide_code_compiler_internal.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core::compiler_commit_detail {

struct ExistingHandlerMeta {
    uint32_t id = 0;
    uint32_t flags = 0;
    std::unordered_map<std::string, uint32_t> arg_ids;
    std::unordered_map<std::string, uint32_t> local_ids;
};

struct PendingSub {
    eobjparse::sections::Handler handler;
    int32_t declaration_line = 0;
    std::string package_name;
    std::vector<std::pair<int32_t, std::string_view>> body_lines;
    std::unordered_set<std::string> seen_param_names;
    std::unordered_set<std::string> seen_local_names;
    bool body_started = false;
};

struct AssemblyPass1State {
    eobjparse::sections::Assembly next_asm;
    std::unordered_map<uint32_t, ExistingHandlerMeta> existing_handlers;
    std::vector<uint32_t> orig_asm_handler_order;
    std::unordered_map<std::string, size_t> sub_occurrences;
    std::vector<PendingSub> pending_subs;
    std::vector<eobjparse::sections::ExtendedAttribute> pending_attrs;
    std::vector<int32_t> pending_attr_lines;
    bool inactive_window = false;
};

// 解析程序集声明头、程序集变量、子程序声明表（含参数与局部变量）以及紧随声明的 .属性 行，
// 保留既有声明 ID 并处理子程序重命名时的按位 ID 复用。
void parse_assembly_declarations_pass1(
    const eobjparse::Project& proj,
    const eobjparse::sections::Assembly& orig_asm,
    std::string_view source_utf8,
    const SdkMetadataIndex& sdk,
    StatementPolicy policy,
    detail::ProjectSymbolIndex& sym_index,
    detail::StagedIdAllocator& id_alloc,
    AssemblyPass1State& st,
    CodeCommitResult& out_result);

} // namespace easycore_ide::core::compiler_commit_detail
