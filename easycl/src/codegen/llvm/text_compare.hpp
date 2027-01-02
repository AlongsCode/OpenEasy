#pragma once

#include "easyc/config/target_spec.hpp"
#include <ostream>

namespace easyc::codegen::llvm_ir::detail {

// Text operators use strcmp's unsigned byte order, including for non-UTF-8
// buffers. Only the sign of the result is consumed by ScalarMethod.
void emitTextCompare(std::ostream &out, const config::TargetSpec &target);

} // namespace easyc::codegen::llvm_ir::detail
