#pragma once

#include "eobjparse/archive/format.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/project/model.hpp"
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace easyc::project { struct MergedProject; }
namespace easyc::codegen {
class CompilationError : public std::runtime_error {
public:
    explicit CompilationError(std::vector<std::string> messages)
        : std::runtime_error(messages.empty() ? "compilation failed" : messages.front()),
          diagnostics(std::move(messages)) {}
    std::vector<std::string> diagnostics;
};

void Compile(const project::Project& project, const config::CommandLine& line,
             const std::string& password = {},
             const eobjparse::archive::Archive* sourceArchive = nullptr);

std::filesystem::path SupportLibraryDirectory(const config::CommandLine& line);
void PreparePendingForAnalysis(program::ProgramModel& model, const eobjparse::sections::ProgramResource& resource,
                               eobjparse::text::Charset charset, const config::CommandLine& line,
                               const project::MergedProject* merged, const eobjparse::sections::SystemInfo* system,
                               program::SourceIndex* sources = nullptr,
                               const program::SourceMap* sourceMap = nullptr);

} // namespace easyc::codegen
