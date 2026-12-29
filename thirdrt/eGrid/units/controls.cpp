#include "grid.hpp"

#include <algorithm>

namespace egrid {
namespace {

constexpr int control_inset = 2;
constexpr int control_gap = 3;
constexpr int min_control = 10;

// #默认色(0xFF000000) 与 #透明(-1) 都表示“跟随主题”，不作为真实颜色使用。
bool auto_color(int color) {
    return color < 0 || static_cast<unsigned>(color) == 0xff000000u;
}

COLORREF plain_color(int color, COLORREF fallback) {
    return auto_color(color) ? fallback : static_cast<COLORREF>(color) & 0xffffff;
}

// 组件交互反馈标志，由 Grid 的瞬时状态（热区/按下/点击脉冲）合成。
constexpr unsigned kControlPressed = 1u;
constexpr unsigned kControlHot = 2u;
constexpr unsigned kControlFlash = 4u;

COLORREF shade(COLORREF color, double factor) {
    const auto channel = [factor](int value) {
        return static_cast<int>(std::clamp(value * factor, 0.0, 255.0));
    };
    return RGB(channel(GetRValue(color)), channel(GetGValue(color)), channel(GetBValue(color)));
}

COLORREF mix(COLORREF from, COLORREF to, double t) {
    const auto channel = [t](int a, int b) {
        return static_cast<int>(std::clamp(a + (b - a) * t, 0.0, 255.0));
    };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
               channel(GetBValue(from), GetBValue(to)));
}

struct Palette {
    COLORREF back{};
    COLORREF fore{};
    COLORREF border{};
    bool system{};
};

Palette palette(const Control &control) {
    if (control.kind == ControlKind::Button) {
        switch (control.back_color) {
        case 2: return {RGB(0x40, 0x9e, 0xff), RGB(0xff, 0xff, 0xff), RGB(0x40, 0x9e, 0xff)};
        case 3: return {RGB(0x90, 0x93, 0x99), RGB(0xff, 0xff, 0xff), RGB(0x90, 0x93, 0x99)};
        case 4: return {RGB(0xe6, 0xa2, 0x3c), RGB(0xff, 0xff, 0xff), RGB(0xe6, 0xa2, 0x3c)};
        case 5: return {RGB(0xf5, 0x6c, 0x6c), RGB(0xff, 0xff, 0xff), RGB(0xf5, 0x6c, 0x6c)};
        case 6: return {RGB(0xf5, 0xf7, 0xfa), RGB(0xa8, 0xab, 0xb1), RGB(0xe4, 0xe7, 0xed)};
        case 7: return {CLR_NONE, RGB(0x40, 0x9e, 0xff), CLR_NONE};
        case 8: return {static_cast<COLORREF>(GetSysColor(COLOR_BTNFACE)),
                        static_cast<COLORREF>(GetSysColor(COLOR_BTNTEXT)),
                        static_cast<COLORREF>(GetSysColor(COLOR_3DSHADOW)), true};
        default: break;
        }
    }
    const COLORREF back = auto_color(control.back_color)
                              ? RGB(0xff, 0xff, 0xff)
                              : static_cast<COLORREF>(control.back_color) & 0xffffff;
    return {back, RGB(0x30, 0x31, 0x35), RGB(0xdc, 0xdf, 0xe6)};
}

int text_extent(HDC dc, std::wstring_view text) {
    if (text.empty())
        return 0;
    SIZE size{};
    GetTextExtentPoint32W(dc, text.data(), static_cast<int>(text.size()), &size);
    return size.cx;
}

std::wstring caption(const Control &control) {
    if (control.kind == ControlKind::Switch && control.checked)
        return control.checked_text;
    return control.text;
}

int preferred_width(HDC dc, const Control &control, int available) {
    switch (control.kind) {
    case ControlKind::Progress:
        return available < 0 ? std::max(80, text_extent(dc, control.text) + 24) : std::max(available, min_control);
    case ControlKind::Check:
    case ControlKind::Radio: return std::max(min_control, 18 + text_extent(dc, control.text));
    case ControlKind::Switch: return std::max(min_control, 32 + text_extent(dc, caption(control)));
    case ControlKind::Button:
    default: return std::max(26, text_extent(dc, control.text) + 18);
    }
}

void fill_round(HDC dc, RECT box, COLORREF back, COLORREF border, int radius) {
    HBRUSH brush = back == CLR_NONE ? nullptr : CreateSolidBrush(back);
    HPEN pen = border == CLR_NONE ? CreatePen(PS_NULL, 0, RGB(0, 0, 0)) : CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_brush = SelectObject(dc, brush ? brush : GetStockObject(NULL_BRUSH));
    HGDIOBJ old_pen = SelectObject(dc, pen);
    RoundRect(dc, box.left, box.top, box.right, box.bottom, radius * 2, radius * 2);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    if (brush)
        DeleteObject(brush);
    if (pen)
        DeleteObject(pen);
}

void fill_box(HDC dc, RECT box, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &box, reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void draw_caption(HDC dc, RECT box, std::wstring_view text, COLORREF color) {
    if (text.empty())
        return;
    SetTextColor(dc, color);
    DrawTextW(dc, text.data(), static_cast<int>(text.size()), &box,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void draw_caption_center(HDC dc, RECT box, std::wstring_view text, COLORREF color) {
    if (text.empty())
        return;
    SetTextColor(dc, color);
    DrawTextW(dc, text.data(), static_cast<int>(text.size()), &box,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void draw_check_mark(HDC dc, RECT box, COLORREF color) {
    const int w = static_cast<int>(box.right - box.left);
    const int h = static_cast<int>(box.bottom - box.top);
    if (w <= 4 || h <= 4)
        return;
    HPEN pen = CreatePen(PS_SOLID, w <= 10 ? 1 : 2, color);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, box.left + (w * 23) / 100, box.top + (h * 46) / 100, nullptr);
    LineTo(dc, box.left + (w * 42) / 100, box.top + (h * 69) / 100);
    LineTo(dc, box.left + (w * 77) / 100, box.top + (h * 27) / 100);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void draw_control(HDC dc, const Control &control, RECT box, unsigned flags = 0) {
    if (box.right <= box.left || box.bottom <= box.top)
        return;
    const auto style = palette(control);
    const COLORREF fore = auto_color(control.text_color) ? style.fore
                                                         : plain_color(control.text_color, style.fore);
    const COLORREF icon = plain_color(control.icon_color, RGB(0x30, 0x31, 0x35));
    const COLORREF icon_checked = plain_color(control.icon_color2, icon);
    const bool pressed = (flags & kControlPressed) != 0;
    const bool hot = (flags & kControlHot) != 0;
    switch (control.kind) {
    case ControlKind::Button: {
        RECT face = box;
        if (pressed)
            OffsetRect(&face, 0, 1);  // 按下时整体下沉 1 像素
        if (style.system) {
            DrawFrameControl(dc, &face, DFC_BUTTON, DFCS_BUTTONPUSH | (pressed ? DFCS_PUSHED : 0));
            draw_caption_center(dc, face, control.text, fore);
            break;
        }
        const COLORREF border = control.border_color == -1 ? CLR_NONE
                                                           : plain_color(control.border_color, style.border);
        COLORREF back = style.back;
        COLORREF text = fore;
        const bool link = back == CLR_NONE;
        if (link) {
            // #透明 背景按链接处理：只用文字颜色变化加下划线反馈，不铺底色。
            if (pressed)
                text = shade(fore, 0.72);
            else if (hot)
                text = shade(fore, 1.20);
        } else {
            if (pressed)
                back = shade(back, 0.82);
            else if (hot)
                back = shade(back, 1.10);
            if (pressed)
                text = shade(text, 0.94);
        }
        fill_round(dc, face, back, border, 3);
        draw_caption_center(dc, face, control.text, text);
        if (link && (pressed || hot)) {
            const int text_width = text_extent(dc, control.text);
            if (text_width > 0) {
                const int left = face.left + (static_cast<int>(face.right - face.left) - text_width) / 2;
                const int line_y = face.bottom - 3;
                HPEN pen = CreatePen(PS_SOLID, 1, text);
                HGDIOBJ old_pen = SelectObject(dc, pen);
                MoveToEx(dc, left, line_y, nullptr);
                LineTo(dc, left + text_width, line_y);
                SelectObject(dc, old_pen);
                DeleteObject(pen);
            }
        }
        break;
    }
    case ControlKind::Check:
    case ControlKind::Radio: {
        const int box_height = static_cast<int>(box.bottom - box.top);
        const int size = std::min(13, std::max(9, box_height));
        RECT marker{box.left, box.top + (box_height - size) / 2, box.left + size,
                    box.top + (box_height - size) / 2 + size};
        if (pressed)
            OffsetRect(&marker, 0, 1);
        const COLORREF mark_border = pressed ? shade(icon, 0.78) : (hot ? RGB(0x40, 0x9e, 0xff) : icon);
        if (control.kind == ControlKind::Check) {
            fill_box(dc, marker, RGB(0xff, 0xff, 0xff));
            HBRUSH brush = CreateSolidBrush(control.checked ? icon_checked : RGB(0xff, 0xff, 0xff));
            HPEN pen = CreatePen(PS_SOLID, 1, mark_border);
            auto old_brush = SelectObject(dc, brush);
            auto old_pen = SelectObject(dc, pen);
            Rectangle(dc, marker.left, marker.top, marker.right, marker.bottom);
            SelectObject(dc, old_pen);
            SelectObject(dc, old_brush);
            DeleteObject(brush);
            DeleteObject(pen);
            if (control.checked)
                draw_check_mark(dc, marker, RGB(0xff, 0xff, 0xff));
        } else {
            HBRUSH brush = CreateSolidBrush(RGB(0xff, 0xff, 0xff));
            HPEN pen = CreatePen(PS_SOLID, 1, mark_border);
            auto old_brush = SelectObject(dc, brush);
            auto old_pen = SelectObject(dc, pen);
            Ellipse(dc, marker.left, marker.top, marker.right, marker.bottom);
            if (control.checked) {
                HBRUSH dot = CreateSolidBrush(icon_checked);
                HGDIOBJ prev_brush = SelectObject(dc, dot);
                const int pad = std::max(2, size / 3);
                Ellipse(dc, marker.left + pad, marker.top + pad, marker.right - pad, marker.bottom - pad);
                SelectObject(dc, prev_brush);
                DeleteObject(dot);
            }
            SelectObject(dc, old_pen);
            SelectObject(dc, old_brush);
            DeleteObject(brush);
            DeleteObject(pen);
        }
        RECT label{marker.right + 4, box.top, box.right, box.bottom};
        draw_caption(dc, label, control.text, fore);
        break;
    }
    case ControlKind::Switch: {
        const int box_height = static_cast<int>(box.bottom - box.top);
        const int width = std::min(28, std::max(20, static_cast<int>(box.right - box.left)));
        const int height = std::min(14, std::max(10, box_height));
        RECT track{box.left, box.top + (box_height - height) / 2, box.left + width,
                   box.top + (box_height - height) / 2 + height};
        fill_round(dc, track, control.checked ? icon_checked : RGB(0xdc, 0xdf, 0xe6),
                   hot ? RGB(0x40, 0x9e, 0xff) : icon, height / 2);
        const int knob = pressed ? std::max(5, height - 5) : height - 4;
        const int knob_left = control.checked ? track.right - knob - 2 : track.left + 2;
        HBRUSH brush = CreateSolidBrush(RGB(0xff, 0xff, 0xff));
        HPEN pen = CreatePen(PS_NULL, 0, RGB(0, 0, 0));
        auto old_brush = SelectObject(dc, brush);
        auto old_pen = SelectObject(dc, pen);
        Ellipse(dc, knob_left, track.top + 2, knob_left + knob, track.top + 2 + knob);
        SelectObject(dc, old_pen);
        SelectObject(dc, old_brush);
        DeleteObject(brush);
        DeleteObject(pen);
        RECT label{track.right + 5, box.top, box.right, box.bottom};
        draw_caption(dc, label, caption(control), fore);
        break;
    }
    case ControlKind::Progress: {
        const COLORREF back = auto_color(control.back_color) ? RGB(0xf5, 0xf7, 0xfa)
                                                             : plain_color(control.back_color, RGB(0xf5, 0xf7, 0xfa));
        const COLORREF border = control.border_color == -1 ? CLR_NONE
                                                           : plain_color(control.border_color, RGB(0xdc, 0xdf, 0xe6));
        const COLORREF bar = auto_color(control.foreground) ? RGB(0x40, 0x9e, 0xff)
                                                            : plain_color(control.foreground, RGB(0x40, 0x9e, 0xff));
        fill_round(dc, box, back, border, 3);
        const int range = control.maximum - control.minimum;
        const double ratio = range > 0
                                 ? std::clamp(static_cast<double>(control.position - control.minimum) / range, 0.0, 1.0)
                                 : 0.0;
        RECT inner{box.left + 2, box.top + 2, box.right - 2, box.bottom - 2};
        if (inner.right > inner.left && inner.bottom > inner.top) {
            RECT filled = inner;
            filled.right = inner.left + static_cast<int>((inner.right - inner.left) * ratio);
            if (filled.right > filled.left)
                fill_round(dc, filled, bar, CLR_NONE, 2);
        }
        draw_caption_center(dc, box, control.text, fore);
        break;
    }
    }
}

// 与支持库中的自定义数据类型成员顺序及 easycl 紧凑记录布局 <{...}> 保持一致，供「置组件」读取。
#pragma pack(push, 1)
struct ButtonNode {
    const char *text;
    int id, width, height, text_color, back_color, border_color;
};
struct CheckNode {
    const char *text;
    int id, width, height, text_color, back_color, border_color, icon_color;
    abi::bool_t checked;
};
struct SwitchNode {
    const char *text;
    const char *checked_text;
    int id, width, height, back_color, icon_color, icon_color2;
    abi::bool_t checked;
};
struct ProgressNode {
    const char *text;
    int position, minimum, maximum, text_color, back_color, foreground, border_color;
};
#pragma pack(pop)
static_assert(sizeof(ButtonNode) == sizeof(const char *) + 6 * sizeof(int));
static_assert(offsetof(ButtonNode, id) == sizeof(const char *));
static_assert(sizeof(CheckNode) == sizeof(const char *) + 7 * sizeof(int) + sizeof(abi::bool_t));
static_assert(offsetof(CheckNode, checked) == sizeof(const char *) + 7 * sizeof(int));
static_assert(sizeof(SwitchNode) == 2 * sizeof(const char *) + 6 * sizeof(int) + sizeof(abi::bool_t));
static_assert(offsetof(SwitchNode, checked) == 2 * sizeof(const char *) + 6 * sizeof(int));
static_assert(sizeof(ProgressNode) == sizeof(const char *) + 7 * sizeof(int));
static_assert(offsetof(ProgressNode, border_color) == sizeof(const char *) + 6 * sizeof(int));

struct AcquiredDC {
    HWND owner{};
    HDC dc{};
    bool owned{};
    AcquiredDC(HWND window, HDC existing) : dc(existing) {
        if (!dc) {
            if (window) {
                dc = GetDC(window);
                if (dc)
                    owner = window;
            }
            if (!dc) {
                dc = GetDC(nullptr);
                owner = nullptr;
            }
            owned = dc != nullptr;
        }
    }
    ~AcquiredDC() {
        if (owned && dc)
            ReleaseDC(owner, dc);
    }
    AcquiredDC(const AcquiredDC &) = delete;
    AcquiredDC &operator=(const AcquiredDC &) = delete;
};

std::wstring node_text(const char *text) {
    return text ? edk::os::to_wide(text) : std::wstring{};
}

} // namespace

std::vector<RECT> Grid::control_rects(Position p, HDC dc, const RECT *override_bounds) {
    std::vector<RECT> result;
    if (!valid(p))
        return result;
    const auto merged = merge_range(p);
    p = merged.first;
    const auto &list = read_cell(p).controls;
    if (list.empty())
        return result;
    AcquiredDC guard(window, dc);
    if (!guard.dc)
        return result;
    const auto spec = cell_font(p);
    HFONT font = CreateFontIndirectW(&spec);
    HGDIOBJ old = SelectObject(guard.dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    RECT bounds{};
    if (override_bounds) {
        bounds = *override_bounds;
    } else {
        bounds = cell_rect(merged.first);
        if (merged.first != merged.last) {
            const RECT end = cell_rect(merged.last);
            bounds.right = end.right;
            bounds.bottom = end.bottom;
        }
    }
    const int inner_top = static_cast<int>(bounds.top) + control_inset;
    const int inner_bottom = std::max(inner_top, static_cast<int>(bounds.bottom) - control_inset);
    const int height_limit = inner_bottom - inner_top;
    int x = static_cast<int>(bounds.left) + control_inset;
    for (const auto &control : list) {
        const int left_space = std::max(0, static_cast<int>(bounds.right) - control_inset - x);
        int width = control.width > 0 ? std::min(control.width, left_space)
                                      : std::min(preferred_width(guard.dc, control, left_space), left_space);
        width = std::max(0, width);
        int height = control.height > 0 ? std::min(control.height, height_limit)
                                        : std::min(height_limit, control.kind == ControlKind::Progress ? 16 : 20);
        height = std::max(0, height);
        RECT box{x, inner_top + (height_limit - height) / 2, x + width, inner_top + (height_limit - height) / 2 + height};
        result.push_back(box);
        x += width + control_gap;
    }
    SelectObject(guard.dc, old);
    if (font)
        DeleteObject(font);
    return result;
}

int Grid::control_hit(Position p, POINT point) {
    if (!valid(p))
        return -1;
    p = merge_range(p).first;
    if (read_cell(p).controls.empty())
        return -1;
    const auto boxes = control_rects(p);
    const auto &list = read_cell(p).controls;
    for (std::size_t i = 0; i < boxes.size() && i < list.size(); ++i) {
        const auto &box = boxes[i];
        if (box.right > box.left && point.x >= box.left && point.x < box.right && point.y >= box.top &&
            point.y < box.bottom)
            return static_cast<int>(i);
    }
    return -1;
}

void Grid::paint_controls(HDC dc, Position p, RECT box) {
    const auto &list = read_cell(p).controls;
    if (list.empty())
        return;
    const auto boxes = control_rects(p, dc, &box);
    const int saved = SaveDC(dc);
    const auto spec = cell_font(p);
    HFONT font = CreateFontIndirectW(&spec);
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    for (std::size_t i = 0; i < list.size() && i < boxes.size(); ++i) {
        const unsigned flags = control_decor(p, static_cast<int>(i));
        draw_control(dc, list[i], boxes[i], flags);
        if (flags & kControlFlash) {
            // 点击后的高亮脉冲：随帧数由强调蓝淡出到白色。
            const double t = std::clamp(flash_phase / 6.0, 0.0, 1.0);
            const COLORREF ring = mix(RGB(0x40, 0x9e, 0xff), RGB(0xff, 0xff, 0xff), t);
            RECT glow{boxes[i].left - 1, boxes[i].top - 1, boxes[i].right + 1, boxes[i].bottom + 1};
            fill_round(dc, glow, CLR_NONE, ring, 4);
        }
    }
    RestoreDC(dc, saved);
    if (font)
        DeleteObject(font);
}

unsigned Grid::control_decor(Position p, int index) const {
    unsigned flags = 0;
    if (pressed_control_index >= 0 && pressed_control == p && pressed_control_index == index)
        flags |= kControlPressed;
    if (hot_control_index >= 0 && hot_control == p && hot_control_index == index)
        flags |= kControlHot;
    if (flash_running && flash_control == p && flash_control_index == index)
        flags |= kControlFlash;
    return flags;
}

bool Grid::set_control(Position p, const abi::mdata_inf &source, abi::data_type_t receiver_type, bool replace) {
    if (!valid(p) || !source.m_pCompoundData)
        return false;
    // 拒绝系统内置类型 (0x80000000)、用户自定义类型 (0x40000000) 及数组/参考标志 (0x20000000)。
    const abi::data_type_t dt = source.m_dtDataType;
    if (dt == 0u || (dt & 0xE0000000u) != 0u)
        return false;
    // 校验支持库槽位号与接收者（高级表格）一致，防止其他支持库同名编号结构体误强转。
    if (receiver_type != 0u && (receiver_type & 0xE0000000u) == 0u) {
        const unsigned expected_lib = receiver_type >> 16;
        const unsigned actual_lib = dt >> 16;
        if (expected_lib != 0u && actual_lib != expected_lib)
            return false;
    }
    // 数据类型的低 16 位为“类型索引 + 1”，依次对应表格按钮(2)…表格进度条(6)。
    const int index = static_cast<int>(dt & 0xffffu) - 1;
    Control control;
    switch (index) {
    case 2: {
        const auto *node = static_cast<const ButtonNode *>(source.m_pCompoundData);
        control.kind = ControlKind::Button;
        control.text = node_text(node->text);
        control.id = node->id;
        control.width = node->width;
        control.height = node->height;
        control.text_color = node->text_color;
        control.back_color = node->back_color;
        control.border_color = node->border_color;
        break;
    }
    case 3:
    case 4: {
        const auto *node = static_cast<const CheckNode *>(source.m_pCompoundData);
        control.kind = index == 3 ? ControlKind::Check : ControlKind::Radio;
        control.text = node_text(node->text);
        control.id = node->id;
        control.width = node->width;
        control.height = node->height;
        control.text_color = node->text_color;
        control.back_color = node->back_color;
        control.border_color = node->border_color;
        control.icon_color = node->icon_color;
        control.checked = node->checked != 0;
        break;
    }
    case 5: {
        const auto *node = static_cast<const SwitchNode *>(source.m_pCompoundData);
        control.kind = ControlKind::Switch;
        control.text = node_text(node->text);
        control.checked_text = node_text(node->checked_text);
        control.id = node->id;
        control.width = node->width;
        control.height = node->height;
        control.back_color = node->back_color;
        control.icon_color = node->icon_color;
        control.icon_color2 = node->icon_color2;
        control.checked = node->checked != 0;
        break;
    }
    case 6: {
        const auto *node = static_cast<const ProgressNode *>(source.m_pCompoundData);
        control.kind = ControlKind::Progress;
        control.text = node_text(node->text);
        control.minimum = node->minimum;
        control.maximum = node->maximum;
        control.position = std::clamp(node->position, std::min(node->minimum, node->maximum),
                                      std::max(node->minimum, node->maximum));
        control.text_color = node->text_color;
        control.back_color = node->back_color;
        control.foreground = node->foreground;
        control.border_color = node->border_color;
        break;
    }
    default: return false;
    }
    auto &list = cell(p).controls;
    if (replace)
        list.clear();
    list.push_back(std::move(control));
    redraw();
    return true;
}

bool Grid::set_control_checked(Position p, int index, bool checked) {
    if (!valid(p))
        return false;
    auto &list = cell(p).controls;
    if (index < 0 || index >= static_cast<int>(list.size()))
        return false;
    auto &control = list[static_cast<std::size_t>(index)];
    if (control.kind == ControlKind::Progress)
        return false;
    if (checked && control.kind == ControlKind::Radio) {
        for (auto &item : list)
            if (item.kind == ControlKind::Radio)
                item.checked = false;
    }
    control.checked = checked;
    redraw();
    return true;
}

bool Grid::control_checked(Position p, int index) const {
    if (!valid(p))
        return false;
    const auto &list = read_cell(p).controls;
    if (index < 0 || index >= static_cast<int>(list.size()))
        return false;
    return list[static_cast<std::size_t>(index)].checked;
}

bool Grid::set_progress(Position p, int value) {
    if (!valid(p))
        return false;
    for (auto &control : cell(p).controls) {
        if (control.kind != ControlKind::Progress)
            continue;
        control.position = std::clamp(value, std::min(control.minimum, control.maximum),
                                      std::max(control.minimum, control.maximum));
        redraw();
        return true;
    }
    return false;
}

int Grid::progress(Position p) const {
    if (!valid(p))
        return 0;
    for (const auto &control : read_cell(p).controls)
        if (control.kind == ControlKind::Progress)
            return control.position;
    return 0;
}

void Grid::autosize_row(int row) {
    const int begin_row = row == -1 ? 0 : row;
    const int end_row = row == -1 ? rows() : row + 1;
    if (begin_row < 0 || end_row > rows() || begin_row >= end_row)
        return;
    AcquiredDC guard(window, nullptr);
    if (!guard.dc)
        return;
    bool changed = false;
    for (int current = begin_row; current < end_row; ++current) {
        int best{};
        for (int col = 0; col < cols(); ++col) {
            const auto &cell = read_cell({current, col});
            if (!cell.controls.empty()) {
                for (const auto &control : cell.controls) {
                    const int h = control.height > 0 ? control.height
                                                     : (control.kind == ControlKind::Progress ? 16 : 20);
                    best = std::max(best, h + 2 * control_inset);
                }
                continue;
            }
            if (cell.text.empty())
                continue;
            const auto spec = cell.font.value_or(default_font);
            HFONT font = CreateFontIndirectW(&spec);
            HGDIOBJ old = SelectObject(guard.dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            RECT calc{0, 0, std::max(1, widths[col] - 2 * control_inset - 6), 0};
            DrawTextW(guard.dc, cell.text.data(), static_cast<int>(cell.text.size()), &calc,
                      DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(guard.dc, old);
            if (font)
                DeleteObject(font);
            best = std::max(best, static_cast<int>(calc.bottom - calc.top) + 2 * control_inset + 2);
        }
        if (best > 0) {
            heights[current] = std::min(best, 0xffff);
            changed = true;
        }
    }
    if (changed) {
        scrollbar();
        redraw();
    }
}

void Grid::autosize_col(int col, bool ignore_header) {
    const int begin_col = col == -1 ? 0 : col;
    const int end_col = col == -1 ? cols() : col + 1;
    if (begin_col < 0 || end_col > cols() || begin_col >= end_col)
        return;
    AcquiredDC guard(window, nullptr);
    if (!guard.dc)
        return;
    const int first = ignore_header ? fixed_rows() : 0;
    bool changed = false;
    for (int current = begin_col; current < end_col; ++current) {
        int best{};
        for (int row = first; row < rows(); ++row) {
            const auto &cell = read_cell({row, current});
            if (!cell.controls.empty()) {
                const auto spec = cell.font.value_or(default_font);
                HFONT font = CreateFontIndirectW(&spec);
                HGDIOBJ old = SelectObject(guard.dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
                int total = 2 * control_inset;
                for (std::size_t i = 0; i < cell.controls.size(); ++i) {
                    const auto &control = cell.controls[i];
                    const int width = control.width > 0 ? control.width : preferred_width(guard.dc, control, -1);
                    total += width;
                    if (i + 1 < cell.controls.size())
                        total += control_gap;
                }
                SelectObject(guard.dc, old);
                if (font)
                    DeleteObject(font);
                best = std::max(best, total);
                continue;
            }
            if (cell.text.empty())
                continue;
            const auto spec = cell.font.value_or(default_font);
            HFONT font = CreateFontIndirectW(&spec);
            HGDIOBJ old = SelectObject(guard.dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            RECT calc{0, 0, 0, 0};
            DrawTextW(guard.dc, cell.text.data(), static_cast<int>(cell.text.size()), &calc,
                      DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(guard.dc, old);
            if (font)
                DeleteObject(font);
            best = std::max(best, static_cast<int>(calc.right - calc.left) + 2 * control_inset + 6);
        }
        if (best > 0) {
            if (current < static_cast<int>(auto_widths.size()))
                auto_widths[current] = false;
            widths[current] = std::min(best, 0xffff);
            changed = true;
        }
    }
    if (changed) {
        scrollbar();
        redraw();
    }
}

void Grid::adjust_header_widths() {
    if (!window)
        return;
    auto_widths.resize(static_cast<std::size_t>(cols()), false);
    const int auto_columns = static_cast<int>(std::ranges::count(auto_widths, true));
    if (auto_columns == 0)
        return;
    RECT client{};
    GetClientRect(window, &client);
    int available = client.right - (vscroll_visible ? GetSystemMetrics(SM_CXVSCROLL) : 0);
    int used{};
    for (int col = 0; col < cols(); ++col)
        if (!auto_widths[static_cast<std::size_t>(col)])
            used += widths[col];
    const int remaining = std::max(auto_columns, available - used);
    int base = remaining / auto_columns, extra = remaining % auto_columns;
    for (int col = 0; col < cols(); ++col) {
        if (!auto_widths[static_cast<std::size_t>(col)])
            continue;
        const int width = base + (extra > 0 ? 1 : 0);
        if (extra > 0)
            --extra;
        widths[col] = std::clamp(width, 1, 0xffff);
    }
    scrollbar();
    redraw();
}

void Grid::divide_width(int col) {
    if (!window || col < 0 || col >= cols())
        return;
    RECT client{};
    GetClientRect(window, &client);
    const int available = client.right - (vscroll_visible ? GetSystemMetrics(SM_CXVSCROLL) : 0);
    int others{};
    for (int current = 0; current < cols(); ++current)
        if (current != col)
            others += widths[current];
    widths[col] = std::clamp(available - others, 1, 0xffff);
    auto_widths.resize(static_cast<std::size_t>(cols()), false);
    auto_widths[static_cast<std::size_t>(col)] = false;
    scrollbar();
    redraw();
}

} // namespace egrid
