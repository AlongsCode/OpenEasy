#pragma once

// 条件编译过滤（直接使用 eobjparse::sections::CompileConditions，不维护第二套结构与解析器）。

#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/package_info.hpp"
#include "eobjparse/sections/resource.hpp"

namespace easyc::program { struct ProgramModel; struct SourceIndex; struct SourceMap; }
namespace easyc::config { struct CommandLine; }
namespace eobjparse::sections { struct ModuleRecords; struct SystemInfo; }

namespace easyc::project {

[[nodiscard]] eobjparse::sections::MacroTarget TargetMacros(
    const config::CommandLine& line, const eobjparse::sections::SystemInfo* system);

std::expected<void, std::string> FilterConditionalMethods(program::ProgramModel& model,
                              eobjparse::sections::ProgramResource& resource,
                              eobjparse::sections::PackageInfo& packages,
                              eobjparse::sections::LostProgram& saved,
                              const eobjparse::sections::CompileConditions& conditions,
                              eobjparse::sections::ExtendedAttributes* attributes = nullptr,
                              eobjparse::text::Charset charset = eobjparse::text::Charset::Utf8,
                              bool universal = false, program::SourceIndex* sources = nullptr,
                              const eobjparse::sections::ModuleRecords* moduleRecords = nullptr,
                              const program::SourceMap* sourceMap = nullptr);

}  // namespace easyc::project
