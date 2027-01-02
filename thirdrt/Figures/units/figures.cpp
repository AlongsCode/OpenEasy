#include "figures_internal.hpp"

#include <array>
#include <fstream>
#include <numbers>
#include <windowsx.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

namespace support_components {

namespace detail {

void set_picture(Shape& shape, edk::bytes_view bytes) {
    native::ImageState image(bytes);
    if (!image.valid()) return;
    auto picture = std::make_shared<Picture>();
    picture->width = image.width();
    picture->height = image.height();
    picture->bitmap = image.copy_bitmap(shape.fill_back);
    if (!picture->bitmap) return;
    shape.image_data = edk::bytes(bytes.data(), bytes.size());
    shape.picture = std::move(picture);
}

bool assign_picture(Shape& shape, const Arguments& args) {
    shape.image_placement = std::clamp(args.integer(1, shape.image_placement), 0, 12);
    if (!args.has(2)) return true;
    if (args.data[2].m_dtDataType == abi::sdt_bin) {
        set_picture(shape, args.bytes(2));
        return true;
    }
    if (args.data[2].m_dtDataType != abi::sdt_text) return false;
    std::ifstream file(edk::os::to_path(args.text(2)), std::ios::binary | std::ios::ate);
    if (const auto size = file.tellg(); size > 0 && size <= 32 * 1024 * 1024) {
        edk::bytes data(static_cast<std::size_t>(size));
        file.seekg(0);
        if (file.read(reinterpret_cast<char*>(data.mutable_data()), size)) set_picture(shape, data);
    }
    return true;
}

XFORM shape_transform(RECT r, int angle, bool flip_horizontal, bool flip_vertical) {
    const double radians = (angle % 3600) * (std::numbers::pi / 1800);
    const double sine = std::sin(radians), cosine = std::cos(radians);
    const double x = (r.left + r.right) / 2.0, y = (r.top + r.bottom) / 2.0;
    const double sx = flip_horizontal ? -1 : 1, sy = flip_vertical ? -1 : 1;
    return {static_cast<FLOAT>(sx * cosine), static_cast<FLOAT>(sx * sine),
            static_cast<FLOAT>(-sy * sine), static_cast<FLOAT>(sy * cosine),
            static_cast<FLOAT>(x - sx * cosine * x + sy * sine * y),
            static_cast<FLOAT>(y - sx * sine * x - sy * cosine * y)};
}

POINT transform_point(POINT point, const XFORM& transform) {
    return {std::lround(point.x * transform.eM11 + point.y * transform.eM21 + transform.eDx),
            std::lround(point.x * transform.eM12 + point.y * transform.eM22 + transform.eDy)};
}

RECT child_rectangle(const Shape& group, RECT bounds, RECT child) {
    const RECT source = group.original_group_bounds;
    const LONG width = std::max(1L, source.right - source.left);
    const LONG height = std::max(1L, source.bottom - source.top);
    const auto x = [&](LONG value) { return bounds.left + MulDiv(value - source.left, bounds.right - bounds.left, width); };
    const auto y = [&](LONG value) { return bounds.top + MulDiv(value - source.top, bounds.bottom - bounds.top, height); };
    return {x(child.left), y(child.top), x(child.right), y(child.bottom)};
}

namespace {

HBRUSH make_pattern(int pattern, COLORREF color, COLORREF background) {
    constexpr std::array<int, 6> common{2, 4, 5, 3, 0, 1};
    if (pattern < 0 || pattern > 53) return CreateSolidBrush(color);
    const auto session = native::image_detail::acquire_session();
    if (!session->token) return CreateSolidBrush(color);
    const Gdiplus::Color foreground(255, GetRValue(color), GetGValue(color), GetBValue(color));
    const Gdiplus::Color back(255, GetRValue(background), GetGValue(background), GetBValue(background));
    const int index = pattern < static_cast<int>(common.size()) ? common[pattern] : pattern;
    Gdiplus::Bitmap tile(16, 16);
    {
        Gdiplus::Graphics graphics(&tile);
        Gdiplus::HatchBrush brush(static_cast<Gdiplus::HatchStyle>(index), foreground, back);
        graphics.FillRectangle(&brush, 0, 0, 16, 16);
    }
    HBITMAP bitmap{};
    if (tile.GetHBITMAP(back, &bitmap) != Gdiplus::Ok || !bitmap) return CreateSolidBrush(color);
    const auto brush = CreatePatternBrush(bitmap);
    DeleteObject(bitmap);
    return brush;
}

void paint_picture(HDC dc, RECT r, const Shape& s) {
    const auto& image = *s.picture;
    int w = image.width, h = image.height;
    const int area_width = r.right - r.left, area_height = r.bottom - r.top;
    if (w <= 0 || h <= 0 || area_width <= 0 || area_height <= 0) return;
    const auto source = CreateCompatibleDC(dc);
    if (!source) return;
    const auto previous = SelectObject(source, image.bitmap);
    SetStretchBltMode(dc, COLORONCOLOR);
    const auto paint = [&](int x, int y, int width, int height) {
        StretchBlt(dc, x, y, width, height, source, 0, 0, image.width, image.height, SRCCOPY);
    };
    if (s.image_placement == 0) {
        paint(r.left, r.top, area_width, area_height);
    } else if (s.image_placement >= 10) {
        if (s.image_placement != 10) {
            const double scale = std::min(static_cast<double>(area_width) / w, static_cast<double>(area_height) / h);
            w = std::max(1, static_cast<int>(w * scale));
            h = std::max(1, static_cast<int>(h * scale));
        }
        if (s.image_placement == 12)
            paint(r.left + (area_width - w) / 2, r.top + (area_height - h) / 2, w, h);
        else {
            RECT visible{};
            GetClipBox(dc, &visible);
            if (IntersectRect(&visible, &visible, &r)) {
                const int left = r.left + (visible.left - r.left) / w * w;
                const int top = r.top + (visible.top - r.top) / h * h;
                for (int y = top; y < visible.bottom; y += h)
                    for (int x = left; x < visible.right; x += w) paint(x, y, w, h);
            }
        }
    } else {
        const int alignment = s.image_placement - 1;
        paint(r.left + (area_width - w) * (alignment % 3) / 2,
              r.top + (area_height - h) * (alignment / 3) / 2, w, h);
    }
    SelectObject(source, previous);
    DeleteDC(source);
}

} // namespace

void paint_shape(HDC dc, RECT r, const Shape& s, bool selection) {
    const LONG w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;
    const auto text = edk::os::to_wide(s.text);
    const bool rotated = s.angle % 3600 != 0;
    const bool flipped = s.flip_horizontal || s.flip_vertical;
    const int saved = SaveDC(dc);
    if (!saved) return;
    if (rotated || flipped) SetGraphicsMode(dc, GM_ADVANCED);
    if (rotated) {
        const auto transform = shape_transform(r, s.angle);
        ModifyWorldTransform(dc, &transform, MWT_LEFTMULTIPLY);
    }
    const int before_mirror = flipped ? SaveDC(dc) : 0;
    if (before_mirror) {
        const auto mirror = shape_transform(r, 0, s.flip_horizontal, s.flip_vertical);
        ModifyWorldTransform(dc, &mirror, MWT_LEFTMULTIPLY);
    }

    if (!s.children.empty()) {
        for (const auto& child : s.children)
            if (!child->deleted) paint_shape(dc, child_rectangle(s, r, child->bounds), *child, false);
    } else {
        const auto outline = s.type == 0 ? s.outline : figure_paths::builtin(s.type);
        const bool open = s.type == 2 || s.type == 25 || s.type == 28 || s.type >= 78;
        const auto path = [&](RECT area) {
            if (!BeginPath(dc)) return false;
            figure_paths::emit(dc, area, outline, !open);
            return EndPath(dc) != FALSE;
        };
        if (!outline.empty()) {
            if (s.shadow_direction >= 1 && s.shadow_direction <= 8 && s.shadow_width > 0) {
                constexpr POINT directions[]{{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}};
                const auto d = directions[s.shadow_direction - 1];
                const int size = std::max(1, MulDiv(s.shadow_width, GetDeviceCaps(dc, LOGPIXELSY), 72));
                RECT shadow = r;
                OffsetRect(&shadow, size * d.x, size * d.y);
                const auto shadow_brush = CreateSolidBrush(s.shadow_color);
                const auto shadow_pen = CreatePen(PS_SOLID, 1, s.shadow_color);
                const auto old_brush = SelectObject(dc, shadow_brush);
                const auto old_pen = SelectObject(dc, shadow_pen);
                if (path(shadow)) StrokeAndFillPath(dc);
                SelectObject(dc, old_pen);
                SelectObject(dc, old_brush);
                if (shadow_pen) DeleteObject(shadow_pen);
                if (shadow_brush) DeleteObject(shadow_brush);
            }
            if (s.fill_type == 3 && s.picture && !open) {
                const int saved_clip = SaveDC(dc);
                if (saved_clip) {
                    if (path(r) && SelectClipPath(dc, RGN_AND)) paint_picture(dc, r, s);
                    RestoreDC(dc, saved_clip);
                }
            }
            constexpr int styles[]{PS_NULL, PS_SOLID, PS_SOLID, PS_DASH, PS_DOT, PS_DASHDOT, PS_DASHDOTDOT};
            const auto pen = CreatePen(styles[s.line_type], s.line_type >= 3 ? 1 : MulDiv(s.line_width, 96, 72), s.line);
            HBRUSH brush{};
            if (!open && s.fill_type < 2) brush = CreateSolidBrush(s.fill);
            if (!open && s.fill_type == 2) brush = make_pattern(s.fill_pattern, s.fill, s.fill_back);
            const auto old_pen = SelectObject(dc, pen ? pen : GetStockObject(BLACK_PEN));
            const auto old_brush = SelectObject(dc, brush ? brush : GetStockObject(NULL_BRUSH));
            if (path(r)) {
                if (brush) StrokeAndFillPath(dc);
                else StrokePath(dc);
            }
            SelectObject(dc, old_pen);
            SelectObject(dc, old_brush);
            if (pen) DeleteObject(pen);
            if (brush) DeleteObject(brush);
        }
    }

    if (before_mirror) RestoreDC(dc, before_mirror);
    if (!text.empty()) {
        LOGFONTW request{};
        request.lfHeight = -MulDiv(std::clamp(s.font_points, 1, 300), GetDeviceCaps(dc, LOGPIXELSY), 72);
        request.lfWeight = s.bold ? FW_BOLD : FW_NORMAL;
        request.lfItalic = s.italic;
        request.lfUnderline = s.underline;
        request.lfStrikeOut = s.strike;
        request.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(request.lfFaceName, s.font_face.c_str(), _TRUNCATE);
        const auto font = CreateFontIndirectW(&request);
        const auto old_font = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, s.text_color);
        RECT label = r;
        InflateRect(&label, -4, -2);
        const UINT align = s.horizontal == 1 ? DT_LEFT : s.horizontal == 3 ? DT_RIGHT : DT_CENTER;
        RECT extent = label;
        DrawTextW(dc, text.c_str(), -1, &extent, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        const LONG spare = std::max(0L, (label.bottom - label.top) - (extent.bottom - extent.top));
        if (s.vertical != 1) label.top += s.vertical == 3 ? spare : spare / 2;
        DrawTextW(dc, text.c_str(), -1, &label, align | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old_font);
        if (font) DeleteObject(font);
    }
    if (selection) {
        const auto handle = CreateSolidBrush(RGB(23, 100, 166));
        FrameRect(dc, &r, handle);
        for (LONG cx : {r.left, r.right - 1}) for (LONG cy : {r.top, r.bottom - 1}) {
            const RECT mark{cx - 2, cy - 2, cx + 3, cy + 3};
            FillRect(dc, &mark, handle);
        }
        DeleteObject(handle);
    }
    RestoreDC(dc, saved);
}

LPCWSTR figure_class_name() {
    constexpr auto name = L"EasyToolchain.Figures.Canvas";
    static const bool registered = [] {
        WNDCLASSW info{};
        info.style = CS_DBLCLKS;
        info.lpfnWndProc = DefWindowProcW;
        info.hInstance = GetModuleHandleW(nullptr);
        info.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        info.lpszClassName = L"EasyToolchain.Figures.Canvas";
        return RegisterClassW(&info) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    return registered ? name : L"STATIC";
}

FigureWindow::FigureWindow()
    : Unit({0, 0, 0, 0, std::string{}, 1, 0, 0,
            0, 0, 1, 0, int(RGB(255, 255, 255)), 3, 0, 100, 1, 1, 1}) {
    version = 1;
    documents.front().name = edk::os::from_wide(L"文档 1");
}

void FigureWindow::reset_interaction() {
    end_edit(true);
    hovered.reset();
    dragging.reset();
    if (GetCapture() == window) ReleaseCapture();
}

ShapePtr FigureWindow::hit(POINT point) {
    for (const auto& s : shapes() | std::views::reverse) {
        if (s->deleted) continue;
        const RECT r = screen(s->bounds);
        const POINT local = s->angle % 3600
            ? transform_point(point, shape_transform(r, -(s->angle % 3600))) : point;
        if (PtInRect(&r, local)) return s;
    }
    return {};
}

void FigureWindow::jump(std::string_view link) {
    const auto found = std::ranges::find(documents, link, &Document::name);
    num(doc_index) = link.empty() || found == documents.end() ? -1 : static_cast<int>(found - documents.begin());
    apply(doc_index);
}

void FigureWindow::archive(edk::archive_reader* in, edk::archive_writer* out) {
    archive_version(in, out, 1);
    fields(in, out, {background, border, allow_scroll, zoom, allow_edit, allow_text_edit, allow_menu});
}

bool FigureWindow::enabled(int property) {
    return property != doc_count && property != shape_count &&
           property != doc_properties && property != allow_scroll;
}

void FigureWindow::snapshot(int property) {
    if (property == doc_count) num(doc_count) = static_cast<int>(documents.size());
    if (property == shape_count) {
        compact();
        num(shape_count) = static_cast<int>(shapes().size());
    }
}

void FigureWindow::apply(int property) {
    if (property == doc_index || property == zoom || property == allow_edit || property == allow_text_edit)
        reset_interaction();
    if (property == -1 || property == border) native::set_border(window, num(border));
    num(zoom) = std::clamp(num(zoom), 1, 1000);
    if (!document()) num(doc_index) = -1;
    if (property == -1 || property == zoom) mapping.update(window, num(zoom));
    update();
}

void FigureWindow::end_edit(bool commit) {
    if (!editor) return;
    const auto edit = std::exchange(editor, nullptr);
    auto s = editing.lock();
    editing.reset();
    if (commit && s && !s->deleted) {
        const int length = GetWindowTextLengthW(edit);
        std::wstring buffer(length + 1, L'\0');
        const int copied = GetWindowTextW(edit, buffer.data(), length + 1);
        buffer.resize(copied);
        s->text = edk::os::from_wide(buffer);
    }
    DestroyWindow(edit);
    update();
}

void FigureWindow::start_edit(const ShapePtr& s) {
    if (!s || s->locked || s->deleted || !num(allow_edit) || !num(allow_text_edit)) return;
    end_edit(true);
    RECT r = screen(s->bounds);
    if (s->angle % 3600) {
        const auto transform = shape_transform(r, s->angle);
        const auto a = transform_point({r.left, r.top}, transform);
        const auto b = transform_point({r.right, r.top}, transform);
        const auto c = transform_point({r.left, r.bottom}, transform);
        const auto d = transform_point({r.right, r.bottom}, transform);
        r = {std::min({a.x, b.x, c.x, d.x}), std::min({a.y, b.y, c.y, d.y}),
             std::max({a.x, b.x, c.x, d.x}), std::max({a.y, b.y, c.y, d.y})};
    }
    const auto text = edk::os::to_wide(s->text);
    editor = CreateWindowExW(0, L"EDIT", text.c_str(),
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, r.left, r.top,
        r.right - r.left, std::min(26L, r.bottom - r.top), window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!editor) return;
    editing = s;
    SendMessageW(editor, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    SetWindowSubclass(editor, [](HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR state) -> LRESULT {
        auto owner = std::dynamic_pointer_cast<FigureWindow>(native::find(GetParent(w)));
        if (owner && (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE))) {
            owner->end_edit(wp == VK_RETURN);
            if (IsWindow(owner->window)) SetFocus(owner->window);
            return 0;
        }
        if (owner && msg == WM_KILLFOCUS && owner->editor == w) {
            PostMessageW(owner->window, WM_APP + 1, reinterpret_cast<WPARAM>(w), static_cast<LPARAM>(state));
        }
        return DefSubclassProc(w, msg, wp, lp);
    }, 1, ++context_id);
    SetFocus(editor);
    SendMessageW(editor, EM_SETSEL, 0, -1);
}

void FigureWindow::link_menu(POINT screen_point) {
    ShapePtr shape;
    if (screen_point.x == -1 && screen_point.y == -1) {
        const auto selected = std::ranges::find_if(shapes(), [](const auto& value) { return value->selected; });
        if (selected == shapes().end()) return;
        shape = *selected;
        const auto r = screen(shape->bounds);
        screen_point = {r.left, r.bottom};
        ClientToScreen(window, &screen_point);
    } else {
        auto local = screen_point;
        ScreenToClient(window, &local);
        shape = hit(local);
    }
    if (!shape || shape->deleted) return;
    constexpr UINT jump_id = 1, clear_id = 2, first_doc_id = 3;
    const auto popup = std::unique_ptr<HMENU__, decltype(&DestroyMenu)>(CreatePopupMenu(), DestroyMenu);
    if (!popup) return;
    if (!shape->document_link.empty())
        AppendMenuW(popup.get(), MF_STRING, jump_id, L"跳转到链接文档");
    std::vector<std::string> links;
    if (num(allow_edit) && !shape->locked) {
        AppendMenuW(popup.get(), MF_STRING, clear_id, L"清除文档链接");
        if (const auto choices = CreatePopupMenu()) {
            for (const auto& doc : documents) {
                links.push_back(doc.name);
                const auto label = edk::os::to_wide(doc.name);
                AppendMenuW(choices, MF_STRING, first_doc_id + links.size() - 1, label.c_str());
            }
            if (!AppendMenuW(popup.get(), MF_POPUP, reinterpret_cast<UINT_PTR>(choices), L"链接到文档"))
                DestroyMenu(choices);
        }
    }
    if (!GetMenuItemCount(popup.get())) return;
    const UINT action = TrackPopupMenu(popup.get(), TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                       screen_point.x, screen_point.y, 0, window, nullptr);
    if (shape->deleted || !ready) return;
    if (action == jump_id) jump(shape->document_link);
    else if (action == clear_id) shape->document_link.clear();
    else if (action >= first_doc_id && action - first_doc_id < links.size())
        shape->document_link = links[action - first_doc_id];
}

native::Reply FigureWindow::message(UINT msg, WPARAM wp, LPARAM lp) {
    const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        const auto back = static_cast<COLORREF>(num(background));
        const auto brush = back == CLR_INVALID ? nullptr : CreateSolidBrush(back);
        FillRect(dc, &ps.rcPaint, brush ? brush : GetSysColorBrush(COLOR_WINDOW));
        if (brush) DeleteObject(brush);
        for (const auto& s : shapes())
            if (!s->deleted) paint_shape(dc, screen(s->bounds), *s, s->selected);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!hover_tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            hover_tracking = TrackMouseEvent(&track);
        }
        const auto s = dragging.lock();
        if (s && num(allow_edit) && !s->locked && !s->deleted && (wp & MK_LBUTTON)) {
            s->bounds = drag_origin;
            OffsetRect(&s->bounds, mapping.to_units(point.x - last.x), mapping.to_units(point.y - last.y, true));
            update();
        }
        compact();
        const auto next = hit(point);
        const auto previous = hovered.lock();
        if (next != previous) {
            hovered = next;
            if (const int i = index(previous); i >= 0) fire(2, {i});
            if (const int i = index(next); i >= 0) fire(1, {i});
        }
        if (const int i = index(next); i >= 0) fire(0, {i});
        return 0;
    }
    case WM_MOUSELEAVE: {
        hover_tracking = false;
        const auto s = hovered.lock();
        hovered.reset();
        if (const int i = index(s); i >= 0) fire(2, {i});
        return 0;
    }
    case WM_LBUTTONDOWN: {
        end_edit(true);
        SetFocus(window);
        compact();
        const auto s = hit(point);
        if (num(allow_edit)) {
            if (!(wp & MK_CONTROL))
                for (auto& shape : shapes()) shape->selected = false;
            if (s) {
                s->selected = (wp & MK_CONTROL) ? !s->selected : true;
                if (!s->locked && s->selected) {
                    dragging = s;
                    drag_origin = s->bounds;
                    last = point;
                    SetCapture(window);
                }
            }
            update();
        }
        if (const int i = index(s); i >= 0) fire(3, {i});
        return 0;
    }
    case WM_LBUTTONUP: {
        auto s = hit(point);
        dragging.reset();
        if (GetCapture() == window) ReleaseCapture();
        if (const int i = index(s); i >= 0) fire(4, {i});
        return 0;
    }
    case WM_CAPTURECHANGED: dragging.reset(); return 0;
    case WM_LBUTTONDBLCLK: start_edit(hit(point)); return 0;
    case WM_CONTEXTMENU:
        if (num(allow_menu)) link_menu(point);
        return 0;
    case WM_APP + 1:
        if (editor == reinterpret_cast<HWND>(wp) && context_id == lp) end_edit(true);
        return 0;
    }
    return {};
}

