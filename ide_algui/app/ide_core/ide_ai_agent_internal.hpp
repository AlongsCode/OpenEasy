#pragma once

#include "ide_core/ide_ai_agent.hpp"

#include <yyjson.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core::ai_detail {

using DocPtr    = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;

struct SubprogramBlock {
    std::string name;
    std::string text;
    int32_t     start_line = 1;
};

// ---- 通用字符串 / JSON / 路径 / 工程索引辅助（定义于 ide_ai_agent_tools.cpp） ----

std::string trim_copy(std::string_view sv);
std::string lower_ascii(std::string_view sv);
bool contains_ci(std::string_view haystack, std::string_view needle);
bool is_safe_leaf_utf8(std::string_view name) noexcept;

void add_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val);
std::string dump_mut_doc(yyjson_mut_doc* doc);
std::string make_error_json(std::string_view msg);

std::string get_arg_str(yyjson_val* args, const char* key, std::string_view fallback = {});
bool has_arg(yyjson_val* args, const char* key);
std::optional<int64_t> get_arg_int(yyjson_val* args, const char* key);
std::optional<bool> get_arg_bool(yyjson_val* args, const char* key);

void run_in_host(const AiHostHooks& hooks, std::function<void()> fn);
const char* compile_target_name(eobjparse::sections::CompileTarget t) noexcept;

bool resolve_form_index(const eobjparse::Project& proj, yyjson_val* args, size_t& out_idx,
                        bool allow_default_zero, std::string& out_err);
bool resolve_assembly_index(const eobjparse::Project& proj, yyjson_val* args, size_t& out_idx,
                            std::string& out_err);
size_t find_form_matching_asm_name(const eobjparse::Project& proj, std::string_view want);

void split_assembly_blocks(std::string_view source,
                           std::string& out_header,
                           std::vector<SubprogramBlock>& out_blocks);
std::string strip_version_header(std::string_view src);
std::string number_source_lines(std::string_view text, int32_t first_line = 1);
void append_commit_diagnostics_json(yyjson_mut_doc* doc,
                                    yyjson_mut_val* arr,
                                    const std::vector<CodeCompileDiagnostic>& diags,
                                    int32_t only_kind = -1);

std::filesystem::path resolve_ai_project_dir(const std::string& project_path_utf8);
std::string normalize_rel_project_path(std::string_view raw);
std::string extract_declared_assembly_name(std::string_view src);
bool is_safe_ai_text_asset_rel_path(std::string_view rel);

// ---- 易模块与工作区辅助（定义于 ide_ai_agent_tools_workspace.cpp） ----

size_t find_referenced_module_index_for_ai(const eobjparse::Project& raw, std::string_view spec);
bool add_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                       const std::string& spec, const std::string& password,
                       std::string& out_name, std::string& out_path,
                       bool& out_already_ref, std::string& out_err);
bool remove_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                          const std::string& spec, std::string& out_name, std::string& out_err);

// ---- 知识库 / 上下文预算 / Token 估算辅助（定义于 ide_ai_agent_context.cpp） ----

bool read_file_utf8_capped(const std::filesystem::path& p, size_t max_bytes, std::string& out);
bool is_library_enabled_in_doc(const IdeProjectDoc& doc, std::string_view lib_stem);
const AiSkillEntry* find_skill_for_library(const AiWorkspaceKnowledge& kb, std::string_view lib_stem);
void accumulate_token_usage(AiTokenUsage& dst, const AiTokenUsage& step) noexcept;
std::string build_dynamic_project_context(const IdeProjectDoc& doc, size_t external_tool_count);
int64_t estimate_request_tokens(std::string_view sys_prompt,
                                const std::vector<AiChatMessage>& msgs,
                                const std::vector<AiToolDefinition>& tools) noexcept;

// ---- 只读检视与检索工具处理器（定义于 ide_ai_agent_tools_inspect.cpp） ----

AiToolExecutionResult tool_get_project_overview(IdeProjectDoc& doc, const SdkMetadataIndex& sdk);
AiToolExecutionResult tool_read_assembly(IdeProjectDoc& doc, const SdkMetadataIndex& sdk, yyjson_val* args);
AiToolExecutionResult tool_read_form_ui(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                        const AiHostHooks& hooks, yyjson_val* args);
AiToolExecutionResult tool_search_sdk(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                      const AiWorkspaceKnowledge& kb, yyjson_val* args);
AiToolExecutionResult tool_list_skills(const AiWorkspaceKnowledge& kb,
                                       const IdeProjectDoc& doc, yyjson_val* args);
AiToolExecutionResult tool_read_skill(const AiWorkspaceKnowledge& kb, yyjson_val* args);
AiToolExecutionResult tool_capture_designer_preview(IdeProjectDoc& doc, const AiHostHooks& hooks,
                                                    yyjson_val* args);

// ---- 工作区、支持库、模块、校验与文件读取处理器（定义于 ide_ai_agent_tools_workspace.cpp） ----

AiToolExecutionResult tool_ensure_support_library(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                                  const AiWorkspaceKnowledge& kb,
                                                  const AiHostHooks& hooks, yyjson_val* args);
AiToolExecutionResult tool_check_project(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks, yyjson_val* args);
AiToolExecutionResult tool_manage_module(IdeProjectDoc& doc, const AiHostHooks& hooks, yyjson_val* args);
AiToolExecutionResult tool_list_project_files(const IdeProjectDoc& doc);
AiToolExecutionResult tool_read_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks, yyjson_val* args);

// ---- 界面与窗体写操作工具处理器（定义于 ide_ai_agent_edits.cpp） ----

bool apply_universal_ui_internal(IdeProjectDoc& doc,
                                 size_t form_idx,
                                 const SdkMetadataIndex& sdk,
                                 const AiHostHooks& hooks,
                                 const std::string& layout_json,
                                 const std::string* style_css,
                                 const char* desc,
                                 std::string& out_err);

bool validate_universal_layout_json(std::string_view json_text,
                                    const eobjparse::Project& proj,
                                    const std::string& owner_form_name,
                                    std::string& out_err);

AiToolExecutionResult tool_create_page_or_form(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args);
AiToolExecutionResult tool_create_assembly(IdeProjectDoc& doc, const AiHostHooks& hooks, yyjson_val* args);
AiToolExecutionResult tool_update_universal_ui(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args);
AiToolExecutionResult tool_edit_win32_units(IdeProjectDoc& doc,
                                            const SdkMetadataIndex& sdk,
                                            const AiHostHooks& hooks,
                                            yyjson_val* args);

// ---- 代码、声明、事件与文本文件写操作处理器（定义于 ide_ai_agent_edits_code.cpp） ----

AiToolExecutionResult tool_edit_assembly(IdeProjectDoc& doc,
                                         const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args);
AiToolExecutionResult tool_edit_declarations(IdeProjectDoc& doc,
                                             const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks,
                                             yyjson_val* args);
AiToolExecutionResult tool_bind_event(IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiHostHooks& hooks,
                                      yyjson_val* args);
AiToolExecutionResult tool_write_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                              const AiHostHooks& hooks, yyjson_val* args);

} // namespace easycore_ide::core::ai_detail
