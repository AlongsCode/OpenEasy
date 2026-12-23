#pragma once

#include "backend.hpp"
#include <edk/bytes.hpp>

namespace easyc::codegen {

// Extracts the runtime-relocated source debug map (E9DL) from a compiled
// x86 LLVM COFF object's CodeView .debug$S section and the linked PE's .edbg section.
edk::bytes BuildLlvmDebugPayload(const edk::bytes &objectBytes,
                                   const edk::bytes &peBytes,
                                   const EncodedProgram &program);

} // namespace easyc::codegen
