#pragma once

#include "ide_core/ide_project_store.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

struct ModuleCatalogEntry {
    std::string              path;          // 规范化 UTF-8 绝对路径
    std::string              file_name;     // 文件名（如 精易模块[v11.1.5].ec）
    std::string              display_name;  // 模块名（解析失败或加密时回退文件名去后缀）
    std::string              version;
    std::string              author;
    std::string              description;
    bool                     encrypted = false;
    bool                     unlocked = false;
    bool                     is_legacy = false;
    bool                     suspected_decompiled = false;
    uint64_t                 file_size = 0;
    int64_t                  mtime_ns = 0;
    std::vector<std::string> public_symbols; // 公开子程序 / 类 / 常量 / 类型 / DLL 命令名
};

struct ModuleSearchHit {
    size_t      entry_index = 0;
    int         score = 0;
    std::string matched_symbol; // 命中公开命令/符号时返回该符号名；直接命中模块名时为空
};

struct ModuleAutoMatchResult {
    std::string matched_path;
    std::string matched_file_name;
    std::string reason;
};

// 从持久化密码表与可选会话文档中解析模块密码（按完整路径与纯文件名均做归一化查找）
std::string lookup_saved_module_password(
    const std::unordered_map<std::string, std::string>& saved_passwords,
    std::string_view ec_path_utf8,
    std::string_view mod_name_utf8 = {});

// 扫描指定目录列表中的 .ec 模块并建立带 (path, size, mtime) 缓存的目录与公开符号索引
std::vector<ModuleCatalogEntry> scan_local_ec_modules(
    const std::vector<std::string>& search_dirs,
    const std::unordered_map<std::string, std::string>& saved_passwords = {},
    bool index_symbols = true);

// 清除进程内模块目录缓存（刷新或更新密码后调用）
void invalidate_local_ec_module_cache();

// 按模块名、文件名、拼音以及未引用模块内部的公开命令/类/常量名联合搜索
std::vector<ModuleSearchHit> search_module_catalog(
    const std::vector<ModuleCatalogEntry>& entries,
    std::string_view query_utf8);

// 剥离版本修饰（如 `[v11.1.5]`、`_v1.2`、`-2.0`、`V9.1`、`.ec`），生成版本无关的归一化模块基名
std::string normalize_module_stem_for_match(std::string_view name_or_path_utf8);

// 从模块名或路径中提取数值版本号元组（如 `精易模块[v11.1.5].ec` -> {11, 1, 5}）
std::vector<uint32_t> extract_module_version_tuple(std::string_view name_or_path_utf8);

// 针对缺失的旧版/移位模块，在候选本地模块中智能匹配同系列最高版本
std::optional<ModuleAutoMatchResult> find_best_module_replacement(
    std::string_view missing_name_utf8,
    std::string_view missing_path_utf8,
    const std::vector<ModuleCatalogEntry>& candidates);

} // namespace easycore_ide::core
