#pragma once

#include "ide_core/ide_git_service.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core::git_service_detail {

std::string trim_copy(std::string_view sv);

bool run_git_lines(const std::string& cwd,
                   std::vector<std::string> args,
                   std::vector<std::string>& out_lines,
                   int32_t& out_exit_code,
                   const GitAuthCredential& cred = {},
                   const std::function<void(const std::string&)>& on_line = {});

// 原始字节采集 stdout（用于 `git show <ref>:<path>`，避免按行回调丢失尾空行或混入 stderr）
bool run_git_raw_stdout(const std::string& cwd,
                        std::vector<std::string> args,
                        std::string& out_stdout,
                        std::string& out_stderr,
                        int32_t& out_exit_code);

bool is_safe_repo_rel_path(const std::string& repo_root,
                           const std::string& rel_path,
                           std::filesystem::path& out_abs);

GitOpResult make_simple_git_result(bool launched,
                                   int32_t code,
                                   const std::vector<std::string>& lines,
                                   std::string_view ok_msg,
                                   std::string_view fail_prefix);

} // namespace easycore_ide::core::git_service_detail