Figure::Figure() : Unit({0, 0, 0, 0, std::string{}, 1, 0, 0, 3, 0, int(default_fill)}) {
    version = 1;
}

void Figure::archive(edk::archive_reader* in, edk::archive_writer* out) {
    archive_version(in, out, 1);
    fields(in, out, {kind, figure_background});
}

void Figure::apply(int property) {
    shape->window = window;
    if (property == -1 || property == kind) shape->type = supported(num(kind)) ? num(kind) : 3;
    if (property == -1 || property == figure_background) shape->fill = static_cast<COLORREF>(num(figure_background));
    InvalidateRect(window, nullptr, FALSE);
}

native::Reply Figure::message(UINT msg, WPARAM, LPARAM) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg != WM_PAINT) return {};
    PAINTSTRUCT ps{};
    const auto dc = BeginPaint(window, &ps);
    RECT area{};
    GetClientRect(window, &area);
    FillRect(dc, &ps.rcPaint, GetSysColorBrush(COLOR_WINDOW));
    paint_shape(dc, area, *shape, false);
    EndPaint(window, &ps);
    return 0;
}

namespace {

template <int Count>
abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int property, abi::unit_property_value* value) {
    if (property < 0 || property >= Count) return FALSE;
    const auto fn = reinterpret_cast<abi::pfn_get_property_data_t>(
        native::interface_for(abi::InterfaceId::GetPropertyData, nullptr, nullptr));
    return fn(unit, property + 8, value);
}

