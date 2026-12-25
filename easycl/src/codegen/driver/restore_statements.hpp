#pragma once
#include <edk/abi.hpp>
#include <map>
#include <set>
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/project/target_availability.hpp"
#include "eobjparse/sections/resource.hpp"

#include "driver/saved_statement.hpp"

namespace easyc::codegen {
void RestoreSavedStatements(program::ProgramModel& model, const eobjparse::sections::ProgramResource& resources,
                            const std::vector<const edk::abi::lib_info *>& libraries, eobjparse::text::Charset charset,
                            const std::map<u32, std::string>& importedHandlers = {}, project::TargetAvailability target = {},
                            program::SourceIndex* sources = nullptr,
                            const program::SourceMap* sourceMap = nullptr,
                            const std::set<u32>* importedPublicHandlers = nullptr,
                            const ImportedDeclarationVisibility* importedDecls = nullptr);
}

