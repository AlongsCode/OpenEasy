#pragma once

#include "ide_app.hpp"
#include "dialogs_debug.h"

#include <string>

namespace easycore_ide::dialogs_debug_detail {

std::string build_decompiled_module_trust_body(const std::string& ec_path,
                                               const core::EcModuleSummary& sum,
                                               const char* continue_tail_utf8);

} // namespace easycore_ide::dialogs_debug_detail
