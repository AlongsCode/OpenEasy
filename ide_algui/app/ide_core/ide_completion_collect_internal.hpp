#pragma once

#include "ide_completion_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core::completion_collect {

bool is_caret_in_string_or_comment(std::string_view before) noexcept;

std::string format_var_detail(std::string_view type_name,
                              std::string_view array_spec,
                              std::string_view remark);
std::string format_live_sub_sig(const LiveSubDecl& s);
std::string format_handler_sig(const eobjparse::sections::Handler& h,
                               const eobjparse::Project* proj,
                               const SdkMetadataIndex* sdk);
std::string format_sdk_cmd_detail(const SdkCommandMeta& cmd);

void push_unique_candidate(std::vector<CompletionCandidate>& out,
                           std::unordered_set<std::string>& seen,
                           CompletionCandidate item);

void finalize_candidates(std::vector<CompletionCandidate>& items,
                         size_t max_items,
                         bool preserve_order_on_tie = false);

void suppress_noop_exact_match(std::vector<CompletionCandidate>& items,
                               std::string_view query,
                               std::string_view strip_prefix,
                               bool manual_trigger);

// 核心支持库（slot 0）17 条内置运算符命令 -> 规范符号映射
const char* lookup_krnln_operator_symbol(uint16_t lib_slot,
                                         uint32_t cmd_id,
                                         std::string_view name) noexcept;

// 分类补全收集器（类型/基类、#常量/#枚举、扩展属性/条件宏、&子程序地址）
void collect_type_completions(const CompletionRequest& req,
                              const LiveSymbolIndex& live,
                              std::string_view query,
                              bool explicit_pinyin,
                              CompletionResult& res);

void collect_constant_completions(const CompletionRequest& req,
                                  const LiveSymbolIndex& live,
                                  std::string_view raw_after_hash,
                                  bool explicit_pinyin,
                                  CompletionResult& res);

void collect_attr_completions(const CompletionRequest& req,
                              std::string_view before,
                              size_t caret,
                              bool macro_flow,
                              CompletionResult& res);

void collect_sub_address_completions(const CompletionRequest& req,
                                     const LiveSymbolIndex& live,
                                     size_t chain_start,
                                     std::string_view chain,
                                     CompletionResult& res);

// 语句常规符号与可调用项收集器
struct CallableSourceBucket {
    std::string first_source;
    bool        ambiguous = false;
};

struct StatementCompletionContext {
    const CompletionRequest&                              req;
    const LiveSymbolIndex&                                live;
    std::string_view                                      raw_q;
    bool                                                  explicit_py = false;
    bool                                                  windows_on = true;
    CompletionResult&                                     res;
    std::unordered_set<std::string>                       seen;
    std::unordered_map<std::string, CallableSourceBucket> callable_sources;
    std::unordered_set<std::string_view>                  emitted_keywords;

    void try_add(std::string name, std::string eng, std::string detail, std::string ret_type,
                 std::string kind_tag, CompletionKind kind, bool callable, int32_t bonus,
                 std::string insert_override = {}, std::string label_override = {});

    bool is_current_assembly_name(std::string_view asm_name) const;
    bool is_algui_internal_cmd(const SdkCommandMeta& cmd) const;
    bool is_global_sdk_cmd_eligible(const SdkCommandMeta& cmd) const;
    void record_callable_source(std::string_view bare_name, std::string_view source_id);
    bool is_callable_ambiguous(std::string_view bare_name) const;
    bool live_sub_visible(const LiveSubDecl& s) const;
    std::string_view live_sub_owner_name(const LiveSubDecl& s) const;
    std::string saved_handler_owner_name(const eobjparse::sections::Handler& h,
                                         const eobjparse::sections::Assembly* owner) const;
    static std::string_view mod_display_name(const eobjparse::sections::ModuleRecord& mod);
    std::string canonical_mod_source(const eobjparse::sections::ModuleRecord* mod,
                                     std::string_view fallback_name) const;
};

void collect_qualified_call_completions(StatementCompletionContext& ctx, std::string_view qualifier);
void index_callable_ambiguity_sources(StatementCompletionContext& ctx);
void collect_local_and_scope_vars(StatementCompletionContext& ctx);
void collect_live_project_symbols(StatementCompletionContext& ctx);
void collect_saved_project_symbols(StatementCompletionContext& ctx);
void collect_keyword_completions(StatementCompletionContext& ctx);
void collect_module_callable_completions(StatementCompletionContext& ctx);
void collect_sdk_and_window_method_completions(StatementCompletionContext& ctx);

} // namespace easycore_ide::core::completion_collect
