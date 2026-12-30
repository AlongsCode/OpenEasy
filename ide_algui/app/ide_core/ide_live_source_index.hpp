#pragma once

#include "ide_code_compiler.hpp"
#include "eobjparse/project.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

struct LiveVarDecl {
    std::string name;
    std::string type_name;
    std::string flags;
    std::string array_spec;
    std::string remark;
    std::vector<std::pair<std::string, std::string>> attrs;
};

struct LiveConstDecl {
    std::string name;
    std::string value;
    std::string remark;
    uint8_t     res_kind = 0; // 0=常量, 1=图片资源, 2=声音资源
    bool        is_public = false;
};

struct LiveSubDecl {
    std::string              name;
    std::string              return_type;
    std::string              flags;
    std::string              remark;
    std::vector<std::pair<std::string, std::string>> attrs; // 子程序 .属性 列表
    std::string              owner_class; // 非空表示属于某类模块
    std::string              owner_assembly;
    int32_t                  start_line = -1;
    int32_t                  start_editor_row = -1;
    bool                     enabled = true;
    bool                     is_public = false;
    bool                     owner_is_window = false;
    bool                     in_active_assembly = false;
    std::vector<LiveVarDecl> params;
    std::vector<LiveVarDecl> locals;

    bool is_ordinary() const noexcept { return owner_class.empty() && !owner_is_window; }
};

struct LiveDllDecl {
    std::string              name;
    std::string              return_type;
    std::string              library;
    std::string              api;
    std::string              remark;
    std::vector<LiveVarDecl> params;
    bool                     enabled = true;
    std::vector<std::pair<std::string,std::string>> attrs;
};

struct LiveStructDecl {
    std::string              name;
    std::string              remark;
    std::vector<LiveVarDecl> members;
};

struct LiveClassDecl {
    std::string              name;
    std::string              base_class;
    std::string              remark;
    std::vector<LiveSubDecl> methods;
};

struct LiveSymbolIndex {
    bool                        has_active_asm = false;
    bool                        has_active_sub = false;
    bool                        active_is_class = false;
    std::string                 active_asm_name;
    std::vector<std::string>    assembly_names;
    std::vector<LiveVarDecl>    active_locals;
    std::vector<LiveVarDecl>    active_params;
    std::vector<LiveVarDecl>    active_asm_vars;
    std::vector<LiveVarDecl>    globals;
    std::vector<LiveConstDecl>  constants;
    std::vector<LiveSubDecl>    subs;      // 非类模块的普通/窗口子程序（含活动页与扩展页）
    std::vector<LiveDllDecl>    dll_cmds;
    std::vector<LiveStructDecl> structs;
    std::vector<LiveClassDecl>  classes;
};

struct LiveSourceParseOptions {
    const eobjparse::Project*            project = nullptr;
    const eobjparse::sections::Assembly* assembly = nullptr;
    const eobjparse::sections::Handler*  handler = nullptr;
    std::string_view                     live_active_sub;
    bool                                 respect_compile_conditions = true;
    bool                                 include_unnamed_subs = false;
};

std::string normalize_live_array_spec(std::string_view raw);

void parse_source_into_live(std::string_view src,
                            bool is_active,
                            const LiveSourceParseOptions& opts,
                            LiveSymbolIndex& idx);

LiveSymbolIndex build_live_index(std::string_view live_active_source,
                                 const std::vector<std::string_view>& live_extra_sources,
                                 const LiveSourceParseOptions& opts);

} // namespace easycore_ide::core
