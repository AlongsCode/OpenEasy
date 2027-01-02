#pragma once

#include "llvm/records.hpp"
#include <ostream>
#include <string>

namespace easyc::codegen::llvm_ir::detail {

void addAndroidType(EncodedProgram &p, RecordEmitter &records, u32 type, const std::string &where);
void addAndroidExport(EncodedProgram &p, RecordEmitter &records, const program::Handler &method,
                      const std::string &symbol);
void emitAndroidRelease(std::ostream &out, const EncodedProgram &p, const RecordEmitter &records);

} // namespace easyc::codegen::llvm_ir::detail
