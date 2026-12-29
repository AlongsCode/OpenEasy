#pragma once

#include "backend.hpp"
#include "driver/compile.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/config/target_spec.hpp"
#include <edk/bytes.hpp>
#include <filesystem>
#include <vector>

namespace easyc::codegen {

edk::bytes LinkStatic(const EncodedProgram &g, const Libraries &libs,
                        const config::CommandLine &line,
                        const config::TargetSpec &spec,
                        const edk::bytes &icon, const edk::bytes &manifest);

edk::bytes LinkStaticArchive(const EncodedProgram &g,
                               const config::CommandLine &line,
                               const config::TargetSpec &spec);

edk::bytes LinkDynamic(const EncodedProgram &g, const config::CommandLine &line,
                         const config::TargetSpec &spec,
                         const edk::bytes &icon, const edk::bytes &manifest,
                         edk::bytes *debugPayloadOut = nullptr);

} // namespace easyc::codegen
