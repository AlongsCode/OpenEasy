#pragma once

// MCP 服务端内部共享数据结构、辅助函数与工具处理器声明。
// 仅限 easycl/src/cli/mcp_server*.cpp 包含，不对外暴露。

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <easy_libmeta/meta_catalog.hpp>
#include <yyjson/yyjson.h>

namespace easyc::cli::mcp_detail {

struct DocDeleter {
    void operator()(yyjson_doc* d) const noexcept {
        if (d) yyjson_doc_free(d);
    }
};

struct MutDocDeleter {
    void operator()(yyjson_mut_doc* d) const noexcept {
        if (d) yyjson_mut_doc_free(d);
    }
};

using DocPtr = std::unique_ptr<yyjson_doc, DocDeleter>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, MutDocDeleter>;

struct ToolResult {
    bool is_error = false;
    std::string text;
};

struct McpSkillEntry {
    std::string name;
    std::string dir_name;
    std::string description;
    std::string source;        // "builtin" | "library"
    std::string library_stem;  // non-empty for libs/<stem>/SKILL.md
    std::filesystem::path path;
};

struct McpContext {
    std::filesystem::path self_exe;
    std::filesystem::path toolchain_root;
    std::filesystem::path libs_dir;
    std::filesystem::path ai_dir;
    easy_libmeta::LibraryMetaCatalog catalog;
    std::vector<McpSkillEntry> skills;
    bool loaded = false;

    void init(const std::string& toolchain_override);
    void ensure_loaded();
    const McpSkillEntry* find_skill_for_library(std::string_view stem) const;
    const McpSkillEntry* find_skill(std::string_view name) const;
};

// ---- 路径、字符串、文件与 JSON 辅助（实现于 mcp_server.cpp）----
std::filesystem::path path_from_utf8(std::string_view text);
std::string path_to_utf8(const std::filesystem::path& p);
std::string trim_copy(std::string_view s);
std::string lower_ascii(std::string_view s);
bool contains_ci(std::string_view haystack, std::string_view needle);
bool is_safe_leaf(std::string_view name);
bool read_file_utf8_capped(const std::filesystem::path& p, std::size_t max_bytes, std::string& out);
void add_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val);
std::string dump_doc(yyjson_mut_doc* doc);
std::string get_str_arg(yyjson_val* obj, const char* key, std::string_view fallback = {});
bool get_bool_arg(yyjson_val* obj, const char* key, bool fallback = false);
std::int64_t get_int_arg(yyjson_val* obj, const char* key, std::int64_t fallback = 0);

// ---- 离线支持库与 AI 技能工具处理（实现于 mcp_server_tools.cpp）----
ToolResult handle_list_libraries(McpContext& ctx, yyjson_val* args);
ToolResult handle_list_skills(McpContext& ctx, yyjson_val* args);
ToolResult handle_read_skill(McpContext& ctx, yyjson_val* args);
ToolResult handle_search_sdk(McpContext& ctx, yyjson_val* args);

}  // namespace easyc::cli::mcp_detail
