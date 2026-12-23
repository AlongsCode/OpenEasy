#pragma once

#include <algui/algui_extras.h>
#include "title_icon.h"

inline bool configure_ide_title(alg_window window, alg_engine engine) {
    auto bar = alg_window_title_part(window, ALG_TITLE_BAR);
    auto label = alg_window_title_part(window, ALG_TITLE_LABEL);
    if (!bar || !label) return false;
    const alg_color ink{238,238,238,255}, background{30,30,30,255};
    alg_widget_set_style_color_all(bar, ALG_STYLE_BACKGROUND, background);
    alg_widget_set_style_color_all(bar, ALG_STYLE_BORDER_COLOR, {54,54,54,255});
    alg_widget_set_style_number(bar, ALG_STYLE_BORDER_WIDTH, 1, ALG_STYLE_ANY_STATE);
    constexpr float title_height = 30;
    alg_widget_set_style_number(bar, "title-height", title_height, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-button-width", 40, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-button-inset", 0, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-icon-margin", 6, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-x", 30, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-height", title_height, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "title-content-shrink", 1, ALG_STYLE_ANY_STATE);
    alg_widget_set_font_size(label, 12.5f);
    alg_widget_set_style_number(label, ALG_STYLE_FONT_WEIGHT, 600, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(label, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(label, ALG_STYLE_BACKGROUND, {43,43,43,255});
    alg_widget_set_style_color_all(label, ALG_STYLE_BORDER_COLOR, {62,62,62,255});
    alg_widget_set_style_number(label, ALG_STYLE_BORDER_RADIUS, 5, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(label, ALG_STYLE_PADDING_Y, 4, ALG_STYLE_ANY_STATE);
    for (int part = ALG_TITLE_MINIMIZE; part <= ALG_TITLE_CLOSE; ++part) {
        auto button = alg_window_title_part(window, part);
        const alg_color hover = part == ALG_TITLE_CLOSE ? alg_color{196,43,28,255} : alg_color{54,54,54,255};
        alg_widget_set_style_color_all(button, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_style_color_all(button, ALG_STYLE_BACKGROUND, hover);
    }
    alg_widget_set_style_number(alg_window_title_part(window, ALG_TITLE_MINIMIZE),
                                "caption-minimize-offset", 0, ALG_STYLE_ANY_STATE);
    auto slot = alg_window_title_part(window, ALG_TITLE_ICON);
    const auto box = alg_widget_get_bounds(slot);
    const alg_rect icon_box{box.x, box.y+(box.h-16)/2, 16, 16};
    auto icon = alg_widget_create_ex(slot, ALGUI_CLASS_IMAGE_VIEW, &icon_box);
    auto image = alg_image_load_memory(engine, kTitleIcon, sizeof(kTitleIcon));
    if (!icon || !image) return false;
    algui_image_view_set(icon, image);
    alg_widget_set_enabled(icon, 0);
    return true;
}
