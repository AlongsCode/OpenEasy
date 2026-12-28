#include "scene.hpp"
#include <windowsx.h>
#include <numbers>
#include <cmath>
#include <mmsystem.h>
namespace iext2 {
namespace {
HFONT text_font(const edk::bytes &b) {
    if (b.size() != sizeof(LOGFONTA))
        return nullptr;
    LOGFONTA stored{};
    memcpy(&stored, b.data(), sizeof stored);
    LOGFONTW lf{};
    lf.lfHeight = stored.lfHeight;
    lf.lfWidth = stored.lfWidth;
    lf.lfEscapement = stored.lfEscapement;
    lf.lfOrientation = stored.lfOrientation;
    lf.lfWeight = stored.lfWeight;
    lf.lfItalic = stored.lfItalic;
    lf.lfUnderline = stored.lfUnderline;
    lf.lfStrikeOut = stored.lfStrikeOut;
    lf.lfCharSet = stored.lfCharSet;
    lf.lfOutPrecision = stored.lfOutPrecision;
    lf.lfClipPrecision = stored.lfClipPrecision;
    lf.lfQuality = stored.lfQuality;
    lf.lfPitchAndFamily = stored.lfPitchAndFamily;
    auto name = edk::os::u8_to_os_string({stored.lfFaceName, strnlen(stored.lfFaceName, LF_FACESIZE)});
    wcsncpy_s(lf.lfFaceName, name.c_str(), _TRUNCATE);
    return CreateFontIndirectW(&lf);
}
void sound(const edk::bytes &b) {
    if (!b.empty())
        PlaySoundA(reinterpret_cast<const char *>(b.data()), nullptr, SND_MEMORY | SND_SYNC | SND_NODEFAULT);
}
std::vector<std::shared_ptr<Sprite>> ordered(const Scene &s) {
    std::vector<std::shared_ptr<Sprite>> v;
    v.reserve(s.objects.size());
    for (auto &[id, p] : s.objects)
        v.push_back(p);
    std::stable_sort(v.begin(), v.end(), [](auto &a, auto &b) { return a->layer < b->layer; });
    return v;
}
RECT at(RECT r, int x, int y) {
    OffsetRect(&r, x - r.left, y - r.top);
    return r;
}
} // namespace
void Sprite::picture(edk::bytes_view data, int key, int interval, bool append) {
    if (!append) {
        frames.clear();
        frame = 0;
    }
    if (data.empty())
        return;
    if (key == -2)
        key = default_color;
    auto img = std::make_shared<Image>(data);
    if (!img->valid())
        return;
    for (unsigned i = 0; i < img->count(); ++i)
        frames.push_back({img, static_cast<int>(i), key, interval > 0 ? interval : img->frame_delay(static_cast<int>(i))});
}
void Sprite::init(CartoonObject &o) {
    using O = CartoonObject;
    text = o.str(O::Text);
    font = o.blob(O::Font);
    color = o.num(O::TextColor);
    alpha = o.num(O::Alpha);
    zoom_x = zoom_y = o.num(O::Zoom);
    angle = o.num(O::Angle);
    follow = o.num(O::RotateFollow);
    flip = o.num(O::TurnType);
    layer = o.num(O::Layer);
    type = o.num(O::Type);
    collide = o.num(O::CollideAllowed);
    collision_sound = o.blob(O::CollidedSound);
    destroy_sound = o.blob(O::DestroySound);
    trend = o.num(O::TrendColor);
    depth = o.num(O::TrendDepth);
    light = o.num(O::Light);
    if (o.num(O::ExistTime) > 0)
        deadline = GetTickCount64() + o.num(O::ExistTime);
    picture(o.blob(O::Picture), o.num(O::AutoGetTransColor)                   ? default_color
                                : o.num(O::TransparentColor) == default_color ? -1
                                                                              : o.num(O::TransparentColor));
    delay = o.num(O::GIFDelay);
    if (o.num(O::PlayGIF) && (frames.size() > 1 || (!frames.empty() && o.num(O::GIFAutoDestroy) > 0))) {
        loops = o.num(O::GIFAutoDestroy);
        destroy_after = loops > 0;
        next_frame = GetTickCount64() + std::max(10, frames[0].delay + delay);
    }
}
Frame Sprite::appearance() const {
    if (!frames.empty())
        return frames[size_t(frame) % frames.size()];
    if (text.empty())
        return {};
    if (!caption_image || text != cached_text || color != cached_color || font.size() != cached_font.size() ||
        (font.size() && std::memcmp(font.data(), cached_font.data(), font.size()) != 0)) {
        cached_text = text;
        cached_color = color;
        cached_font = font;
        auto wide = edk::os::to_wide(text);
        HDC dc = CreateCompatibleDC(nullptr);
        auto hf = text_font(font);
        auto old = SelectObject(dc, hf ? hf : GetStockObject(DEFAULT_GUI_FONT));
        RECT r{};
        DrawTextW(dc, wide.c_str(), -1, &r, DT_CALCRECT | DT_NOPREFIX);
        Canvas temp;
        if (temp.resize(nullptr, r.right, r.bottom)) {
            SelectObject(temp.dc, hf ? hf : GetStockObject(DEFAULT_GUI_FONT));
            SetDCBrushColor(temp.dc, color == 0xffffff ? 0 : 0xffffff);
            FillRect(temp.dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            SetTextColor(temp.dc, color);
            SetBkMode(temp.dc, TRANSPARENT);
            DrawTextW(temp.dc, wide.c_str(), -1, &r, DT_NOPREFIX);
            SelectObject(temp.dc, temp.original);
            caption_image = std::make_shared<Image>(bitmap_file(temp.bitmap));
        }
        SelectObject(dc, old);
        if (hf)
            DeleteObject(hf);
        DeleteDC(dc);
    }
    return {caption_image, 0, color == 0xffffff ? 0 : 0xffffff, 0};
}
RECT Sprite::bounds() const {
    auto f = appearance();
    LONG left = LONG(x), top = LONG(y);
    if (!f.image)
        return {left, top, left, top};
    int w = MulDiv(f.image->width(), zoom_x, 1000), h = MulDiv(f.image->height(), zoom_y, 1000);
    double rad = follow ? angle * std::numbers::pi / 180 : 0;
    double co = std::abs(std::cos(rad)), si = std::abs(std::sin(rad));
    return {left, top, left + LONG(std::lround(w * co + h * si)), top + LONG(std::lround(w * si + h * co))};
}
void Sprite::paint(HDC dc) const {
    if (!visible)
        return;
    auto f = appearance();
    if (!f.image)
        return;
    auto r = bounds();
    int w = MulDiv(f.image->width(), zoom_x, 1000), h = MulDiv(f.image->height(), zoom_y, 1000);
    LONG x = (r.left + r.right - w) / 2, y = (r.top + r.bottom - h) / 2;
    f.image->draw(dc, {x, y, x + w, y + h}, f.index, f.key, alpha, flip, follow ? angle : 0, light, trend, depth);
}
bool Sprite::covers(POINT pt, const RECT &r) const {
    if (alpha >= 100 || zoom_x <= 0 || zoom_y <= 0 || !PtInRect(&r, pt))
        return false;
    auto f = appearance();
    if (!f.image)
        return false;
    double dx = pt.x + .5 - (r.left + r.right) * .5, dy = pt.y + .5 - (r.top + r.bottom) * .5;
    double rad = follow ? angle * std::numbers::pi / 180 : 0, co = std::cos(rad), si = std::sin(rad);
    int w = f.image->width(), h = f.image->height();
    auto u = (dx * co + dy * si) * 1000 / zoom_x, v = (dy * co - dx * si) * 1000 / zoom_y;
    int px = int(std::floor(w * .5 + (flip & 1 ? -u : u))), py = int(std::floor(h * .5 + (flip & 2 ? -v : v)));
    return f.image->opaque(f.index, px, py, f.key);
}
bool intersects(const Sprite &a, RECT ar, const Sprite *b, RECT br) {
    RECT common{};
    if (!IntersectRect(&common, &ar, &br))
        return false;
    for (LONG y = common.top; y < common.bottom; ++y)
        for (LONG x = common.left; x < common.right; ++x)
            if (a.covers({x, y}, ar) && (!b || b->covers({x, y}, br)))
                return true;
    return false;
}
Canvas::~Canvas() {
    if (dc) {
        SelectObject(dc, original);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
}
bool Canvas::resize(HWND window, int w, int h) {
    if (w <= 0 || h <= 0)
        return false;
    if (dc && w == width && h == height)
        return false;
    HDC screen = GetDC(window), next = CreateCompatibleDC(screen);
    auto bmp = CreateCompatibleBitmap(screen, w, h);
    ReleaseDC(window, screen);
    if (!bmp || !next) {
        if (bmp)
            DeleteObject(bmp);
        if (next)
            DeleteDC(next);
        return false;
    }
    auto old = SelectObject(next, bmp);
    if (dc) {
        SelectObject(dc, original);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    dc = next;
    bitmap = bmp;
    original = old;
    width = w;
    height = h;
    return true;
}
void Scene::background(RECT r) {
    if (!canvas.dc)
        return;
    int save = SaveDC(canvas.dc);
    IntersectClipRect(canvas.dc, r.left, r.top, r.right, r.bottom);
    int bg = box.num(CartoonBox::BackColor);
    SetDCBrushColor(canvas.dc, bg == default_color ? GetSysColor(COLOR_WINDOW) : bg);
    FillRect(canvas.dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    Image im(box.blob(CartoonBox::Pic));
    if (im.valid()) {
        int w = im.width(), h = im.height(), mode = box.num(CartoonBox::PicDrawMode);
        if (mode == 1)
            im.draw(canvas.dc, {0, 0, canvas.width, canvas.height});
        else if (mode == 3) {
            for (int y = 0; y < canvas.height; y += h)
                for (int x = 0; x < canvas.width; x += w)
                    im.draw(canvas.dc, {x, y, x + w, y + h});
        } else {
            int x = mode == 2 ? (canvas.width - w) / 2 : 0, y = mode == 2 ? (canvas.height - h) / 2 : 0;
            im.draw(canvas.dc, {x, y, x + w, y + h});
        }
    }
    RestoreDC(canvas.dc, save);
    changed();
}
std::shared_ptr<Sprite> Scene::find(int id) const {
    auto it = objects.find(id);
    return it == objects.end() ? nullptr : it->second;
}
int Scene::add(Sprite obj) {
    if (next_id == INT_MAX)
        return -1;
    obj.id = next_id++;
    auto id = obj.id;
    objects.emplace(id, std::make_shared<Sprite>(std::move(obj)));
    changed();
    return id;
}
void Scene::remove(int id) {
    auto obj = find(id);
    if (!obj)
        return;
    objects.erase(id);
    box.fire(10, {id});
    sound(obj->destroy_sound);
    changed();
}
void Scene::clear() {
    auto original = objects;
    for (auto &[id, p] : original)
        remove(id);
}
void Scene::paint(HDC dc, int bg) {
    if (bg == default_color) {
        if (canvas.dc)
            BitBlt(dc, 0, 0, canvas.width, canvas.height, canvas.dc, 0, 0, SRCCOPY);
    } else {
        RECT r{0, 0, canvas.width, canvas.height};
        SetDCBrushColor(dc, bg);
        FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    for (auto &s : ordered(*this))
        s->paint(dc);
}
void Scene::present(HDC dc, const RECT &rc) {
    int w = canvas.width, h = canvas.height;
    if (w <= 0 || h <= 0) {
        RECT r{};
        GetClientRect(box.window, &r);
        w = r.right;
        h = r.bottom;
    }
    if (w <= 0 || h <= 0)
        return;
    backbuffer.resize(box.window, w, h);
    if (!backbuffer.dc) {
        paint(dc);
        return;
    }
    paint(backbuffer.dc);
    RECT full{0, 0, w, h}, clip{};
    if (!IntersectRect(&clip, &rc, &full))
        clip = full;
    BitBlt(dc, clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top, backbuffer.dc, clip.left, clip.top,
           SRCCOPY);
}
edk::bytes Scene::capture(int x, int y, int w, int h, int bg) {
    Canvas temp;
    if (!temp.resize(box.window, w, h))
        return {};
    SetViewportOrgEx(temp.dc, -x, -y, nullptr);
    paint(temp.dc, bg);
    SelectObject(temp.dc, temp.original);
    auto data = bitmap_file(temp.bitmap);
    SelectObject(temp.dc, temp.bitmap);
    return data;
}
void Scene::merge(Sprite &dst, const Sprite &src, int x, int y) {
    auto a = dst.bounds(), b = src.bounds();
    a = at(a, 0, 0);
    b = at(b, x, y);
    RECT r;
    UnionRect(&r, &a, &b);
    Canvas temp;
    if (!temp.resize(box.window, r.right - r.left, r.bottom - r.top))
        return;
    SetViewportOrgEx(temp.dc, -r.left, -r.top, nullptr);
    SetDCBrushColor(temp.dc, RGB(255, 0, 255));
    FillRect(temp.dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    Sprite first = dst, second = src;
    first.x = first.y = 0;
    second.x = x;
    second.y = y;
    first.visible = second.visible = true;
    first.paint(temp.dc);
    second.paint(temp.dc);
    SelectObject(temp.dc, temp.original);
    auto data = bitmap_file(temp.bitmap);
    SelectObject(temp.dc, temp.bitmap);
    dst.picture(data, RGB(255, 0, 255));
    dst.zoom_x = dst.zoom_y = 1000;
    dst.x += r.left;
    dst.y += r.top;
    changed();
}
int Scene::hit(POINT pt) const {
    int id = -1;
    for (auto &p : ordered(*this)) {
        auto r = p->bounds();
        if (p->visible && p->covers(pt, r))
            id = p->id;
    }
    return id;
}
int Scene::overlap(const Sprite &s, int x, int y, std::optional<std::string_view> extra, bool collision) const {
    auto a = at(s.bounds(), x, y);
    for (auto &[id, p] : objects) {
        if (id == s.id || !p->visible || (extra && *extra != p->extra) ||
            (collision && (!p->collide || s.layer != p->layer || s.type == p->type)))
            continue;
        auto b = p->bounds();
        if (intersects(s, a, p.get(), b))
            return id;
    }
    return -1;
}
int Scene::border(RECT r) const {
    RECT area{}, box_rect{0, 0, canvas.width, canvas.height};
    if (!IntersectRect(&area, &r, &box_rect))
        return -1;
    return (r.left <= 0 ? 1 : 0) | (r.top <= 0 ? 2 : 0) | (r.right >= canvas.width ? 4 : 0) |
           (r.bottom >= canvas.height ? 8 : 0);
}
bool Scene::move(Sprite &s, double x, double y, bool check) {
    if (!box.fire(8, {s.id, int(x), int(y)}) || !find(s.id))
        return false;
    if (check) {
        auto r = at(s.bounds(), int(x), int(y));
        int edge = border(r);
        int other = overlap(s, int(x), int(y), {}, true);
        if (s.collide && other > 0) {
            sound(s.collision_sound);
            box.fire(11, {s.id, other, int(s.x), int(s.y)});
            if (s.movement.collision)
                return false;
        }
        if (edge == -1 && (!box.fire(13, {s.id}) || s.movement.border == 2))
            return false;
        if (edge > 0 && (!box.fire(12, {s.id, int(s.x), int(s.y), edge}) || s.movement.border == 1))
            return false;
    }
    if (!find(s.id))
        return false;
    s.x = x;
    s.y = y;
    box.fire(9, {s.id, int(x), int(y)});
    changed();
    return true;
}
bool Scene::forward(Sprite &s, int distance) {
    double angle = s.angle * std::numbers::pi / 180;
    return move(s, s.x + distance * std::sin(angle), s.y - distance * std::cos(angle), true);
}
void CartoonBox::after_change(int p) {
    if (p >= PenStyle)
        version = 2;
}
void CartoonBox::apply(int p) {
    if (!scene)
        scene = std::make_shared<Scene>(*this);
    if (p == -1 || p == Border)
        set_border(window, num(Border));
    if (p == -1 || p == Font)
        set_font(Font);
    RECT r{};
    GetClientRect(window, &r);
    if (scene->canvas.resize(window, r.right, r.bottom) || p == -1 || p == BackColor || p == Pic ||
        p == PicDrawMode)
        scene->background(r);
    scene->backbuffer.resize(window, r.right, r.bottom);
    if (p == -1)
        SetTimer(window, 1, 10, nullptr);
    scene->changed();
}
void CartoonObject::after_change(int p) {
    if (p == TurnType)
        version = 3;
    else if (p == Type)
        version = std::max(2u, version);
}
void CartoonObject::apply(int p) {
    if (p == -1 || p == Font)
        set_font(Font);
    InvalidateRect(window, nullptr, TRUE);
}
Reply CartoonObject::message(UINT m, WPARAM, LPARAM) {
    if (m != WM_PAINT)
        return {};
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(window, &ps);
    Sprite s;
    s.init(*this);
    s.paint(dc);
    EndPaint(window, &ps);
    return 0;
}
Reply CartoonBox::message(UINT m, WPARAM w, LPARAM l) {
    if (!scene)
        return {};
    auto &s = *scene;
    POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    if (m == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        s.present(dc, ps.rcPaint);
        EndPaint(window, &ps);
        return 0;
    }
    if (m == WM_PRINTCLIENT) {
        RECT r{};
        GetClientRect(window, &r);
        s.present(reinterpret_cast<HDC>(w), r);
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_SIZE) {
        apply(PicDrawMode);
        return {};
    }
    if (m == WM_TIMER && w == 1) {
        if (!id.design)
            s.tick();
        return 0;
    }
    if (m == WM_MOUSEMOVE) {
        int hit = s.hit(pt);
        if (hit != s.hover) {
            auto before = std::exchange(s.hover, hit);
            if (before > 0)
                fire(6, {before, s.pressed});
            if (hit > 0)
                fire(5, {hit, s.pressed});
        }
        TRACKMOUSEEVENT event{sizeof event, TME_LEAVE, window};
        TrackMouseEvent(&event);
        fire(7, {pt.x, pt.y, s.pressed});
        return {};
    }
    if (m == WM_MOUSELEAVE) {
        if (s.hover > 0)
            fire(6, {std::exchange(s.hover, -1), s.pressed});
        return {};
    }
    if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_LBUTTONUP || m == WM_RBUTTONUP ||
        m == WM_LBUTTONDBLCLK) {
        int hit = s.hit(pt);
        if (m == WM_LBUTTONDOWN) {
            s.pressed = hit;
            SetFocus(window);
            SetCapture(window);
        }
        int pressed = s.pressed;
        if (m == WM_LBUTTONUP) {
            s.pressed = 0;
            if (GetCapture() == window)
                ReleaseCapture();
        }
        int event = m == WM_LBUTTONDOWN   ? 0
                    : m == WM_RBUTTONDOWN ? 1
                    : m == WM_LBUTTONUP   ? 2
                    : m == WM_RBUTTONUP   ? 3
                                          : 4;
        if (event == 2)
            fire(event, {hit, pressed});
        else
            fire(event, {hit});
    }
    return {};
}
} // namespace iext2
