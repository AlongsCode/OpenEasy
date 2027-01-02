#pragma once

#include "ide_app.hpp"

#include <string>

namespace easycore_ide {

void reload_open_resources_tab(IdeApp& app);
void reload_open_constants_tab(IdeApp& app);

namespace project_io_detail {

// Defined in ide_project_diag_map.cpp
void log_build_line(IdeApp& app, const std::string& line);
void finish_project_build(IdeApp& app, core::BuildResult& res);

// Defined in ide_project_migrate.cpp
void reveal_output_pane(IdeApp& app);

} // namespace project_io_detail

} // namespace easycore_ide
