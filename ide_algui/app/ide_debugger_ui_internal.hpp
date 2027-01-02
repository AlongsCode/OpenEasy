#pragma once

#include "debug/debug_subsystem.hpp"
#include "ide_app.hpp"

#include <cstdint>

namespace easycore_ide {

core::DebugStartOptions prepare_source_debug(IdeApp& app);
uint32_t check_debug_binding(IdeApp& app, uint32_t handler, uint32_t offset);
void check_initial_breakpoints(IdeApp& app, const core::DebugStartOptions& opts);
void sync_thread_selector(IdeApp& app);
void clear_debug_stack(IdeApp& app);
void locate_view_frame(IdeApp& app);
const core::DebugVariableSnapshot* debug_row(const IdeApp& app, int32_t row);
void sync_variable_actions(IdeApp& app);

} // namespace easycore_ide
