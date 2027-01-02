#pragma once

#include "ide_app.hpp"

#include <functional>

namespace easycore_ide {

// 顶部标题栏主题切换器位置排布（由 ide_chrome_theme_worm.cpp 定义，窗口缩放与同步切换时调用）
void layout_title_theme_switch(IdeApp& app);

namespace chrome_detail {

// 通用声明式面板挂载助手：记录 decl_docs 并追踪零诊断状态
algui::DeclDoc& mount_ide_decl_panel(IdeApp& app, alg_widget slot, const char* json);

// Phase 0: 初始化弹簧、加载用户设置与图标图集
void init_ide_startup_state(IdeApp& app, bool start_light);

// Phase 1a (ide_chrome_docks.cpp): 创建 root_col、dock 容器与各停靠槽骨架
void build_dock_shell(IdeApp& app, bool start_code);

// Phase 1b (ide_chrome_docks.cpp): 登记所有停靠槽键、保存默认布局快照并恢复上次布局
void register_dock_pane_keys_and_restore_layout(IdeApp& app);

// Phase 1 (ide_chrome_toolbars.cpp / ide_chrome_menus.cpp): 标题栏菜单、停靠骨架与标准/快速编译/对齐工具条
void bind_top_menu_dispatch(IdeApp& app, alg_widget m);
int32_t add_top_menu_item(IdeApp& app, alg_widget m, int32_t parent_id,
                          const char* text, const char* shortcut,
                          int32_t flags, std::function<void()> fn);
int32_t add_edit_menu_item(IdeApp& app, alg_widget m, int32_t parent_id,
                           const char* text, const char* shortcut,
                           int32_t flags, std::function<void()> fn);
void setup_title_theme_controls(IdeApp& app);
void build_menu_and_toolbars(IdeApp& app, bool start_code);

// Phase 2a (ide_chrome_welcome.cpp): 挂载起始页（模板/最近工程）与空文档占位页
void build_welcome_and_nodoc_panels(IdeApp& app);

// Phase 2 (ide_chrome_welcome.cpp): 构建中央文档工作区（MDI 标签页、设计窗与 FNE 初始化、主代码页、起始页）
void build_document_workspace(IdeApp& app, bool start_code);

// Phase 3 (ide_chrome_docks.cpp / ide_chrome_prop_panel.cpp): 构建左右侧停靠面板
void build_property_panel(IdeApp& app);
void build_side_dock_panels(IdeApp& app, bool start_icon_mode);

// Phase 4 (ide_chrome_docks.cpp): 构建底部面板（提示、错误列表、输出、查找结果、调用栈、变量、监视、诊断监控）
void build_bottom_panels(IdeApp& app);

// Phase 5 (ide_chrome_toolbars.cpp): 构建底部状态栏
void build_status_bar(IdeApp& app);

// Phase 6 (ide_chrome.cpp): 绑定调试心跳、表格浮层、全局快捷键、窗口拖放/缩放与初始主题落定
void wire_ide_shortcuts_and_events(IdeApp& app, bool start_code);

} // namespace chrome_detail

} // namespace easycore_ide
