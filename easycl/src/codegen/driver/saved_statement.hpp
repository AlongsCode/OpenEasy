#pragma once
#include <edk/abi.hpp>

#include "easyc/program/model.hpp"
#include "easyc/project/target_availability.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/util/text.hpp"
#include <string_view>
#include <map>
#include <set>
#include <vector>
#include "eobjparse/universal_controls.hpp"

namespace easyc::codegen {
struct ImportedDeclarationVisibility {
    std::map<u32, std::string> globals;
    std::set<u32> publicGlobals;
    std::map<u32, std::string> dllCommands;
    std::set<u32> publicDllCommands;
    std::map<u32, std::string> constants;
    std::set<u32> publicConstants;
    std::set<u32> forms;
    // Extra module qualifier aliases (module name + recorded/resolved filename stems),
    // kept out of importedHandlerModules so diagnostic/warning output stays clean.
    std::map<std::string, std::vector<std::string>> moduleAliases;
    std::map<u32, std::vector<std::string>> handlerAliases;
    std::map<u32, std::vector<std::string>> dllCommandAliases;
    std::map<u32, std::vector<std::string>> constantAliases;
};

edk::bytes CompileSavedStatement(const program::ProgramModel &program, const program::Handler &handler,
    const eobjparse::sections::ProgramResource &resources, const std::vector<const edk::abi::lib_info *> &libraries,
    std::string_view source, text::Charset charset, u8 originalTag, u16 flags,
    const std::map<u32, std::string>& importedHandlers = {}, project::TargetAvailability target = {},
    const std::vector<eobjparse::universal::Control>& controls = {},
    const std::set<u32>* importedPublicHandlers = nullptr,
    const ImportedDeclarationVisibility* importedDecls = nullptr);
}

