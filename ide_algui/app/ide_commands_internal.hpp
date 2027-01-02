#pragma once

#include "ide_app.hpp"

#include <cstdint>

namespace easycore_ide {

// 定义于 ide_code_rename.cpp：供常量与资源插入命令调用
void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);
uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);

namespace commands_detail {

// 定义于 ide_commands_find.cpp：供查找替换与全局搜寻共用
alg_widget ensure_code_editor_for_find(IdeApp& app, alg_widget ed);

// 定义于 ide_commands_workspace.cpp：供视图菜单同步与停靠栏切换命令共用
bool dock_slot_is_shown(const IdeApp& app, alg_widget slot);

} // namespace commands_detail

} // namespace easycore_ide
