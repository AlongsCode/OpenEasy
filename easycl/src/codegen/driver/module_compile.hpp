#pragma once

#include "eobjparse/archive/format.hpp"
#include "easyc/program/model.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "easyc/project/module_merge.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "easyc/project/package_functions.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/util/text.hpp"
#include <edk/bytes.hpp>
#include <filesystem>
#include <span>
#include <vector>

namespace easyc::codegen {

// Compute per-module "continue public" flags for nested .ec imports during EC module publication.
[[nodiscard]] std::vector<bool> ModuleContinuePublicFlags(const eobjparse::sections::ModuleRecords& records);

// Apply EC publication visibility rules (clearing export bits on non-continued nested modules
// and hiding non-public imported class names) to a merged module project.
void ApplyModulePublishVisibility(project::MergedProject& merged,
                                  const eobjparse::sections::ModuleRecords& records);

// Build final .ec module archive bytes (plaintext or WTLE v2.1 password-protected).
[[nodiscard]] edk::bytes BuildModuleArchiveBytes(
    const eobjparse::archive::Archive& sourceArchive,
    const program::ProgramModel& model,
    const eobjparse::sections::ProgramResource& resource,
    const eobjparse::sections::InitialModules& initial,
    const eobjparse::sections::PackageInfo& packages,
    const eobjparse::sections::AuxInfo3& protection,
    text::Charset charset,
    bool hasReferences,
    bool forceModuleTarget = false,
    const eobjparse::sections::ExtendedAttributes* attributes = nullptr);

// Build companion .ec interface module for an E-Package (.epk):
// keeps public ordinary subprograms with empty bodies, writes 0x0D PackageInfo1
// and assembly remark "_-@M<EPK_<packageName>>" matching original e.exe.
[[nodiscard]] edk::bytes BuildPackageCompanionEcBytes(
    const eobjparse::archive::Archive& sourceArchive,
    const program::ProgramModel& sourceModel,
    const eobjparse::sections::ProgramResource& sourceResource,
    std::string_view packageName,
    const eobjparse::sections::AuxInfo3& protection,
    text::Charset charset,
    const eobjparse::sections::ExtendedAttributes* attributes = nullptr);

// Atomically publish a new output file without overwriting an existing destination.
void WriteNewBinaryFile(const std::filesystem::path& target, std::span<const u8> bytes);

}  // namespace easyc::codegen
