#pragma once
#include "easyc/types.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "easyc/project/module_merge.hpp"

namespace easyc::codegen {
struct Libraries;
std::vector<u32>
PrepareModuleProjection(project::MergedProject &merged, const eobjparse::sections::ProgramResource &host,
                        eobjparse::sections::InitialModules &initial, eobjparse::sections::LostProgram &names,
                        text::Charset charset, const Libraries &libraries,
                        const std::vector<bool> *continuePublic = nullptr);
}  // namespace easyc::codegen
