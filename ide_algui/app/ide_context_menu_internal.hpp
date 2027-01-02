#pragma once

#include "ide_app.hpp"

#include <cstdint>

namespace easycore_ide {

// 定义于 ide_code_workspace.cpp：供代码编辑器资源表右键菜单调用
uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);
void reload_open_resources_tab(IdeApp& app);

} // namespace easycore_ide
