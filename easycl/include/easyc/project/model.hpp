#pragma once

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "easyc/project/package_functions.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"

namespace easyc::project {

// Editable source semantics. Module merging and lowering use private working copies.
struct Project {
    eobjparse::sections::SystemInfo system;
    eobjparse::sections::UserInfo user;
    program::ProgramModel program;
    eobjparse::sections::ProgramResource resource;
    eobjparse::sections::ModuleRecords modules;
    eobjparse::sections::LostProgram names;
    eobjparse::sections::InitialModules initialModules;
    eobjparse::sections::CompileConditions conditions;
    eobjparse::sections::ExtendedAttributes extendedAttributes;
    eobjparse::sections::PackageInfo packages;
    eobjparse::sections::AuxInfo3 moduleProtection; // AuxInfo3 module password & hint.
    edk::bytes sourceEventNames; // AuxInfo1 event-name bindings.
    const program::SourceMap* sourceMap = nullptr;
};

[[nodiscard]] std::expected<Project, Diagnostic> ReadProject(const eobjparse::archive::Archive& archive);

} // namespace easyc::project
