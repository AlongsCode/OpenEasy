#pragma once

// AI/CLI 易语言源码导出、工程大纲与全文检索接口：
// 支持把二进制 .e / .ec / .e8 渲染为标准可读易语言源码文本或结构化 UTF-8 JSON，
// 并按需懒加载支持库元数据（仅加载源码实际用到的支持库，不碰未用库）。

#include <filesystem>
#include <string>

#include "easyc/config/command_line.hpp"
#include "easyc/program/model.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"

namespace easyc::cli {

struct ExportProjectView {
    std::string sourcePath;
    std::string projectFormat = "e";  // "easy"（Easy 文本工程 *.eproj / 目录）或 "e"（传统二进制工程）
    text::Charset charset = text::Charset::Gbk;
    const eobjparse::sections::SystemInfo* systemInfo = nullptr;
    const eobjparse::sections::UserInfo* userInfo = nullptr;
    const program::ProgramModel* model = nullptr;
    const eobjparse::sections::ProgramResource* resource = nullptr;
    const eobjparse::sections::LostProgram* savedNames = nullptr;
    const eobjparse::sections::ModuleRecords* modules = nullptr;
};

int RunOutlineCommand(const config::CommandLine& line, const ExportProjectView& view);
int RunSourceCommand(const config::CommandLine& line, const ExportProjectView& view);
int RunSearchCommand(const config::CommandLine& line, const ExportProjectView& view);
bool ExportProjectToEzDirectory(const eobjparse::Project& project,
                                const ExportProjectView& view,
                                const std::filesystem::path& outDir,
                                const std::string& toolchainOverride = {},
                                std::string* error = nullptr);

}  // namespace easyc::cli
