#pragma once

// EasyLibView 内部布局常量与共享绘制组件声明

#include "libview_ui.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace libview::ui::detail {

inline constexpr int32_t kDefaultWinW = 1120;
inline constexpr int32_t kDefaultWinH = 720;
inline constexpr float   kHeaderH     = 54.0f;
inline constexpr float   kTreePaneW   = 274.0f;
inline constexpr float   kTreeRowH    = 33.0f;
inline constexpr float   kDrawerW     = 312.0f;
inline constexpr float   kDrawerRowH  = 52.0f;

std::string to_lower_ascii(std::string_view sv);
bool contains_ci(std::string_view haystack, std::string_view needle_lower);

void draw_slim_scrollbar(alg_canvas* cv, float track_x, float track_y, float track_h,
                         float scroll_y, float max_scroll, const Palette& p);

alg_color badge_fill(alg_color base, bool dark);
alg_color badge_border(alg_color base, bool dark);
alg_color badge_fg(alg_color base, bool dark);
alg_color accent_for_tag(uint8_t tag, const Palette& p);
int icon_for_node(TreeNodeKind k);

void draw_os_pills_row(alg_canvas* cv, alg_widget owner, float x, float y, float max_x,
                       edk::platform::os_mask_t mask, const Palette& p, bool on_dark_surface = true);

float draw_action_button(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                         const char* label, int icon_kind, int32_t hit_id,
                         std::string payload, int32_t hover_hit_id,
                         std::vector<HitButton>& hits, const Palette& p,
                         bool primary = false, alg_color tint = rgba(0, 0, 0, 0),
                         float font_pt = 11.8f);

float draw_ec_action_btn(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                         const char* label, int icon_kind, int32_t hit_id,
                         std::string payload, int32_t hover_hit_id,
                         std::vector<HitButton>& hits, const Palette& p,
                         bool primary = false, alg_color tint = rgba(0, 0, 0, 0),
                         float font_pt = 11.8f);

float draw_kv_grid_card(alg_canvas* cv, alg_widget owner, float x, float y, float w,
                        const char* title,
                        const std::vector<std::pair<std::string, std::string>>& rows,
                        const Palette& p);

std::string collapse_single_line(std::string_view sv, std::size_t max_bytes = 120);
std::string format_ec_ver(const std::string& ver);

} // namespace libview::ui::detail
