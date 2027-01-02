#pragma once

#include "components.hpp"
#include "arguments.hpp"
#include "image_state.hpp"
#include "figure_paths.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace support_components::detail {

namespace native = Figures_native;
using native::Arguments;

enum WindowProperty {
    doc_properties = 8, doc_index, doc_count, shape_count, background, border,
    allow_scroll, zoom, allow_edit, allow_text_edit, allow_menu
};
enum FigureProperty { kind = 8, basic_properties, figure_background };

inline constexpr int record_size = 10 * sizeof(std::int32_t);
inline constexpr int coordinate_limit = 1000000;
inline constexpr COLORREF default_fill = RGB(255, 255, 255);
inline constexpr COLORREF default_line = RGB(45, 74, 99);

struct Picture {
    HBITMAP bitmap{};
    int width{}, height{};
    ~Picture() { if (bitmap) DeleteObject(bitmap); }
};

struct Shape {
    RECT bounds{10, 10, 110, 110};
    int type{3};
    int fill_type{1};
    int fill_pattern{};
    int image_placement{10};
    std::uint32_t fill{default_fill};
    std::uint32_t fill_back{RGB(255, 255, 255)};
    int line_type{1};
    std::uint32_t line{default_line};
    int line_width{};
    int horizontal{}, vertical{};
    std::wstring font_face{L"宋体"};
    int font_points{24};
    std::uint32_t text_color{};
    bool bold{}, italic{}, underline{}, strike{};
    int shadow_direction{};
    int shadow_width{};
    std::uint32_t shadow_color{RGB(128, 128, 128)};
    int angle{};
    std::string document_link;
    figure_paths::Words outline;
    edk::bytes image_data;
    std::shared_ptr<Picture> picture;
    std::vector<std::shared_ptr<Shape>> children;
    RECT original_group_bounds{};
    std::string text;
    bool selected{}, locked{}, deleted{};
    bool flip_horizontal{}, flip_vertical{};
    HWND window{};
};

using ShapePtr = std::shared_ptr<Shape>;
using References = std::vector<std::weak_ptr<Shape>>;
using Shapes = std::vector<ShapePtr>;

inline bool supported(int type) {
    return type >= 0 && type <= 110;
}

inline int bounded(int value) {
    return std::clamp(value, -coordinate_limit, coordinate_limit);
}

struct MetricScale {
    SIZE units{254, 254}, pixels{96, 96};

    void update(HWND window, int percent) {
        const auto dc = GetDC(window);
        if (!dc) return;
        const int old = SetMapMode(dc, MM_LOMETRIC);
        SIZE metric{}, viewport{};
        if (old && GetWindowExtEx(dc, &metric) && GetViewportExtEx(dc, &viewport)) {
            units = {std::max(1, MulDiv(std::abs(metric.cx), 100, percent)),
                     std::max(1, MulDiv(std::abs(metric.cy), 100, percent))};
            pixels = {std::max(1L, std::abs(viewport.cx)), std::max(1L, std::abs(viewport.cy))};
        }
        if (old) SetMapMode(dc, old);
        ReleaseDC(window, dc);
    }
    LONG to_pixels(LONG value, bool vertical = false) const {
        return MulDiv(value, vertical ? pixels.cy : pixels.cx, vertical ? units.cy : units.cx);
    }
    LONG to_units(LONG value, bool vertical = false) const {
        return MulDiv(value, vertical ? units.cy : units.cx, vertical ? pixels.cy : pixels.cx);
    }
};

LPCWSTR figure_class_name();
void set_picture(Shape& shape, edk::bytes_view bytes);
bool assign_picture(Shape& shape, const Arguments& args);
XFORM shape_transform(RECT r, int angle, bool flip_horizontal = false, bool flip_vertical = false);
POINT transform_point(POINT point, const XFORM& transform);
RECT child_rectangle(const Shape& group, RECT bounds, RECT child);
void paint_shape(HDC dc, RECT r, const Shape& s, bool selection);

struct FigureWindow final : native::Unit {
    FigureWindow();

    struct Document { std::string name; Shapes shapes; };
    std::vector<Document> documents{1};
    MetricScale mapping;
    Shapes no_shapes;
    std::weak_ptr<Shape> dragging, hovered, editing;
    HWND editor{};
    POINT last{};
    RECT drag_origin{};
    LPARAM context_id{};
    bool hover_tracking{};

    LPCWSTR window_class() const override { return figure_class_name(); }
    DWORD style() override { return WS_CLIPCHILDREN; }
    Document* document() {
        const int idx = num(doc_index);
        return idx < 0 || std::cmp_greater_equal(idx, documents.size()) ? nullptr : &documents[idx];
    }
    Shapes& shapes() {
        auto* active = document();
        return active ? active->shapes : no_shapes;
    }
    Shapes* document_shapes(const ShapePtr& shape) {
        for (auto& doc : documents) {
            if (std::ranges::find(doc.shapes, shape) != doc.shapes.end()) return &doc.shapes;
        }
        return nullptr;
    }
    RECT screen(RECT r) const {
        return {mapping.to_pixels(r.left), mapping.to_pixels(r.top, true),
                mapping.to_pixels(r.right), mapping.to_pixels(r.bottom, true)};
    }
    int index(const ShapePtr& s) {
        const auto found = std::ranges::find(shapes(), s);
        return found == shapes().end() ? -1 : static_cast<int>(found - shapes().begin());
    }
    void update() { InvalidateRect(window, nullptr, FALSE); }
    void compact() {
        std::erase_if(shapes(), [](const ShapePtr& s) { return s->deleted; });
    }

    void reset_interaction();
    ShapePtr hit(POINT point);
    void jump(std::string_view link);
    void archive(edk::archive_reader* in, edk::archive_writer* out) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    bool enabled(int property) override;
    void snapshot(int property) override;
    void apply(int property) override;
    void end_edit(bool commit);
    void start_edit(const ShapePtr& s);
    void link_menu(POINT screen_point);
    native::Reply message(UINT msg, WPARAM wp, LPARAM lp) override;
};

struct Figure final : native::Unit {
    Figure();
    ShapePtr shape = std::make_shared<Shape>();

    LPCWSTR window_class() const override { return figure_class_name(); }
    DWORD style() override { return 0; }
    bool enabled(int property) override { return property != basic_properties; }
    void archive(edk::archive_reader* in, edk::archive_writer* out) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int property) override;
    native::Reply message(UINT msg, WPARAM, LPARAM) override;
};

struct Operation {
    std::weak_ptr<FigureWindow> window;
    References shapes;
};

} // namespace support_components::detail