template <int Count>
abi::bool_t EDK_WINAPI set_property(abi::hunit_t unit, int property, abi::unit_property_value* value, char** tip) {
    if (property < 0 || property >= Count) return FALSE;
    const auto fn = reinterpret_cast<abi::pfn_notify_property_changed_t>(
        native::interface_for(abi::InterfaceId::NotifyPropertyChanged, nullptr, nullptr));
    return fn(unit, property + 8, value, tip);
}

template <int Count>
abi::bool_t EDK_WINAPI property_enabled(abi::hunit_t unit, int property) {
    if (property < 0 || property >= Count) return FALSE;
    const auto fn = reinterpret_cast<abi::pfn_property_update_ui_t>(
        native::interface_for(abi::InterfaceId::PropertyUpdateUi, nullptr, nullptr));
    return fn(unit, property + 8);
}

template <class T, int Count>
abi::pfn_interface_t get_interface(abi::InterfaceId id, native::Create create) {
    switch (id) {
    case abi::InterfaceId::GetPropertyData:
        return reinterpret_cast<abi::pfn_interface_t>(&get_property<Count>);
    case abi::InterfaceId::NotifyPropertyChanged:
        return reinterpret_cast<abi::pfn_interface_t>(&set_property<Count>);
    case abi::InterfaceId::PropertyUpdateUi:
        return reinterpret_cast<abi::pfn_interface_t>(&property_enabled<Count>);
    default:
        return native::interface_for(id, create, reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<T>));
    }
}

} // namespace

} // namespace detail

#define FIGURES_COMPONENT(Type, Name, Count)                                                        \
    abi::hunit_t EDK_WINAPI Type::Figures_##Name##_CreateUnit(                                       \
        abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,                         \
        std::uint32_t id, abi::handle_t, int x, int y, int width, int height,                          \
        abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {                     \
        return detail::native::create(detail::native::make<detail::Name>, data, size, style,           \
                                      static_cast<HWND>(parent), id, x, y, width, height, form, unit,  \
                                      design != FALSE);                                                \
    }                                                                                               \
    abi::pfn_interface_t EDK_WINAPI Type::GetInterface(abi::InterfaceId id) {                          \
        return detail::get_interface<detail::Name, Count>(id, Figures_##Name##_CreateUnit);            \
    }
FIGURES_COMPONENT(Type0, FigureWindow, detail::allow_menu - detail::doc_properties + 1)
FIGURES_COMPONENT(Type1, Figure, detail::figure_background - detail::kind + 1)
#undef FIGURES_COMPONENT

} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI figures_GetInterface_FigureWindow(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI figures_GetInterface_Figure(abi::InterfaceId id) {
    return support_components::Type1::GetInterface(id);
}
