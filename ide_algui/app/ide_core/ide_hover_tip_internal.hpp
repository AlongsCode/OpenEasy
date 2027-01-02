#pragma once

#include "ide_completion.hpp"
#include "ide_completion_internal.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core::hover_tip_detail {

struct BasicTypeDoc {
    const char* name;
    const char* english;
    const char* size_hint;
    const char* desc;
};

struct FlowKeywordDoc {
    const char* name;
    const char* english;
    const char* tag;
    const char* sig;
    const char* desc;
};

// ---- 符号上下文提取、表头指南与格式化辅助（定义于 ide_hover_tip_context.cpp） ----

bool extract_hover_expr_utf8(std::string_view line,
                             size_t hover_byte,
                             std::string& out_expr,
                             bool& out_followed_by_paren);

const char* lookup_table_header_guide(std::string_view raw_heading, std::string& out_title);
const BasicTypeDoc* find_basic_type_doc(std::string_view name) noexcept;
const FlowKeywordDoc* find_flow_keyword_doc(std::string_view name) noexcept;

std::string format_sig_params_compact(const SignatureHelpResult& sig);
std::string format_param_docs_summary(const std::vector<SignatureParam>& params);
std::string append_array_suffix(std::string type_name, std::string_view array_spec);
std::string join_meta(std::string_view a, std::string_view b);

// ---- 可调用命令 / 子程序 / SDK 与易模块文档格式化（定义于 ide_hover_tip_callable.cpp） ----

bool build_callable_hover_tip(
    const CompletionRequest& creq,
    const LiveSymbolIndex& live,
    std::string_view expr,
    bool is_sub_ptr,
    HoverTipResult& out,
    const std::string& decl_attr_name = {},
    const std::string& decl_attr_value = {},
    const std::vector<std::string>& param_attr_names = {},
    const std::vector<std::string>& param_attr_values = {},
    const std::vector<std::pair<std::string, std::string>>& sub_attrs = {},
    const std::vector<std::vector<std::pair<std::string, std::string>>>& param_attrs = {});

// ---- 类型 / 常量 / 变量 / 点成员链悬停提示生成（定义于 ide_hover_tip_symbols.cpp） ----

bool build_type_hover_tip(const CompletionRequest& creq,
                          const LiveSymbolIndex& live,
                          std::string_view type_name,
                          HoverTipResult& out);

bool build_constant_hover_tip(const CompletionRequest& creq,
                              const LiveSymbolIndex& live,
                              std::string_view name_no_hash,
                              HoverTipResult& out);

bool build_simple_var_hover_tip(const CompletionRequest& creq,
                                const LiveSymbolIndex& live,
                                std::string_view name,
                                HoverTipResult& out);

bool build_member_hover_tip(const CompletionRequest& creq,
                            const LiveSymbolIndex& live,
                            std::string_view full_expr,
                            std::string_view recv_expr,
                            std::string_view member_name,
                            bool followed_by_paren,
                            HoverTipResult& out);

} // namespace easycore_ide::core::hover_tip_detail
