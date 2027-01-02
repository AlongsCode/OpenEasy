#pragma once

#include "easyc/config/target_spec.hpp"
#include <ostream>

namespace easyc::codegen::llvm_ir::detail {

void emitBoundaryEncodingHelpers(std::ostream &out, const config::TargetSpec &target);
void emitDllReadableCStrHelper(std::ostream &out, const config::TargetSpec &target);

} // namespace easyc::codegen::llvm_ir::detail
