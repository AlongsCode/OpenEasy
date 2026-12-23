#include "components.hpp"
#include "arguments.hpp"
#include "icons.hpp"
#include "image_state.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

namespace support_components {
namespace {
namespace native = ELogoPanel_native;
using native::ImageState;

constexpr int pen_color = 8, background_color = 9, fill_color = 10, pen_size = 11;
constexpr int draw_mode = 12, background_image = 13, background_style = 14;
constexpr int sprite_group = 15, sprite_images = 16, interval = 17, sprite_index = 18, current_turtle = 19;
constexpr int turtle_count = 20;
constexpr double radians = std::numbers::pi / 180.0;

// EDK 的组件回调从私有属性 0 开始，共享组件状态按完整属性表索引。
constexpr int private_property_count = current_turtle - pen_color + 1;

abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int property, abi::unit_property_value* value) {
    if (property < 0 || property >= private_property_count)
        return FALSE;
    const auto get = reinterpret_cast<abi::pfn_get_property_data_t>(
        native::interface_for(abi::InterfaceId::GetPropertyData, nullptr, nullptr));
    return get(unit, property + pen_color, value);
}

abi::bool_t EDK_WINAPI set_property(abi::hunit_t unit, int property, abi::unit_property_value* value, char** tip) {
    if (property < 0 || property >= private_property_count)
        return FALSE;
    const auto set = reinterpret_cast<abi::pfn_notify_property_changed_t>(
        native::interface_for(abi::InterfaceId::NotifyPropertyChanged, nullptr, nullptr));
    return set(unit, property + pen_color, value, tip);
}

abi::bool_t EDK_WINAPI property_enabled(abi::hunit_t unit, int property) {
    if (property < 0 || property >= private_property_count)
        return FALSE;
    const auto enabled = reinterpret_cast<abi::pfn_property_update_ui_t>(
        native::interface_for(abi::InterfaceId::PropertyUpdateUi, nullptr, nullptr));
    return enabled(unit, property + pen_color);
}

struct Point {
    double x{}, y{};
};

struct Turtle {
    Point position;
    double heading{};
    bool visible{true};
    bool pen_down{true};
    bool erase{};
    int group{1};
    int frame{};
    edk::bytes images;
    native::Icons icons;
};

// 核心库「字体」的复合值 ABI，字号和角度均为整数。
struct FontValue {
    char* face;
    int point, bold, italic, underline, strike_out, angle;
};

struct SelectedObject {
    HDC dc;
    HGDIOBJ previous;
    SelectedObject(HDC dc, HGDIOBJ object) : dc(dc), previous(SelectObject(dc, object)) {}
    ~SelectedObject() { if (previous && previous != HGDI_ERROR) SelectObject(dc, previous); }
};

struct Canvas {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    int width{}, height{};
    ~Canvas() { reset(); }

    void reset() {
        if (dc) {
            if (previous && previous != HGDI_ERROR)
                SelectObject(dc, previous);
            DeleteDC(dc);
        }
        if (bitmap)
            DeleteObject(bitmap);
        dc = nullptr;
        bitmap = nullptr;
        previous = nullptr;
        width = height = 0;
    }

