#include "components.hpp"
#include "arguments.hpp"
#include "image_state.hpp"
#include "figure_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <numbers>
#include <ranges>
#include <unordered_set>
#include <windowsx.h>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

namespace support_components {
namespace {
namespace native = Figures_native;
using native::Arguments;

enum WindowProperty {
    doc_properties = 8, doc_index, doc_count, shape_count, background, border,
    allow_scroll, zoom, allow_edit, allow_text_edit, allow_menu
};
enum FigureProperty { kind = 8, basic_properties, figure_background };
constexpr int record_size = 10 * sizeof(std::int32_t);
constexpr int coordinate_limit = 1000000;
constexpr COLORREF default_fill = RGB(255, 255, 255);
constexpr COLORREF default_line = RGB(45, 74, 99);

struct Picture {
    HBITMAP bitmap{};
    int width{},height{};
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

bool supported(int type) {
    return type >= 0 && type <= 110;
}

int bounded(int value) {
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

void set_picture(Shape& shape, edk::bytes_view bytes) {
    native::ImageState image(bytes);
    if (!image.valid()) return;
    auto picture = std::make_shared<Picture>();
    picture->width=image.width();
    picture->height=image.height();
    picture->bitmap=image.copy_bitmap(shape.fill_back);
    if (!picture->bitmap) return;
    shape.image_data = edk::bytes(bytes.data(),bytes.size());
    shape.picture = std::move(picture);
}

bool assign_picture(Shape& shape, const Arguments& args) {
    shape.image_placement = std::clamp(args.integer(1,shape.image_placement),0,12);
    if (!args.has(2)) return true;
    if (args.data[2].m_dtDataType == abi::sdt_bin) {
        set_picture(shape,args.bytes(2));
        return true;
    }
    if (args.data[2].m_dtDataType != abi::sdt_text) return false;
    std::ifstream file(edk::os::to_path(args.text(2)),std::ios::binary|std::ios::ate);
    if (const auto size=file.tellg(); size>0 && size<=32*1024*1024) {
        edk::bytes data(static_cast<std::size_t>(size));
        file.seekg(0);
        if (file.read(reinterpret_cast<char*>(data.mutable_data()),size)) set_picture(shape,data);
    }
    return true;
}

XFORM shape_transform(RECT r, int angle, bool flip_horizontal = false, bool flip_vertical = false) {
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
    const LONG width = std::max(1L, source.right-source.left);
    const LONG height = std::max(1L, source.bottom-source.top);
    const auto x = [&](LONG value) { return bounds.left+MulDiv(value-source.left,bounds.right-bounds.left,width); };
    const auto y = [&](LONG value) { return bounds.top+MulDiv(value-source.top,bounds.bottom-bounds.top,height); };
    return {x(child.left),y(child.top),x(child.right),y(child.bottom)};
}

HBRUSH make_pattern(int pattern, COLORREF color, COLORREF background) {
    constexpr std::array<int,6> common{2,4,5,3,0,1};
    if (pattern < 0 || pattern > 53) return CreateSolidBrush(color);
    const auto session = native::image_detail::acquire_session();
    if (!session->token) return CreateSolidBrush(color);
    const Gdiplus::Color foreground(255,GetRValue(color),GetGValue(color),GetBValue(color));
    const Gdiplus::Color back(255,GetRValue(background),GetGValue(background),GetBValue(background));
    const int index = pattern < static_cast<int>(common.size()) ? common[pattern] : pattern;
    Gdiplus::Bitmap tile(16,16);
    {
        Gdiplus::Graphics graphics(&tile);
        Gdiplus::HatchBrush brush(static_cast<Gdiplus::HatchStyle>(index),foreground,back);
        graphics.FillRectangle(&brush,0,0,16,16);
    }
    HBITMAP bitmap{};
    if (tile.GetHBITMAP(back,&bitmap) != Gdiplus::Ok || !bitmap) return CreateSolidBrush(color);
    const auto brush = CreatePatternBrush(bitmap);
    DeleteObject(bitmap);
    return brush;
}

void paint_picture(HDC dc, RECT r, const Shape& s) {
    const auto& image = *s.picture;
    int w = image.width,h = image.height;
    const int area_width = r.right-r.left,area_height = r.bottom-r.top;
    if (w <= 0 || h <= 0 || area_width <= 0 || area_height <= 0) return;
    const auto source = CreateCompatibleDC(dc);
    if (!source) return;
    const auto previous=SelectObject(source,image.bitmap);
    SetStretchBltMode(dc,COLORONCOLOR);
    const auto paint = [&](int x,int y,int width,int height) {
        StretchBlt(dc,x,y,width,height,source,0,0,image.width,image.height,SRCCOPY);
    };
    if (s.image_placement == 0) {
        paint(r.left,r.top,area_width,area_height);
    } else if (s.image_placement >= 10) {
        if (s.image_placement != 10) {
            const double scale=std::min(static_cast<double>(area_width)/w,static_cast<double>(area_height)/h);
            w=std::max(1,static_cast<int>(w*scale));
            h=std::max(1,static_cast<int>(h*scale));
        }
        if (s.image_placement == 12)
            paint(r.left+(area_width-w)/2,r.top+(area_height-h)/2,w,h);
        else {
            RECT visible{};
            GetClipBox(dc,&visible);
            if (IntersectRect(&visible,&visible,&r)) {
                const int left = r.left + (visible.left-r.left)/w*w;
                const int top = r.top + (visible.top-r.top)/h*h;
                for (int y=top;y<visible.bottom;y+=h)
                    for (int x=left;x<visible.right;x+=w) paint(x,y,w,h);
            }
        }
    } else {
        const int alignment = s.image_placement-1;
        paint(r.left+(area_width-w)*(alignment%3)/2,
              r.top+(area_height-h)*(alignment/3)/2,w,h);
    }
    SelectObject(source,previous);
    DeleteDC(source);
}

void paint_shape(HDC dc, RECT r, const Shape& s, bool selection) {
    const LONG w=r.right-r.left,h=r.bottom-r.top;
    if (w<=0 || h<=0) return;
    const auto text=edk::os::to_wide(s.text);
    const bool rotated=s.angle%3600!=0;
    const bool flipped=s.flip_horizontal||s.flip_vertical;
    const int saved=SaveDC(dc);
    if (!saved) return;
    if (rotated || flipped) SetGraphicsMode(dc,GM_ADVANCED);
    if (rotated) {
        const auto transform=shape_transform(r,s.angle);
        ModifyWorldTransform(dc,&transform,MWT_LEFTMULTIPLY);
    }
    const int before_mirror=flipped ? SaveDC(dc) : 0;
    if (before_mirror) {
        const auto mirror=shape_transform(r,0,s.flip_horizontal,s.flip_vertical);
        ModifyWorldTransform(dc,&mirror,MWT_LEFTMULTIPLY);
    }

    if (!s.children.empty()) {
        for (const auto& child:s.children)
            if (!child->deleted) paint_shape(dc,child_rectangle(s,r,child->bounds),*child,false);
    } else {
        const auto outline = s.type == 0 ? s.outline : figure_paths::builtin(s.type);
        const bool open = s.type == 2 || s.type == 25 || s.type == 28 || s.type>=78;
        const auto path = [&](RECT area) {
            if (!BeginPath(dc)) return false;
            figure_paths::emit(dc,area,outline,!open);
            return EndPath(dc) != FALSE;
        };
        if (!outline.empty()) {
            if (s.shadow_direction >= 1 && s.shadow_direction <= 8 && s.shadow_width>0) {
                constexpr POINT directions[]{{-1,-1},{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0}};
                const auto d=directions[s.shadow_direction-1];
                const int size=std::max(1,MulDiv(s.shadow_width,GetDeviceCaps(dc,LOGPIXELSY),72));
                RECT shadow=r;
                OffsetRect(&shadow,size*d.x,size*d.y);
                const auto shadow_brush=CreateSolidBrush(s.shadow_color);
                const auto shadow_pen=CreatePen(PS_SOLID,1,s.shadow_color);
                const auto old_brush=SelectObject(dc,shadow_brush);
                const auto old_pen=SelectObject(dc,shadow_pen);
                if (path(shadow)) StrokeAndFillPath(dc);
                SelectObject(dc,old_pen);
                SelectObject(dc,old_brush);
                if (shadow_pen) DeleteObject(shadow_pen);
                if (shadow_brush) DeleteObject(shadow_brush);
            }
            if (s.fill_type==3 && s.picture && !open) {
                const int saved_clip=SaveDC(dc);
                if (saved_clip) {
                    if (path(r) && SelectClipPath(dc,RGN_AND)) paint_picture(dc,r,s);
                    RestoreDC(dc,saved_clip);
                }
            }
            constexpr int styles[]{PS_NULL,PS_SOLID,PS_SOLID,PS_DASH,PS_DOT,PS_DASHDOT,PS_DASHDOTDOT};
            const auto pen=CreatePen(styles[s.line_type],s.line_type>=3?1:MulDiv(s.line_width,96,72),s.line);
            HBRUSH brush{};
            if (!open && s.fill_type<2) brush=CreateSolidBrush(s.fill);
            if (!open && s.fill_type==2) brush=make_pattern(s.fill_pattern,s.fill,s.fill_back);
            const auto old_pen=SelectObject(dc,pen?pen:GetStockObject(BLACK_PEN));
            const auto old_brush=SelectObject(dc,brush?brush:GetStockObject(NULL_BRUSH));
            if (path(r)) {
                if (brush) StrokeAndFillPath(dc);
                else StrokePath(dc);
            }
            SelectObject(dc,old_pen);
            SelectObject(dc,old_brush);
            if (pen) DeleteObject(pen);
            if (brush) DeleteObject(brush);
        }
    }

    if (before_mirror) RestoreDC(dc,before_mirror);
    if (!text.empty()) {
        LOGFONTW request{};
        request.lfHeight=-MulDiv(std::clamp(s.font_points,1,300),GetDeviceCaps(dc,LOGPIXELSY),72);
        request.lfWeight=s.bold?FW_BOLD:FW_NORMAL;
        request.lfItalic=s.italic;
        request.lfUnderline=s.underline;
        request.lfStrikeOut=s.strike;
        request.lfCharSet=DEFAULT_CHARSET;
        wcsncpy_s(request.lfFaceName,s.font_face.c_str(),_TRUNCATE);
        const auto font=CreateFontIndirectW(&request);
        const auto old_font=SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,s.text_color);
        RECT label=r;
        InflateRect(&label,-4,-2);
        const UINT align=s.horizontal==1?DT_LEFT:s.horizontal==3?DT_RIGHT:DT_CENTER;
        RECT extent=label;
        DrawTextW(dc,text.c_str(),-1,&extent,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
        const LONG spare=std::max(0L,(label.bottom-label.top)-(extent.bottom-extent.top));
        if (s.vertical!=1) label.top+=s.vertical==3?spare:spare/2;
        DrawTextW(dc,text.c_str(),-1,&label,align|DT_WORDBREAK|DT_NOPREFIX);
        SelectObject(dc,old_font);
        if (font) DeleteObject(font);
    }
    if (selection) {
        const auto handle=CreateSolidBrush(RGB(23,100,166));
        FrameRect(dc,&r,handle);
        for (LONG cx:{r.left,r.right-1}) for (LONG cy:{r.top,r.bottom-1}) {
            const RECT mark{cx-2,cy-2,cx+3,cy+3};
            FillRect(dc,&mark,handle);
        }
        DeleteObject(handle);
    }
    RestoreDC(dc,saved);
}

LPCWSTR class_name() {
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

struct FigureWindow final : native::Unit {
    FigureWindow() : Unit({0, 0, 0, 0, std::string{}, 1, 0, 0,
                           0, 0, 1, 0, int(RGB(255,255,255)), 3, 0, 100, 1, 1, 1}) {
        version = 1;
        documents.front().name=edk::os::from_wide(L"文档 1");
    }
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

    LPCWSTR window_class() const override { return class_name(); }
    DWORD style() override { return WS_CLIPCHILDREN; }
    Document* document() {
        const int index = num(doc_index);
        return index < 0 || std::cmp_greater_equal(index, documents.size()) ? nullptr : &documents[index];
    }
    Shapes& shapes() {
        auto* active = document();
        return active ? active->shapes : no_shapes;
    }
    Shapes* document_shapes(const ShapePtr& shape) {
        for (auto& document : documents) {
            if (std::ranges::find(document.shapes, shape) != document.shapes.end()) return &document.shapes;
        }
        return nullptr;
    }
    void reset_interaction() {
        end_edit(true);
        hovered.reset();
        dragging.reset();
        if (GetCapture() == window) ReleaseCapture();
    }
    RECT screen(RECT r) {
        return {mapping.to_pixels(r.left), mapping.to_pixels(r.top, true),
                mapping.to_pixels(r.right), mapping.to_pixels(r.bottom, true)};
    }
    int index(const ShapePtr& s) {
        const auto found = std::ranges::find(shapes(), s);
        return found == shapes().end() ? -1 : static_cast<int>(found - shapes().begin());
    }
    ShapePtr hit(POINT point) {
        for (const auto& s : shapes() | std::views::reverse) {
            if (s->deleted) continue;
            const RECT r = screen(s->bounds);
            const POINT local = s->angle % 3600
                ? transform_point(point, shape_transform(r, -(s->angle % 3600))) : point;
            if (PtInRect(&r, local)) return s;
        }
        return {};
    }
    void update() { InvalidateRect(window, nullptr, FALSE); }
    void jump(std::string_view link) {
        const auto found=std::ranges::find(documents,link,&Document::name);
        num(doc_index)=link.empty() || found==documents.end() ? -1 : static_cast<int>(found-documents.begin());
        apply(doc_index);
    }
    void compact() {
        std::erase_if(shapes(), [](const ShapePtr& s) { return s->deleted; });
    }
    void archive(edk::archive_reader* in, edk::archive_writer* out) override {
        archive_version(in, out, 1);
        fields(in, out, {background, border, allow_scroll, zoom, allow_edit, allow_text_edit, allow_menu});
    }
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    bool enabled(int property) override {
        return property != doc_count && property != shape_count &&
               property != doc_properties && property != allow_scroll;
    }
    void snapshot(int property) override {
        if (property == doc_count) num(doc_count) = static_cast<int>(documents.size());
        if (property == shape_count) {
            compact();
            num(shape_count) = static_cast<int>(shapes().size());
        }
    }
    void apply(int property) override {
        if (property == doc_index || property == zoom || property == allow_edit || property == allow_text_edit)
            reset_interaction();
        if (property == -1 || property == border) native::set_border(window, num(border));
        num(zoom) = std::clamp(num(zoom), 1, 1000);
        if (!document()) num(doc_index) = -1;
        if (property == -1 || property == zoom) mapping.update(window, num(zoom));
        update();
    }
    void end_edit(bool commit) {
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
    void start_edit(const ShapePtr& s) {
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
            r.right-r.left, std::min(26L, r.bottom-r.top), window, nullptr, GetModuleHandleW(nullptr), nullptr);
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
    void link_menu(POINT screen_point) {
        ShapePtr shape;
        if (screen_point.x==-1 && screen_point.y==-1) {
            const auto selected=std::ranges::find_if(shapes(),[](const auto& value) {return value->selected;});
            if (selected==shapes().end()) return;
            shape=*selected;
            const auto r=screen(shape->bounds);
            screen_point={r.left,r.bottom};
            ClientToScreen(window,&screen_point);
        } else {
            auto local=screen_point;
            ScreenToClient(window,&local);
            shape=hit(local);
        }
        if (!shape || shape->deleted) return;
        constexpr UINT jump_id=1, clear_id=2, first_doc_id=3;
        const auto popup=std::unique_ptr<HMENU__,decltype(&DestroyMenu)>(CreatePopupMenu(),DestroyMenu);
        if (!popup) return;
        if (!shape->document_link.empty())
            AppendMenuW(popup.get(),MF_STRING,jump_id,L"跳转到链接文档");
        std::vector<std::string> links;
        if (num(allow_edit) && !shape->locked) {
            AppendMenuW(popup.get(),MF_STRING,clear_id,L"清除文档链接");
            if (const auto choices=CreatePopupMenu()) {
                for (const auto& document : documents) {
                    links.push_back(document.name);
                    const auto label=edk::os::to_wide(document.name);
                    AppendMenuW(choices,MF_STRING,first_doc_id+links.size()-1,label.c_str());
                }
                if (!AppendMenuW(popup.get(),MF_POPUP,reinterpret_cast<UINT_PTR>(choices),L"链接到文档"))
                    DestroyMenu(choices);
            }
        }
        if (!GetMenuItemCount(popup.get())) return;
        const UINT action=TrackPopupMenu(popup.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
                                         screen_point.x,screen_point.y,0,window,nullptr);
        if (shape->deleted || !ready) return;
        if (action==jump_id) jump(shape->document_link);
        else if (action==clear_id) shape->document_link.clear();
        else if (action>=first_doc_id && action-first_doc_id<links.size())
            shape->document_link=links[action-first_doc_id];
    }
    native::Reply message(UINT msg, WPARAM wp, LPARAM lp) override {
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
                OffsetRect(&s->bounds, mapping.to_units(point.x-last.x), mapping.to_units(point.y-last.y, true));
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
};

struct Figure final : native::Unit {
    Figure() : Unit({0, 0, 0, 0, std::string{}, 1, 0, 0, 3, 0, int(default_fill)}) { version = 1; }
    ShapePtr shape = std::make_shared<Shape>();
    LPCWSTR window_class() const override { return class_name(); }
    DWORD style() override { return 0; }
    bool enabled(int property) override { return property != basic_properties; }
    void archive(edk::archive_reader* in, edk::archive_writer* out) override {
        archive_version(in, out, 1);
        fields(in, out, {kind, figure_background});
    }
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int property) override {
        shape->window = window;
        if (property == -1 || property == kind) shape->type = supported(num(kind)) ? num(kind) : 3;
        if (property == -1 || property == figure_background) shape->fill = static_cast<COLORREF>(num(figure_background));
        InvalidateRect(window, nullptr, FALSE);
    }
    native::Reply message(UINT msg, WPARAM, LPARAM) override {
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
};

struct Operation {
    std::weak_ptr<FigureWindow> window;
    References shapes;
};

Operation* references(const void* record) {
    Operation* list{};
    if (record) std::memcpy(&list, record, sizeof(list));
    return list;
}

void store_references(void* record, Operation* list) {
    if (!record) return;
    std::memset(record, 0, record_size);
    std::memcpy(record, &list, sizeof(list));
}

void return_references(abi::mdata_inf& result, References list, std::shared_ptr<FigureWindow> window = {}) {
    auto storage = std::make_unique<Operation>(Operation{window, std::move(list)});
    if (auto* record = edk::host::alloc(record_size)) {
        store_references(record, storage.release());
        result.m_pCompoundData = record;
    }
}

References get_references(Shapes& shapes, const Arguments& args) {
    References found;
    const auto add = [&](int i) {
        if (i >= 0 && static_cast<std::size_t>(i) < shapes.size()) found.emplace_back(shapes[i]);
    };
    if (args.has(1) && (args.data[1].m_dtDataType & abi::dt_is_ary)) {
        if (const auto* array = static_cast<const int*>(args.data[1].m_pAryData);
            array && array[0] > 0 && array[0] <= 32) {
            std::size_t total = 1;
            for (int i = 1; i <= array[0]; ++i) {
                if (array[i] <= 0 || total > INT_MAX / static_cast<std::size_t>(array[i])) return found;
                total *= static_cast<std::size_t>(array[i]);
            }
            const auto* indexes = array + 1 + array[0];
            for (std::size_t i = 0; i < total; ++i) add(indexes[i]);
        }
    } else if (const int index = args.integer(1); index == -1) {
        found.assign(shapes.begin(), shapes.end());
    } else {
        add(index);
    }
    return found;
}

void return_indexes(abi::mdata_inf& result, const Shapes& shapes, bool selected) {
    std::vector<int> values{1, 0};
    for (std::size_t i = 0; i < shapes.size(); ++i) {
        if (!selected || shapes[i]->selected) values.push_back(static_cast<int>(i));
    }
    values[1] = static_cast<int>(values.size() - 2);
    const auto size = values.size() * sizeof(int);
    if (auto data = edk::host::alloc(size)) {
        std::memcpy(data, values.data(), size);
        result.m_pAryData = data;
    }
}

void window_command(int command, FigureWindow& window, abi::mdata_inf& result, const Arguments& args) {
    auto& current = window.num(doc_index);
    switch (command) {
    case 20: {
        int position = args.integer(2, -1);
        if (position < 0 || std::cmp_greater(position, window.documents.size()))
            position = static_cast<int>(window.documents.size());
        auto name = std::string(args.text(1));
        if (name.empty()) name = edk::os::from_wide(L"文档 " + std::to_wstring(window.documents.size() + 1));
        window.documents.insert(window.documents.begin() + position, {std::move(name), {}});
        if (position <= current) ++current;
        result.m_int = position;
        break;
    }
    case 22: {
        const int position = args.integer(1);
        if (position < 0 || std::cmp_greater_equal(position, window.documents.size())) return;
        window.reset_interaction();
        for (auto& shape : window.documents[position].shapes) shape->deleted = true;
        window.documents.erase(window.documents.begin() + position);
        if (position == current) current = -1;
        else if (position < current) --current;
        window.apply(doc_index);
        result.m_bool = TRUE;
        break;
    }
    case 25:
        window.compact();
        return_references(result, get_references(window.shapes(), args),
                          std::dynamic_pointer_cast<FigureWindow>(native::find(window.window)));
        return;
    case 26: {
        const int type = std::max(0, args.integer(1, 3));
        result.m_int = -1;
        if (!window.document()) return;
        auto shape = std::make_shared<Shape>();
        shape->type = type;
        shape->window = window.window;
        window.compact();
        auto& shapes = window.shapes();
        shapes.push_back(std::move(shape));
        result.m_int = static_cast<int>(shapes.size() - 1);
        break;
    }
    case 27: case 28: {
        RECT area{};
        GetClientRect(window.window, &area);
        const bool vertical = command == 28;
        const int extent = vertical ? area.bottom : area.right;
        result.m_int = window.document() ? window.mapping.to_units(extent, vertical) : extent;
        return;
    }
    case 29: case 30:
        window.compact();
        return_indexes(result, window.shapes(), command == 30);
        return;
    case 39: break;
    default: return;
    }
    window.update();
}

void align_shape(RECT& bounds, const RECT& anchor, int direction) {
    switch (direction) {
    case 1: OffsetRect(&bounds, 0, anchor.top - bounds.top); break;
    case 2: OffsetRect(&bounds, 0, anchor.bottom - bounds.bottom); break;
    case 3: OffsetRect(&bounds, anchor.left - bounds.left, 0); break;
    case 4: OffsetRect(&bounds, anchor.right - bounds.right, 0); break;
    case 5: bounds.right = bounds.left + (anchor.right - anchor.left); break;
    case 6: bounds.bottom = bounds.top + (anchor.bottom - anchor.top); break;
    }
}

void nudge_shape(RECT& bounds, SIZE step, int direction) {
    switch (direction) {
    case 1: OffsetRect(&bounds, 0, -step.cy); break;
    case 2: OffsetRect(&bounds, 0, step.cy); break;
    case 3: OffsetRect(&bounds, -step.cx, 0); break;
    case 4: OffsetRect(&bounds, step.cx, 0); break;
    case 5: bounds.bottom = std::max(bounds.top + 1, bounds.bottom - step.cy); break;
    case 6: bounds.bottom += step.cy; break;
    case 7: bounds.right = std::max(bounds.left + 1, bounds.right - step.cx); break;
    case 8: bounds.right += step.cx; break;
    }
}

Shapes live_shapes(const References& references) {
    Shapes shapes;
    std::unordered_set<const Shape*> seen;
    for (const auto& ref : references) {
        auto shape = ref.lock();
        if (shape && !shape->deleted && seen.insert(shape.get()).second)
            shapes.push_back(std::move(shape));
    }
    return shapes;
}

void edit_shapes(int command, const References& references, int direction) {
    const auto shapes=live_shapes(references);
    if (shapes.empty()) return;

    const auto window = shapes.front()->window;
    const auto canvas = std::dynamic_pointer_cast<FigureWindow>(native::find(window));
    switch (command) {
    case 111: {
        if (!canvas || (direction != 1 && direction != 2)) return;
        auto* document = canvas->document_shapes(shapes.front());
        if (!document) return;
        // Preserve the relative order of the moved shapes and of the others.
        const bool to_top = direction == 1;
        std::unordered_set<const Shape*> affected;
        for (const auto& shape : shapes) affected.insert(shape.get());
        std::stable_partition(document->begin(), document->end(), [&](const ShapePtr& shape) {
            return affected.contains(shape.get()) != to_top;
        });
        break;
    }
    case 112: {
        if (shapes.size() < 2 || direction < 1 || direction > 6) return;
        const RECT anchor = shapes.back()->bounds;
        for (const auto& shape : shapes | std::views::take(shapes.size() - 1)) {
            if (!shape->locked) align_shape(shape->bounds, anchor, direction);
        }
        break;
    }
    case 113: {
        if (direction < 1 || direction > 8) return;
        const SIZE step = canvas ? SIZE{std::max(1L,canvas->mapping.to_units(1)),
                                      std::max(1L,canvas->mapping.to_units(1,true))} : SIZE{1,1};
        for (const auto& shape : shapes) nudge_shape(shape->bounds, step, direction);
        break;
    }
    case 114:
        if (direction != 1 && direction != 2) return;
        for (const auto& shape : shapes) {
            auto& flipped = direction == 1 ? shape->flip_horizontal : shape->flip_vertical;
            flipped = !flipped;
        }
        break;
    }
    InvalidateRect(window, nullptr, FALSE);
}

std::string clipboard_text(std::wstring_view text) {
    return edk::text::u16_to_u8(edk::os::os_string_to_u16(text));
}

std::wstring clipboard_wide(std::string_view text) {
    return edk::os::u16_to_os_string(edk::text::u8_to_u16(text));
}

constexpr auto clipboard_format = L"EasyToolchain.Figures.Shapes.1";
constexpr std::uint32_t clipboard_version = 1;
constexpr std::size_t clipboard_size_limit = 64 * 1024 * 1024;

void store_rect(edk::archive_writer& out, RECT rect) {
    for (const auto edge : {rect.left,rect.top,rect.right,rect.bottom})
        out << static_cast<std::int32_t>(edge);
}

void load_rect(edk::archive_reader& in, RECT& rect) {
    for (auto* edge : {&rect.left,&rect.top,&rect.right,&rect.bottom}) {
        std::int32_t coordinate{};
        in >> coordinate;
        if (coordinate < -100000000 || coordinate > 100000000)
            throw edk::archive_error("Figures rectangle out of range");
        *edge=coordinate;
    }
}

void store_shape(edk::archive_writer& out, const Shape& s, int depth = 0) {
    if (depth > 32) throw edk::archive_error("Figures group nesting too deep");
    store_rect(out,s.bounds);
    store_rect(out,s.original_group_bounds);
    out << s.type << s.fill_type << s.fill_pattern << s.image_placement << s.fill << s.fill_back
        << s.line_type << s.line << s.line_width << s.horizontal << s.vertical
        << clipboard_text(s.font_face) << s.font_points << s.text_color
        << s.bold << s.italic << s.underline << s.strike
        << s.shadow_direction << s.shadow_color << s.shadow_width
        << s.angle << clipboard_text(edk::os::to_wide(s.document_link))
        << clipboard_text(edk::os::to_wide(s.text)) << s.locked << s.flip_horizontal << s.flip_vertical;
    const auto* path = reinterpret_cast<const abi::byte_t*>(s.outline.data());
    out << edk::bytes_view(path,s.outline.size()*sizeof(std::uint16_t)) << s.image_data;
    const auto live = std::ranges::count_if(s.children,[](const auto& child){return !child->deleted;});
    out << static_cast<std::uint32_t>(live);
    for (const auto& child : s.children)
        if (!child->deleted) store_shape(out,*child,depth+1);
}

ShapePtr load_shape(edk::archive_reader& in, HWND owner, int depth = 0) {
    if (depth > 32) throw edk::archive_error("Figures group nesting too deep");
    auto shape = std::make_shared<Shape>();
    auto& s = *shape;
    std::string face,link,text;
    edk::bytes path,data;
    std::uint32_t count{};
    load_rect(in,s.bounds);
    load_rect(in,s.original_group_bounds);
    in >> s.type >> s.fill_type >> s.fill_pattern >> s.image_placement >> s.fill >> s.fill_back
       >> s.line_type >> s.line >> s.line_width >> s.horizontal >> s.vertical
       >> face >> s.font_points >> s.text_color >> s.bold >> s.italic >> s.underline >> s.strike
       >> s.shadow_direction >> s.shadow_color >> s.shadow_width >> s.angle >> link >> text
       >> s.locked >> s.flip_horizontal >> s.flip_vertical >> path >> data >> count;
    if (s.type < 0 || s.fill_type < 0 || s.fill_type > 4 || s.line_type < 0 || s.line_type > 6 ||
        s.image_placement < 0 || s.image_placement > 12 || s.shadow_direction < 0 ||
        s.shadow_direction > 8 || count > 10000 || count > in.remaining()/32)
        throw edk::archive_error("invalid Figures clipboard record");
    s.shadow_width=bounded(s.shadow_width);
    s.line_width=std::clamp(s.line_width,0,100);
    if (!path.empty() && !figure_paths::decode(path,s.outline))
        throw edk::archive_error("invalid Figures drawing data");
    if (!data.empty()) set_picture(s,data);
    s.font_face=clipboard_wide(face).substr(0,LF_FACESIZE-1);
    s.document_link=edk::os::from_wide(clipboard_wide(link));
    s.text=edk::os::from_wide(clipboard_wide(text));
    s.window=owner;
    s.children.reserve(count);
    for (std::uint32_t i=0;i<count;++i) s.children.push_back(load_shape(in,owner,depth+1));
    return shape;
}

bool copy_shapes(HWND owner, const Shapes& shapes) {
    if (shapes.empty() || shapes.size() > 10000) return false;
    const UINT format=RegisterClipboardFormatW(clipboard_format);
    if (!format) return false;
    edk::bytes data;
    edk::archive_writer writer(data);
    writer << clipboard_version << static_cast<std::uint32_t>(shapes.size());
    for (const auto& shape : shapes) {
        store_shape(writer,*shape);
        if (data.size() > clipboard_size_limit) return false;
    }
    const auto handle=GlobalAlloc(GMEM_MOVEABLE,data.size());
    if (!handle) return false;
    auto* memory=GlobalLock(handle);
    if (!memory) { GlobalFree(handle); return false; }
    std::memcpy(memory,data.data(),data.size());
    GlobalUnlock(handle);
    bool copied=false;
    if (OpenClipboard(owner)) {
        copied=EmptyClipboard() && SetClipboardData(format,handle);
        CloseClipboard();
    }
    if (!copied) GlobalFree(handle);
    return copied;
}

Shapes paste_shapes(HWND owner) {
    const UINT format=RegisterClipboardFormatW(clipboard_format);
    if (!format || !OpenClipboard(owner)) return {};
    edk::bytes data;
    try {
        if (const auto handle=GetClipboardData(format)) {
            const auto size=GlobalSize(handle);
            if (size && size<=clipboard_size_limit) {
                data.resize(size);
                if (const auto memory=GlobalLock(handle)) {
                    std::memcpy(data.mutable_data(),memory,size);
                    GlobalUnlock(handle);
                } else data.clear();
            }
        }
    } catch (...) {
        CloseClipboard();
        throw;
    }
    CloseClipboard();
    if (data.empty()) return {};
    edk::archive_reader reader(data);
    std::uint32_t version{},count{};
    reader >> version >> count;
    if (version != clipboard_version || count > 10000 || count > reader.remaining()/32) return {};
    Shapes pasted;
    pasted.reserve(count);
    for (std::uint32_t i=0;i<count;++i) pasted.push_back(load_shape(reader,owner));
    return pasted;
}

void ungroup_shape(const Shape& group, Shapes& result) {
    const auto transform=shape_transform(group.bounds,group.angle,group.flip_horizontal,group.flip_vertical);
    for (auto& child : group.children) {
        if (child->deleted) continue;
        RECT bounds=child_rectangle(group,group.bounds,child->bounds);
        const POINT center{(bounds.left+bounds.right)/2,(bounds.top+bounds.bottom)/2};
        const POINT moved=transform_point(center,transform);
        OffsetRect(&bounds,moved.x-center.x,moved.y-center.y);
        child->bounds=bounds;
        const int child_angle=child->angle%3600;
        child->angle=(group.angle%3600+((group.flip_horizontal!=group.flip_vertical)?-child_angle:child_angle))%3600;
        child->flip_horizontal ^= group.flip_horizontal;
        child->flip_vertical ^= group.flip_vertical;
        child->selected=false;
        result.push_back(child);
    }
}

void document_edit(int command, const Operation& op) {
    const auto canvas=op.window.lock();
    if (!canvas) return;
    if (command==106) {
        if (auto* active=canvas->document()) {
            auto pasted=paste_shapes(canvas->window);
            active->shapes.insert(active->shapes.end(),pasted.begin(),pasted.end());
            canvas->update();
        }
        return;
    }
    auto shapes=live_shapes(op.shapes);
    if (command==115) {
        if (!shapes.empty()) canvas->jump(shapes.front()->document_link);
        return;
    }

    if (!canvas->document()) return;
    std::erase_if(shapes,[&](const auto& shape) { return canvas->index(shape)<0; });
    auto& document=canvas->shapes();
    if (shapes.empty()) return;
    if (command==105 || command==108) {
        if (copy_shapes(canvas->window,shapes) && command==108) {
            for (const auto& shape : shapes) shape->deleted=true;
            canvas->compact();
            canvas->update();
        }
        return;
    }
    std::unordered_set<const Shape*> selected;
    for (const auto& shape : shapes) selected.insert(shape.get());
    if (command==116) {
        auto group=std::make_shared<Shape>();
        group->type=0;
        group->window=canvas->window;
        group->bounds=shapes.front()->bounds;
        group->children.reserve(shapes.size());
        for (const auto& shape : document) {
            if (!selected.contains(shape.get())) continue;
            group->children.push_back(shape);
            RECT next{};
            UnionRect(&next,&group->bounds,&shape->bounds);
            group->bounds=next;
        }
        group->original_group_bounds=group->bounds;
        document.reserve(document.size()+1);
        for (const auto& child : group->children) child->selected=false;
        std::erase_if(document,[&](const auto& shape){return selected.contains(shape.get());});
        document.push_back(std::move(group));
    } else if (command==117) {
        std::size_t count=document.size();
        for (const auto& shape : shapes) count+=shape->children.size();
        Shapes result;
        result.reserve(count);
        for (const auto& shape : document) {
            if (selected.contains(shape.get()) && !shape->children.empty()) {
                ungroup_shape(*shape,result);
                shape->deleted=true;
            } else {
                result.push_back(shape);
            }
        }
        document.swap(result);
    }
    canvas->update();
}

void shape_command(int command, Shape& s, abi::mdata_inf& result, const Arguments& args) {
    const auto canvas = (command == 67 || command == 68)
        ? std::dynamic_pointer_cast<FigureWindow>(native::find(s.window)) : nullptr;
    switch (command) {
    case 64: case 102: break;
    case 65: {
        const LONG width = s.bounds.right - s.bounds.left, height = s.bounds.bottom - s.bounds.top;
        s.bounds.left = bounded(args.integer(1,s.bounds.left));
        s.bounds.top = bounded(args.integer(2,s.bounds.top));
        s.bounds.right = s.bounds.left + bounded(args.integer(3,width));
        s.bounds.bottom = s.bounds.top + bounded(args.integer(4,height));
        result.m_bool = TRUE;
        break;
    }
    case 67: {
        if (!canvas) return;
        RECT pixels = canvas->screen(s.bounds);
        if (args.has(1)) pixels.left = bounded(args.integer(1));
        if (args.has(2)) pixels.top = bounded(args.integer(2));
        if (args.has(3)) pixels.right = pixels.left + bounded(args.integer(3));
        if (args.has(4)) pixels.bottom = pixels.top + bounded(args.integer(4));
        const auto& map = canvas->mapping;
        s.bounds = {map.to_units(pixels.left), map.to_units(pixels.top,true),
                    map.to_units(pixels.right), map.to_units(pixels.bottom,true)};
        result.m_bool = TRUE;
        break;
    }
    case 66: case 68: {
        if (command == 68 && !canvas) return;
        const RECT b = canvas ? canvas->screen(s.bounds) : s.bounds;
        args.output(1,b.left);
        args.output(2,b.top);
        args.output(3,b.right-b.left);
        args.output(4,b.bottom-b.top);
        result.m_bool = TRUE;
        return;
    }
    case 69:
        s.line_type = std::clamp(args.integer(1, s.line_type), 0, 6);
        s.line = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.line)));
        s.line_width = std::clamp(args.integer(3, s.line_width), 0, 100);
        result.m_bool = TRUE;
        break;
    case 70:
        args.output(1, s.line_type);
        args.output(2, static_cast<int>(s.line));
        args.output(3, s.line_width);
        result.m_bool = TRUE;
        return;
    case 71:
        s.horizontal = std::clamp(args.integer(1, s.horizontal), 0, 3);
        s.vertical = std::clamp(args.integer(2, s.vertical), 0, 3);
        result.m_bool = TRUE;
        break;
    case 72:
        args.output(1, s.horizontal);
        args.output(2, s.vertical);
        result.m_bool = TRUE;
        return;
    case 73:
        s.text = args.text(1);
        result.m_bool = TRUE;
        break;
    case 74: {
        auto* text = static_cast<char*>(edk::host::alloc(s.text.size() + 1));
        if (text) std::memcpy(text, s.text.c_str(), s.text.size() + 1);
        result.m_pText = text;
        return;
    }
    case 75: {
        // The legacy composite-font setter changes height and color. The
        // individual font attributes are controlled by SetFontBase.
        struct FontValue { int angle,bold,italic,strike,underline,points; const char* face; };
        if (args.has(1) && args.data[1].m_pCompoundData)
            s.font_points=static_cast<const FontValue*>(args.data[1].m_pCompoundData)->points;
        s.text_color=static_cast<COLORREF>(args.integer(2,static_cast<int>(s.text_color)));
        result.m_bool=TRUE;
        break;
    }
    case 76:
        if (args.has(1)) s.font_face=edk::os::to_wide(args.text(1)).substr(0,LF_FACESIZE-1);
        s.font_points=args.integer(2,s.font_points);
        s.text_color=static_cast<COLORREF>(args.integer(3,static_cast<int>(s.text_color)));
        s.bold=args.integer(4,s.bold)!=0;
        s.italic=args.integer(5,s.italic)!=0;
        s.underline=args.integer(6,s.underline)!=0;
        s.strike=args.integer(7,s.strike)!=0;
        result.m_bool=TRUE;
        break;
    case 77:
        if (args.has(1) && args.data[1].m_ppText) {
            auto* name=edk::host::clone_text(edk::os::from_wide(s.font_face));
            if (name) {
                edk::host::free(*args.data[1].m_ppText);
                *args.data[1].m_ppText=name;
            }
        }
        args.output(2,s.font_points);
        args.output(3,static_cast<int>(s.text_color));
        args.output(4,s.bold);
        args.output(5,s.italic);
        args.output(6,s.underline);
        args.output(7,s.strike);
        result.m_bool=TRUE;
        return;
    case 78:
        s.angle = args.integer(1, s.angle);
        result.m_bool = TRUE;
        break;
    case 79:
        args.output(1, s.angle);
        result.m_bool = TRUE;
        return;
    case 80:
        s.shadow_direction=std::clamp(args.integer(1,s.shadow_direction),0,8);
        s.shadow_color=static_cast<COLORREF>(args.integer(2,static_cast<int>(s.shadow_color)));
        s.shadow_width=bounded(args.integer(3,s.shadow_width));
        result.m_bool=TRUE;
        break;
    case 81:
        args.output(1,s.shadow_direction);
        args.output(2,static_cast<int>(s.shadow_color));
        args.output(3,s.shadow_width);
        result.m_bool=TRUE;
        return;
    case 82: {
        const int type = args.integer(1, s.fill_type);
        if (type < 0 || type > 4) return;
        s.fill_type = type;
        result.m_bool = TRUE;
        break;
    }
    case 83:
        s.fill_pattern=std::clamp(args.integer(1,s.fill_pattern),0,53);
        result.m_bool=TRUE;
        break;
    case 84:
        s.fill = static_cast<COLORREF>(args.integer(1, static_cast<int>(s.fill)));
        s.fill_back = static_cast<COLORREF>(args.integer(2, static_cast<int>(s.fill_back)));
        result.m_bool = TRUE;
        break;
    case 85:
        result.m_bool=assign_picture(s,args);
        break;
    case 86:
        args.output(1, s.fill_type);
        args.output(2, static_cast<int>(s.fill));
        args.output(3, s.fill_pattern);
        args.output(4, static_cast<int>(s.fill_back));
        args.output(5, s.image_placement);
        result.m_bool = TRUE;
        return;
    case 96: {
        const int type = args.integer(1);
        if (!supported(type)) return;
        s.type = type;
        s.outline.clear();
        result.m_bool = TRUE;
        break;
    }
    case 97: result.m_int = s.type; return;
    case 98:
        s.type=0;
        s.outline.clear();
        result.m_bool=figure_paths::decode(args.bytes(1),s.outline);
        break;
    case 99: {
        const auto path = s.type == 0 ? s.outline : figure_paths::builtin(s.type);
        const auto* bytes = reinterpret_cast<const abi::byte_t*>(path.data());
        auto result_path = edk::bytes_view(bytes,path.size()*sizeof(std::uint16_t));
        result.m_pBin=edk::host::clone_bin(result_path);
        return;
    }
    case 104: result.m_bool = s.selected; return;
    case 107: s.deleted = true; break;
    case 109: s.locked = true; break;
    case 110: s.locked = false; break;
    default: return;
    }
    if (IsWindow(s.window)) InvalidateRect(s.window, nullptr, FALSE);
}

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

#define FIGURES_COMPONENT(Type, Name, Count)                                               \
    abi::hunit_t EDK_WINAPI Type::Figures_##Name##_CreateUnit(                               \
        abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,                \
        std::uint32_t id, abi::handle_t, int x, int y, int width, int height,                 \
        abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {            \
        return native::create(native::make<Name>, data, size, style, static_cast<HWND>(parent), \
                              id, x, y, width, height, form, unit, design != FALSE);       \
    }                                                                                      \
    abi::pfn_interface_t EDK_WINAPI Type::GetInterface(abi::InterfaceId id) {                 \
        return get_interface<Name, Count>(id, Figures_##Name##_CreateUnit);                 \
    }
FIGURES_COMPONENT(Type0, FigureWindow, allow_menu - doc_properties + 1)
FIGURES_COMPONENT(Type1, Figure, figure_background - kind + 1)
#undef FIGURES_COMPONENT

void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept {
    abi::mdata_inf unused{};
    if (!result) result = &unused;
    *result = {};
    const Arguments arguments{args, argc};
    try {
        if (command <= 39) {
            if (command == 20 || command == 26) result->m_int = -1;
            if (auto unit = arguments.unit<FigureWindow>()) window_command(command, *unit, *result, arguments);
            return;
        }
        if (command <= 41) {
            if (auto unit = arguments.unit<Figure>()) {
                if (command == 40) return_references(*result, {unit->shape});
                else InvalidateRect(unit->window, nullptr, FALSE);
            }
            return;
        }
        if (argc < 1 || !args || !args[0].m_pCompoundData) return;
        const auto record = args[0].m_pCompoundData;
        if (command == 60) {
            store_references(record, nullptr);
        } else if (command == 61) {
            const auto src = argc > 1 ? args[1].m_pCompoundData : nullptr;
            if (record == src) return;
            const auto source = references(src);
            // Some hosts first copy the entire record into the destination.
            store_references(record, nullptr);
            if (source) store_references(record, new Operation(*source));
        } else if (command == 62) {
            delete references(record);
            store_references(record, nullptr);
        } else if (const auto list = references(record)) {
            if (command == 105 || command == 106 || command == 108 || (command >= 115 && command <= 117)) {
                document_edit(command, *list);
                return;
            }
            if (command == 103) {
                if (auto canvas = list->window.lock()) {
                    for (auto& shape : canvas->shapes()) shape->selected = false;
                    for (const auto& ref : list->shapes) {
                        if (auto shape = ref.lock(); shape && !shape->deleted && canvas->index(shape) >= 0)
                            shape->selected = true;
                    }
                    canvas->update();
                }
                return;
            }
            if (command >= 111 && command <= 114) {
                edit_shapes(command, list->shapes, arguments.integer(1));
                return;
            }
            const bool getter = command == 66 || command == 68 || command == 70 || command == 72 ||
                                command == 74 || command == 77 || command == 79 || command == 81 ||
                                command == 86 || command == 97 || command == 99 || command == 104;
            for (const auto& ref : list->shapes) {
                auto shape = ref.lock();
                if (!shape || shape->deleted) continue;
                shape_command(command, *shape, *result, arguments);
                if (getter) break;
            }
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    }
}
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI figures_GetInterface_FigureWindow(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI figures_GetInterface_Figure(abi::InterfaceId id) {
    return support_components::Type1::GetInterface(id);
}
