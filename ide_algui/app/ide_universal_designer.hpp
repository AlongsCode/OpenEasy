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
namespace core { struct DesignerFormState; struct UnitEventOption; struct WidgetPresetItem; }
bool using_universal(const IdeApp& app);
const std::vector<FneLiveUnit>& designer_units(const IdeApp& app);
bool designer_properties(IdeApp& app, size_t index, std::vector<FnePropertyItem>& result);
bool designer_move(IdeApp& app, size_t index, int x, int y, int w, int h);
namespace universal {
void reset(IdeApp& app);
void mount(IdeApp& app, int32_t tab_index = 0);
void sync(IdeApp& app);
void refresh_constants(IdeApp& app);
void activate(IdeApp& app, int32_t tab_index);
void create_panel(IdeApp& app);
alg_rect layout_panel(IdeApp& app, alg_rect bounds);
void refresh_source(IdeApp& app);
void highlight_selected_in_source(IdeApp& app);
void schedule_auto_sync(IdeApp& app);
bool commit(IdeApp& app, const std::string& json, const char* description, const std::string* css = nullptr);
bool apply_source(IdeApp& app, bool silent = false);
std::vector<core::UnitEventOption> unit_events(IdeApp& app, size_t index);
void place(IdeApp& app, uint32_t type, int x, int y, int w, int h);
void resize(IdeApp& app, int w, int h);
bool apply_property(IdeApp& app, int row, const std::string& value, uint32_t color_argb = 0xFFFFFFFFu);
bool erase(IdeApp& app);
bool set_zorder(IdeApp& app, const std::vector<size_t>& unit_indices, bool bring_to_front);
bool copy(IdeApp& app, bool cut);
bool paste(IdeApp& app);
bool capture_selected_preset(IdeApp& app, core::WidgetPresetItem& out_preset, std::string& out_error);
bool insert_preset(IdeApp& app, const core::WidgetPresetItem& preset, std::string& out_error);
bool capture(const IdeApp& app, const char* label, core::DesignerFormState& out);
bool restore(IdeApp& app, const core::DesignerFormState& state);
void preview(IdeApp& app, int device);
void toggle_touch_sim(IdeApp& app);
void arrange(IdeApp& app);
void set_window_layout(IdeApp& app, const std::string& mode);
void apply_design_scroll(IdeApp& app, float scroll_x, float scroll_y, float view_w, float view_h);
void refresh_theme(IdeApp& app);
}
void open_universal_designer(IdeApp& app);
} // namespace easycore_ide
