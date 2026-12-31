#pragma once

#include <algui/algui.h>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

struct IdeApp;
struct FneLiveUnit;
struct FnePropertyItem;

// 当前工程是否为移动原生程序（AndroidNativeApp / HarmonyNativeApp）
bool using_mobile_native(const IdeApp& app) noexcept;

namespace mobile_designer {

// 挂载或切换至指定文档页签（tab_index）的移动原生可视化手机设计器 + .ui.ez 双栏工作区
void mount(IdeApp& app, int32_t tab_index = 0);
void activate(IdeApp& app, int32_t tab_index);
void sync(IdeApp& app);
void reset(IdeApp& app);
void refresh_theme(IdeApp& app);

// 当前活动页面的实时解析控件清单（供左侧属性目标下拉框联动）
const std::vector<FneLiveUnit>& live_units(const IdeApp& app);

// 从组件箱插入移动原生液态玻璃控件（支持双击组件箱直接插入或点选手机画布插入）
bool insert_widget(IdeApp& app, const char* widget_type_utf8);

// 左侧「属性」网格联动：读取当前选中控件属性、应用修改并回写 .ui.ez
bool read_selected_properties(IdeApp& app, std::vector<FnePropertyItem>& out);
bool apply_selected_property(IdeApp& app, int32_t prop_index, const std::string& new_value_utf8);

// 删除当前选中控件（非根节点）
bool erase_selected(IdeApp& app);

// 将当前 .ui.ez 编辑器文本立即同步回 app.project_doc.mobile_page_uis
bool flush_to_doc(IdeApp& app);

// 页面重命名时同步当前设计器内存中的 page_name，防止切页时将旧名写回
void on_page_renamed(IdeApp& app, const std::string& old_name, const std::string& new_name);

// 离线渲染移动原生手机设计器预览图（安卓亮色 + 鸿蒙暗色），用于视觉验收
bool render_previews(IdeApp& app, const std::string& out_dir_utf8);

} // namespace mobile_designer

} // namespace easycore_ide
