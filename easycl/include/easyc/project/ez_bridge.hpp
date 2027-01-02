#pragma once

#include <easy_lang/ez_compiler.hpp>
#include "easyc/program/source_map.hpp"
#include "easyc/project/model.hpp"

#include <filesystem>
#include <vector>

namespace easyc::project {

// Returns true when `path` is a directory containing `*.eproj`, or a regular `*.eproj` file.
[[nodiscard]] bool IsEzProjectInput(const std::filesystem::path& path);

// Converts easy_lang::SourceMap + declaration locations into easyc::program::SourceMap.
[[nodiscard]] program::SourceMap ConvertEasyLangSourceMap(
    const easy_lang::EzCompileLoadResult& loaded);

struct LoadedEzProject {
    Project project;
    program::SourceMap sourceMap;
    std::filesystem::path rootDir;
    std::filesystem::path manifestPath;
    std::size_t sourceFileCount = 0;
    std::vector<easy_lang::EzDiagnostic> diagnostics;

    void BindSourceMap() noexcept { project.sourceMap = &sourceMap; }
};

struct EzLoadOptions {
    std::string supportLibraryDir;
    std::string modulePassword;
    std::vector<std::pair<std::string, std::string>> modulePasswords;
};

// Loads an Easy .ez directory or *.eproj manifest into a compilable easyc::project::Project
// with `out.project.sourceMap` bound to `out.sourceMap`.
[[nodiscard]] bool LoadEzProject(const std::filesystem::path& dirOrManifest,
                                 LoadedEzProject& out,
                                 const EzLoadOptions& options = {});

}  // namespace easyc::project
