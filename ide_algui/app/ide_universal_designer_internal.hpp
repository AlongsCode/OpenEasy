#pragma once

#include "ide_universal_document.hpp"
#include "ide_universal_designer.hpp"
#include <eobjparse/universal_layout.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace easycore_ide::universal::detail {

inline constexpr auto surface_class = "easy.ide.universal.surface";
inline constexpr auto chrome_class  = "easy.ide.universal.chrome";
inline constexpr auto touch_class   = "easy.ide.universal.touch";
inline constexpr alg_color paper{247, 249, 252, 255};

struct UniversalWidgetRef {
    IdeApp* app = nullptr;
};

// 通用状态与布局辅助（ide_universal_designer.cpp）
bool editable(const IdeApp& app);
bool fail(IdeApp& app, const std::string& reason);
const core::SdkTypeMeta* component(const IdeApp& app, std::string_view tag);
alg_rect rect_of_node(Val* node);
eobjparse::universal::InitialPages initial_pages(const IdeApp& app);
void sync_universal_plugins(IdeApp& app);

bool commit_layout(IdeApp& app,
                   const std::string& json,
                   const char* description,
                   const std::string* css,
                   const core::DesignerFormState* restored = nullptr,
                   uint32_t renamed_id = 0,
                   const std::string& new_name = {});

// 画布渲染、多终端外观层与触屏转译（ide_universal_designer_preview.cpp）
int32_t ALG_CALL draw_page_proc(alg_widget w, int32_t event, const alg_widget_event_info* e, void*);
int32_t ALG_CALL draw_chrome_proc(alg_widget self, int32_t event, const alg_widget_event_info* e, void*);
int32_t ALG_CALL touch_capture_proc(alg_widget self, int32_t event, const alg_widget_event_info* info, void*);
bool render_form(IdeApp& app, std::string json, std::string css, bool force = false);

// 颜色与反射选项值双向转换（ide_universal_designer_props.cpp）
bool parse_css_color_rgb(std::string_view s, uint32_t& out_rgb);
std::string format_rgb_hex(uint32_t rgb);
const alg_prop_meta* find_reflected_prop(const IdeApp& app, std::string_view tag, std::string_view key);
std::string choice_to_label(const IdeApp& app, std::string_view tag, std::string_view key, std::string_view raw);
std::string choice_to_value(const IdeApp& app, std::string_view tag, std::string_view key, std::string_view label);

} // namespace easycore_ide::universal::detail
