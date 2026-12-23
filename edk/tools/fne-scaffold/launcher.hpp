#pragma once

#include <filesystem>
#include <string>

namespace fne_scaffold {

enum class FneMachine { X86, X64 };
enum class ProjectFormat { CMake, VisualStudio, Rust };

struct GenerationResult {
    std::filesystem::path project;
    std::filesystem::path solution;
    std::string warning;
};

FneMachine ReadFneMachine(const std::filesystem::path& source);
GenerationResult GenerateProject(const std::filesystem::path& source,
                                 const std::filesystem::path& destination,
                                 ProjectFormat format,
                                 const std::filesystem::path& packageDirectory);

} // namespace fne_scaffold
