#pragma once

#include "ide_build_service.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core::build_service_detail {

// 通用字符串/令牌/路径与构建动作上下文辅助（实现于 ide_build_service_toolchain.cpp）
std::string make_unique_token();
std::string trim_ascii_ws(std::string_view sv);
std::string trim_ascii_copy(std::string_view sv);
std::string ascii_lower_copy(std::string_view sv);
std::string default_output_extension(eobjparse::sections::CompileTarget target);
std::string sanitize_output_stem(std::string_view raw);
BuildActionContext make_build_action_context(const IdeProjectDoc& doc,
                                             const std::filesystem::path& target_path,
                                             const std::filesystem::path& companion_ec_path,
                                             BuildMode mode,
                                             BuildArch arch,
                                             bool want_linux_x64);

// 诊断位置解析辅助（实现于 ide_build_service_diag.cpp）
void resolve_diagnostic_location(const IdeProjectDoc& doc,
                                 uint32_t handler_id,
                                 uint32_t stmt_offset,
                                 bool is_declaration_level,
                                 BuildDiagnostic& d);
void parse_diagnostic_line(const std::string& line,
                           const IdeProjectDoc& doc,
                           std::vector<BuildDiagnostic>& out,
                           std::string& out_clean_line);

// Android 设备选择与移动原生构建路径（实现于 ide_build_service_android.cpp）
bool choose_android_device(const std::string& packager,
                           const std::string& stop_file,
                           std::string& serial,
                           BuildResult& result);
BuildResult build_mobile_native_project(const IdeProjectDoc& doc,
                                        const BuildRequest& req,
                                        const std::function<void(const std::string&)>& emit);

} // namespace easycore_ide::core::build_service_detail