    void swap(Canvas& other) {
        std::swap(dc, other.dc);
        std::swap(bitmap, other.bitmap);
        std::swap(previous, other.previous);
        std::swap(width, other.width);
        std::swap(height, other.height);
    }
};

int pixel(double value) {
    return static_cast<int>(std::lround(std::clamp(value, -1000000.0, 1000000.0)));
}

double angle(double value) {
    double normalized = std::fmod(value, 360.0);
    return normalized < 0 ? normalized + 360.0 : normalized;
}

double wrapped(double value, int size) {
    double remainder = std::fmod(value, double(size));
    return remainder < 0 ? remainder + size : remainder;
}

void paint_image(HDC dc, ImageState& image, RECT rect, int mode) {
    if (!image.valid() || rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    const int w = rect.right - rect.left, h = rect.bottom - rect.top;
    const int iw = image.width(), ih = image.height();
    if (iw <= 0 || ih <= 0)
        return;
    if (mode == 0) {
        image.paint(dc, rect.left, rect.top, w, h);
        return;
    }
    const int saved = SaveDC(dc);
    if (!saved)
        return;
    IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
    if (mode == 1) {
        image.paint(dc, rect.left + (w - iw) / 2, rect.top + (h - ih) / 2, iw, ih);
    } else {
        RECT clip{};
        if (GetClipBox(dc, &clip) > NULLREGION) {
            const int x0 = rect.left + ((clip.left - rect.left) / iw) * iw;
            const int y0 = rect.top + ((clip.top - rect.top) / ih) * ih;
            for (int y = y0; y < clip.bottom; y += ih)
                for (int x = x0; x < clip.right; x += iw)
                    image.paint(dc, x, y, iw, ih);
        }
    }
    RestoreDC(dc, saved);
}

class Logo final : public native::Unit {
public:
    Logo() : Unit({0, 0, 200, 160, std::string{}, TRUE, FALSE, 0,
                   0, 0xFFFFFF, 0, 1, 0, edk::bytes{}, 0, 1, edk::bytes{}, 0, 0, 0}) {}

    LPCWSTR window_class() const override { return WC_STATICW; }
    DWORD style() override { return SS_NOTIFY; }
    void apply(int property) override;
    void snapshot(int property) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    native::Reply message(UINT, WPARAM, LPARAM) override;
    bool enabled(int property) override;

    Turtle& turtle() { return turtles[active]; }
    void run(LogoCommand, abi::mdata_inf&, const native::Arguments&);

private:
    Canvas canvas;
    std::array<Turtle, turtle_count + 1> turtles;
    std::unique_ptr<ImageState> background;
    std::string font_face{"Arial"};
    FontValue label_font{nullptr, 10, 0, 0, 0, 0, 0};
    int active{}, highest{};
    unsigned animation_frame{};

    void notify_paint() { InvalidateRect(window, nullptr, FALSE); }
    bool resize_canvas();
    void erase_canvas(Canvas& target);
    void clear() { if (resize_canvas()) erase_canvas(canvas); }
    void reset_turtles();
    void draw_cursor(HDC dc, Turtle& turtle);
    void paint(HDC dc);
    void line(Point from, Point to);
    void move(Point target);
    Point screen(Point point) const { return {canvas.width / 2 + point.x, canvas.height / 2 - point.y}; }
    Point logical(Point point) const { return {point.x - canvas.width / 2, canvas.height / 2 - point.y}; }
    COLORREF background_ink() { return static_cast<COLORREF>(num(background_color)) & 0xffffff; }
    COLORREF ink() { return turtle().erase ? background_ink() : static_cast<COLORREF>(num(pen_color)) & 0xffffff; }
    void position_turtle(int index, bool activate);
    void shape(double radius_x, double radius_y, bool ellipse, bool filled);
    void write_label(std::string_view text);
    void save_font(abi::mdata_inf& result);
    bool load_image(const native::Arguments& args);
};

void Logo::erase_canvas(Canvas& target) {
    const RECT rect{0, 0, target.width, target.height};
    SetDCBrushColor(target.dc, background_ink());
    FillRect(target.dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (background)
        paint_image(target.dc, *background, rect, num(background_style));
}

bool Logo::resize_canvas() {
    RECT rect{};
    GetClientRect(window, &rect);
    if (rect.right <= 0 || rect.bottom <= 0)
        return false;
    if (canvas.dc && rect.right == canvas.width && rect.bottom == canvas.height)
        return true;

    Canvas next;
    HDC window_dc = GetDC(window);
    if (!window_dc)
        return false;
    next.dc = CreateCompatibleDC(window_dc);
    next.bitmap = CreateCompatibleBitmap(window_dc, rect.right, rect.bottom);
    ReleaseDC(window, window_dc);
    if (!next.dc || !next.bitmap)
        return false;
    next.previous = SelectObject(next.dc, next.bitmap);
    if (!next.previous || next.previous == HGDI_ERROR)
        return false;
    next.width = rect.right;
    next.height = rect.bottom;
    erase_canvas(next);
    if (canvas.dc) {
        BitBlt(next.dc, next.width / 2 - canvas.width / 2, next.height / 2 - canvas.height / 2,
               canvas.width, canvas.height, canvas.dc, 0, 0, SRCCOPY);
    }
    canvas.swap(next);
    return true;
}

void Logo::archive(edk::archive_reader* in, edk::archive_writer* out) {
    if (!in) {
        *out << 6;
        fields(nullptr, out, {pen_color, background_color, fill_color, pen_size, draw_mode, background_style, interval});
        for (const auto& t : turtles) *out << t.frame;
        for (const auto& t : turtles) *out << t.group;
        *out << edk::bytes_view(blob(background_image));
        for (const auto& t : turtles) *out << edk::bytes_view(t.images);
        return;
    }
    *in >> version;
    if (version == 7)
        return;
    if (version < 1 || version > 6)
        throw edk::archive_error("未知的 Logo 组件属性版本");
    fields(in, nullptr, {pen_color, background_color, fill_color, pen_size});
    if (version >= 2) fields(in, nullptr, {draw_mode});
    if (version >= 3) fields(in, nullptr, {background_style});
    if (version < 4)
        return;
    if (version == 4) {
        *in >> turtles.back().frame >> num(interval) >> turtles.front().frame >> blob(background_image);
        return;
    }
    *in >> num(interval);
    const int count = version == 5 ? turtle_count : static_cast<int>(turtles.size());
    if (version == 5)
        *in >> turtles.front().frame;
    else
        for (auto& t : turtles) *in >> t.frame;
    for (int i = 0; i < count; ++i) *in >> turtles[i].group;
    *in >> blob(background_image);
    for (int i = 0; i < count; ++i) *in >> turtles[i].images;
}

void Logo::position_turtle(int index, bool activate) {
    if (index < 0 || index >= turtle_count)
        return;
    active = index;
    num(current_turtle) = index;
    if (activate)
        highest = std::max(highest, index);
}

void Logo::reset_turtles() {
    active = highest = num(current_turtle) = 0;
    for (auto& t : turtles) {
        t.position = {};
        t.heading = 0;
    }
}

void Logo::snapshot(int property) {
    switch (property) {
    case sprite_group: num(property) = turtle().group; break;
    case sprite_index: num(property) = turtle().frame; break;
    case sprite_images: blob(property) = turtle().images; break;
    case current_turtle: num(property) = active; break;
    }
}

bool Logo::enabled(int property) {
    switch (property) {
    case background_style: return !blob(background_image).empty();
    case sprite_images: return turtle().group == 0;
    case sprite_index: return num(interval) == 0;
    default: return true;
    }
}

void Logo::apply(int property) {
    switch (property) {
    case -1:
        for (auto& t : turtles)
            t.icons.load(t.images);
        [[fallthrough]];
    case background_image:
        background = blob(background_image).empty() ? nullptr : std::make_unique<ImageState>(blob(background_image));
        clear();
        if (property != -1) break;
        [[fallthrough]];
    case interval:
        KillTimer(window, 1);
        animation_frame = 0;
        if (num(interval) > 0)
            SetTimer(window, 1, static_cast<UINT>(num(interval)), nullptr);
        break;
    case background_color:
    case background_style:
        clear();
        break;
    case draw_mode:
        num(draw_mode) = std::clamp(num(draw_mode), 0, 2);
        if (num(draw_mode) == 1) {
            clear();
            reset_turtles();
        }
        break;
    case sprite_group:
        turtle().group = std::clamp(num(sprite_group), 0, 10);
        break;
    case sprite_images:
        turtle().images = blob(sprite_images);
        turtle().icons.load(turtle().images);
        break;
    case sprite_index:
        turtle().frame = std::max(0, num(sprite_index));
        break;
    case current_turtle:
        position_turtle(num(current_turtle), !id.design);
        break;
    }
    notify_paint();
}

void Logo::draw_cursor(HDC dc, Turtle& t) {
    if (!t.visible)
        return;
    const Point p = screen(t.position);
    const int frame = num(interval) > 0 ? static_cast<int>(animation_frame % INT_MAX) : std::max(0, t.frame);
    if (t.group == 0 && t.icons.handle) {
        const SIZE size = t.icons.size();
        const int count = ImageList_GetImageCount(t.icons.handle);
        if (count > 0)
            t.icons.draw(dc, frame % count, pixel(p.x - size.cx / 2), pixel(p.y - size.cy / 2));
        return;
    }

    // 内置图标使用独立绘制的海龟和方向标记。
    constexpr COLORREF colors[] = {RGB(31, 131, 65), RGB(31, 131, 65), RGB(145, 69, 190), RGB(76, 91, 50),
        RGB(197, 47, 50), RGB(33, 111, 189), RGB(224, 103, 33), RGB(98, 101, 111),
        RGB(43, 85, 175), RGB(176, 44, 53), RGB(221, 139, 25)};
    const int group = std::clamp(t.group, 0, 10);
    const double sin_a = std::sin(t.heading * radians), cos_a = std::cos(t.heading * radians);
    auto point = [&](double side, double forward) -> POINT {
        return {pixel(p.x + side * cos_a + forward * sin_a), pixel(p.y + side * sin_a - forward * cos_a)};
    };
    const auto color = colors[group];
    SelectedObject pen(dc, GetStockObject(DC_PEN));
    SelectedObject brush(dc, GetStockObject(DC_BRUSH));
    SetDCPenColor(dc, RGB(28, 43, 42));
    SetDCBrushColor(dc, color);
    const auto polygon = [&](std::initializer_list<Point> path) {
        POINT points[12]{};
        size_t index = 0;
        for (const auto v : path)
            points[index++] = point(v.x, v.y);
        Polygon(dc, points, static_cast<int>(index));
    };
    const auto spot = [&](double side, double forward, int radius) {
        const POINT at = point(side, forward);
        Ellipse(dc, at.x - radius, at.y - radius, at.x + radius + 1, at.y + radius + 1);
    };
    const double sway = frame % 2;
    switch (group) {
    case 2:
        polygon({{0, 4}, {-9 + sway, 9}, {-11 + sway, 0}, {-6, -6}, {0, -2},
                 {6, -6}, {11 - sway, 0}, {9 - sway, 9}});
        spot(0, 5, 2);
        break;
    case 3:
        polygon({{-8, -8}, {-8, 7}, {8, 7}, {8, -8}});
        spot(0, 0, 4);
        polygon({{-1, 0}, {-1, 11}, {1, 11}, {1, 0}});
        break;
    case 4: case 5:
        polygon({{0, 12}, {3, 2}, {11, -2}, {11, -5}, {3, -3}, {3, -7},
                 {6, -9}, {-6, -9}, {-3, -7}, {-3, -3}, {-11, -5}, {-11, -2},});
        break;
    case 6:
        polygon({{-7, -9}, {-7, 6}, {-4, 10}, {4, 10}, {7, 6}, {7, -9}});
        polygon({{-5, 1}, {-4, 6}, {4, 6}, {5, 1}});
        break;
    case 7: case 8:
        polygon({{-7, -6}, {-7, 3}, {7, 3}, {7, -6}});
        polygon({{-4, 4}, {-4, 9}, {4, 9}, {4, 4}});
        spot(-4, -8 - sway, 2);
        spot(4, -8 + sway, 2);
        break;
    case 9:
        spot(0, 0, 7);
        SetDCBrushColor(dc, RGB(39, 31, 33));
        spot(0, 7, 3);
        spot(-3, 0, 1);
        spot(3, 0, 1);
        break;
    case 10:
        spot(0, 3 + sway, 7);
        polygon({{-2, -3 + sway}, {0, -9}, {2, -3 + sway}});
        break;
    default:
        spot(0, 0, 6);
        spot(-6, 2 + sway, 2);
        spot(6, 2 - sway, 2);
        spot(-5, -4 - sway, 2);
        spot(5, -4 + sway, 2);
        const POINT head = point(0, 9);
        Ellipse(dc, head.x - 3, head.y - 3, head.x + 4, head.y + 4);
        break;
    }
}

native::Reply Logo::message(UINT message, WPARAM param, LPARAM) {
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_SIZE) {
        resize_canvas();
        notify_paint();
    }
    if (message == WM_TIMER && param == 1) {
        ++animation_frame;
        notify_paint();
        return 0;
    }
    if (message == WM_PRINTCLIENT) {
        paint(reinterpret_cast<HDC>(param));
        return 0;
    }
    if (message != WM_PAINT)
        return {};
    PAINTSTRUCT state{};
    paint(BeginPaint(window, &state));
    EndPaint(window, &state);
    return 0;
}

void Logo::paint(HDC dc) {
    if (resize_canvas()) {
        BitBlt(dc, 0, 0, canvas.width, canvas.height, canvas.dc, 0, 0, SRCCOPY);
        if (id.design)
            draw_cursor(dc, turtle());
        else
            for (int i = 0; i <= highest; ++i) draw_cursor(dc, turtles[i]);
    }
}

void Logo::line(Point from, Point to) {
    if (!turtle().pen_down)
        return;
    HPEN pen = CreatePen(PS_SOLID, std::clamp(num(pen_size), 1, 65535), ink());
    if (!pen)
        return;
    {
        SelectedObject selected(canvas.dc, pen);
        MoveToEx(canvas.dc, pixel(from.x), pixel(from.y), nullptr);
        LineTo(canvas.dc, pixel(to.x), pixel(to.y));
    }
    DeleteObject(pen);
}

void Logo::move(Point target) {
    if (!std::isfinite(target.x) || !std::isfinite(target.y) || !resize_canvas())
        return;
    Point from = screen(turtle().position), to = screen(target);
    if (num(draw_mode) == 2) {
        line(from, to);
        turtle().position = target;
        return;
    }

    const bool wrap = num(draw_mode) == 1;
    const double width = canvas.width, height = canvas.height;
    Point delta{to.x - from.x, to.y - from.y};
    if (wrap) {
        from = {wrapped(from.x, canvas.width), wrapped(from.y, canvas.height)};
    } else {
        from = {std::clamp(from.x, 0.0, width - 1), std::clamp(from.y, 0.0, height - 1)};
        delta = {to.x - from.x, to.y - from.y};
    }
    to = {from.x + delta.x, from.y + delta.y};
    const double right = wrap ? width : width - 1, bottom = wrap ? height : height - 1;

    // ponytail: 超长环绕移动限制绘制段数，最终坐标仍按完整位移计算。
    // 需要绘制全部笔迹时，可将后续线段分批交给窗口消息处理。
    constexpr int max_segments = 16384;
    for (int segment = 0; segment < max_segments; ++segment) {
        const double tx = delta.x > 0 ? (right - from.x) / delta.x :
                          delta.x < 0 ? -from.x / delta.x : 2;
        const double ty = delta.y > 0 ? (bottom - from.y) / delta.y :
                          delta.y < 0 ? -from.y / delta.y : 2;
        const double fraction = std::clamp(std::min(tx, ty), 0.0, 1.0);
        const Point end{from.x + delta.x * fraction, from.y + delta.y * fraction};
        line(from, end);
        if (fraction == 1 || !wrap) {
            if (wrap)
                turtle().position = logical({wrapped(end.x, canvas.width), wrapped(end.y, canvas.height)});
            else
                turtle().position = logical(end);
            return;
        }
        from = end;
        if (tx <= ty) from.x = delta.x > 0 ? 0 : width;
        if (ty <= tx) from.y = delta.y > 0 ? 0 : height;
        delta.x *= 1 - fraction;
        delta.y *= 1 - fraction;
    }
    turtle().position = logical({wrapped(to.x, canvas.width), wrapped(to.y, canvas.height)});
}

void Logo::shape(double rx, double ry, bool ellipse, bool filled) {
    if (!std::isfinite(rx) || !std::isfinite(ry) || rx <= 0 || ry <= 0 || !resize_canvas())
        return;
    auto center = screen(turtle().position);
    const auto fill = turtle().erase ? background_ink() : static_cast<COLORREF>(num(fill_color)) & 0xffffff;
    HPEN pen = CreatePen(PS_SOLID, filled ? 1 : std::clamp(num(pen_size), 1, 65535), ink());
    if (!pen)
        return;
    const int saved = SaveDC(canvas.dc);
    if (saved && turtle().heading != 0 && SetGraphicsMode(canvas.dc, GM_ADVANCED)) {
        const auto c = static_cast<FLOAT>(std::cos(turtle().heading * radians));
        const auto s = static_cast<FLOAT>(std::sin(turtle().heading * radians));
        const XFORM rotation{c, s, -s, c, static_cast<FLOAT>(center.x), static_cast<FLOAT>(center.y)};
        if (SetWorldTransform(canvas.dc, &rotation))
            center = {};
    }
    {
        SelectedObject selected_pen(canvas.dc, filled && !ellipse ? GetStockObject(NULL_PEN) : pen);
        SelectedObject brush(canvas.dc, GetStockObject(filled ? DC_BRUSH : NULL_BRUSH));
        SetDCBrushColor(canvas.dc, fill);
        (ellipse ? Ellipse : Rectangle)(canvas.dc, pixel(center.x - rx), pixel(center.y - ry),
                                       pixel(center.x + rx) + 1, pixel(center.y + ry) + 1);
    }
    if (saved)
        RestoreDC(canvas.dc, saved);
    DeleteObject(pen);
}

void Logo::write_label(std::string_view text) {
    auto wide = edk::os::to_wide(text);
    if (wide.empty() || wide.size() > INT_MAX || !resize_canvas())
        return;
    LOGFONTW font{};
    font.lfHeight = -MulDiv(std::clamp(label_font.point, 1, 1000), GetDeviceCaps(canvas.dc, LOGPIXELSY), 72);
    font.lfEscapement = font.lfOrientation = pixel(-turtle().heading * 10);
    font.lfWeight = label_font.bold ? FW_BOLD : FW_NORMAL;
    font.lfItalic = label_font.italic != 0;
    font.lfUnderline = label_font.underline != 0;
    font.lfStrikeOut = label_font.strike_out != 0;
    font.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(font.lfFaceName, edk::os::to_wide(font_face).c_str(), _TRUNCATE);
    HFONT handle = CreateFontIndirectW(&font);
    if (!handle)
        return;
    {
        SelectedObject select(canvas.dc, handle);
        const auto p = screen(turtle().position);
        SetBkMode(canvas.dc, TRANSPARENT);
        SetTextColor(canvas.dc, ink());
        TextOutW(canvas.dc, pixel(p.x), pixel(p.y), wide.data(), static_cast<int>(wide.size()));
    }
    DeleteObject(handle);
}

void Logo::save_font(abi::mdata_inf& result) {
    auto* value = static_cast<FontValue*>(edk::host::alloc(sizeof(FontValue)));
    if (!value)
        return;
    *value = label_font;
    value->face = edk::host::clone_text(font_face);
    if (!value->face) {
        edk::host::free(value);
        return;
    }
    value->angle = pixel(turtle().heading);
    result.m_pCompoundData = value;
}

bool Logo::load_image(const native::Arguments& args) {
    if (!args.has(1))
        return false;
    edk::bytes contents;
    edk::bytes_view data;
    if (args.data[1].m_dtDataType == abi::sdt_bin) {
        data = args.bytes(1);
    } else if (args.data[1].m_dtDataType == abi::sdt_text) {
        std::ifstream input(std::filesystem::path(edk::os::to_wide(args.text(1))), std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size <= 0 || size > UINT_MAX)
            return false;
        contents.resize(static_cast<size_t>(size));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(&contents[0]), static_cast<std::streamsize>(size)))
            return false;
        data = contents;
    } else {
        return false;
    }
    ImageState image(data);
    if (!image.valid() || !resize_canvas())
        return false;
    auto p = screen({double(args.integer(2)), double(args.integer(3))});
    const LONG w = args.integer(4, image.width()), h = args.integer(5, image.height());
    if (w <= 0 || h <= 0 || w > INT_MAX / 2 || h > INT_MAX / 2)
        return false;
    const LONG x = pixel(p.x), y = pixel(p.y);
    paint_image(canvas.dc, image, {x, y, x + w, y + h}, std::clamp(args.integer(6), 0, 2));
    return true;
}

void Logo::run(LogoCommand command, abi::mdata_inf& result, const native::Arguments& args) {
    using enum LogoCommand;
    auto number = [&](int i) { return args.has(i) ? args.data[i].m_double : 0.0; };
    auto& t = this->turtle();
    switch (command) {
    case drawmode:
    case setturtle2:
        return; // 原版保留的两个隐藏命令槽。
    case forward:
    case back: {
        const double steps = command == back ? -number(1) : number(1);
        const double heading = t.heading * radians;
        move({t.position.x + std::sin(heading) * steps, t.position.y + std::cos(heading) * steps});
        break;
    }
    case left:
    case right:
    case setheading:
        if (std::isfinite(number(1))) {
            const double turn = angle(number(1));
            t.heading = command == setheading ? turn : angle(t.heading + (command == left ? -turn : turn));
        }
        break;
    case pendown: t.pen_down = true; break;
    case penup: t.pen_down = false; break;
    case clearscreen:
        clear();
        reset_turtles();
        break;
    case home:
        move({});
        t.heading = 0;
        break;
    case penerase: t.erase = args.has(1) && args.data[1].m_bool; break;
    case fill:
        if (resize_canvas()) {
            const auto p = screen(t.position);
            const auto match = GetPixel(canvas.dc, pixel(p.x), pixel(p.y));
            if (match != CLR_INVALID) {
                SelectedObject brush(canvas.dc, GetStockObject(DC_BRUSH));
                SetDCBrushColor(canvas.dc, static_cast<COLORREF>(num(fill_color)) & 0xffffff);
                ExtFloodFill(canvas.dc, pixel(p.x), pixel(p.y), match, FLOODFILLSURFACE);
            }
        }
        break;
    case setx: move({number(1), t.position.y}); break;
    case sety: move({t.position.x, number(1)}); break;
    case setxy: move({number(1), number(2)}); break;
    case ellipse: case ellipsesolid: shape(number(1), number(2), true, command == ellipsesolid); break;
    case rectangle: case rectanglesolid: shape(number(2) / 2, number(1) / 2, false, command == rectanglesolid); break;
    case circle: case circlesolid: shape(number(1), number(1), true, command == circlesolid); break;
    case showturtle: t.visible = true; break;
    case hideturtle: t.visible = false; break;
    case xcor: result.m_double = t.position.x; return;
    case ycor: result.m_double = t.position.y; return;
    case getxy: {
        struct Positions { std::int32_t dimensions, count; double x, y; };
        auto* data = static_cast<Positions*>(edk::host::alloc(sizeof(Positions)));
        if (data)
            *data = {1, 2, t.position.x, t.position.y};
        result.m_pAryData = data;
        return;
    }
    case heading: result.m_double = t.heading; return;
    case towards: {
        const double dx = number(1) - t.position.x, dy = number(2) - t.position.y;
        result.m_double = !std::isfinite(dx) || !std::isfinite(dy) ? 0 : angle(std::atan2(dx, dy) / radians);
        return;
    }
    case setturtle: position_turtle(args.integer(1), true); break;
    case turtle: result.m_int = active; return;
    case turtles: result.m_int = highest + 1; return;
    case label: write_label(args.text(1)); break;
    case setfont:
        if (args.has(1) && args.data[1].m_pCompoundData) {
            const auto& font = *static_cast<const FontValue*>(args.data[1].m_pCompoundData);
            font_face = font.face ? font.face : "";
            label_font = font;
            label_font.face = nullptr;
            result.m_int = 1;
        }
        return;
    case getfont: save_font(result); return;
    case loadpic: result.m_bool = load_image(args); break;
    case getturtleshown: {
        const int index = args.integer(1, active);
        result.m_bool = index >= 0 && index <= highest && this->turtles[index].visible;
        return;
    }
    case get_color:
        result.m_int = static_cast<int>(CLR_INVALID);
        if (std::isfinite(number(1)) && std::isfinite(number(2)) && resize_canvas()) {
            const auto p = screen({number(1), number(2)});
            result.m_int = static_cast<int>(GetPixel(canvas.dc, pixel(p.x), pixel(p.y)));
        }
        return;
    }
    notify_paint();
}
} // namespace

abi::hunit_t EDK_WINAPI Type0::ELogoPanel_logo_CreateUnit(
    abi::byte_t* propertyData, std::int32_t propertySize, abi::dword_t style, abi::handle_t parent,
    std::uint32_t id, abi::handle_t, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
    abi::dword_t formId, abi::dword_t unitId, abi::handle_t, abi::bool_t designMode) {
    return native::create(native::make<Logo>, propertyData, propertySize, style, static_cast<HWND>(parent),
                          id, x, y, width, height, formId, unitId, designMode != FALSE);
}

abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) {
    switch (id) {
    case abi::InterfaceId::GetPropertyData:
        return reinterpret_cast<abi::pfn_interface_t>(&get_property);
    case abi::InterfaceId::NotifyPropertyChanged:
        return reinterpret_cast<abi::pfn_interface_t>(&set_property);
    case abi::InterfaceId::PropertyUpdateUi:
        return reinterpret_cast<abi::pfn_interface_t>(&property_enabled);
    default:
        break;
    }
    return native::interface_for(id, ELogoPanel_logo_CreateUnit,
                                  reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<Logo>));
}

void execute_logo(LogoCommand command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    abi::mdata_inf discarded{};
    if (!result)
        result = &discarded;
    *result = {};
    try {
        const native::Arguments arguments{args, argc};
        if (auto logo = arguments.unit<Logo>())
            logo->run(command, *result, arguments);
    } catch (const std::exception& error) {
        edk::host::report_error(error.what());
    }
}
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI elogopanel_GetInterface_logo(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
