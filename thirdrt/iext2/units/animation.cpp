#include "scene.hpp"
#include <cmath>
#include <numbers>
namespace iext2 {
void set_route(Sprite &s, edk::array_view<int> path, int repeats) {
    s.route.clear();
    s.waypoint = 0;
    s.route_repeats = repeats;
    POINT last{LONG(s.x), LONG(s.y)};
    const POINT origin = last;
    for (size_t i = 0; i < path.size();) {
        int mode = path[i++];
        if (i + 2 > path.size())
            break;
        POINT next{origin.x + path[i], origin.y + path[i + 1]};
        i += 2;
        if (mode == 0) {
            s.route.push_back(next);
            last = next;
            continue;
        }
        if (mode != 1 || i + 2 > path.size())
            break;
        POINT end{origin.x + path[i], origin.y + path[i + 1]};
        i += 2;
        for (int n = 1; n <= 32; ++n) {
            double t = n / 32.0, u = 1 - t;
            s.route.push_back({LONG(u * u * last.x + 2 * u * t * next.x + t * t * end.x),
                               LONG(u * u * last.y + 2 * u * t * next.y + t * t * end.y)});
        }
        last = end;
    }
}
void Scene::tick() {
    auto now = GetTickCount64();
    auto keys_copy = watched;
    for (auto [key, period] : keys_copy) {
        auto it = watched.find(key);
        if (it == watched.end() || now < it->second.second)
            continue;
        it->second.second = now + it->second.first;
        if (GetAsyncKeyState(key) & 0x8000) {
            int mods = (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) |
                       (GetKeyState(VK_MENU) < 0 ? 4 : 0);
            box.fire(17, {key, mods});
        }
    }
    if (auto p = find(keyboard_id); p && now >= next_key) {
        next_key = now + key_interval;
        int dx = (GetAsyncKeyState(keys[3]) < 0) - (GetAsyncKeyState(keys[2]) < 0),
            dy = (GetAsyncKeyState(keys[1]) < 0) - (GetAsyncKeyState(keys[0]) < 0);
        if (dx || dy) {
            if (turn_on_move)
                p->angle = int(std::atan2(double(dx), double(-dy)) * 180 / std::numbers::pi);
            if (!avoid || overlap(*p, int(p->x) + dx * key_step, int(p->y) + dy * key_step, {}, true) < 0)
                move(*p, p->x + dx * key_step, p->y + dy * key_step, avoid);
        }
        if (keys[4] && GetAsyncKeyState(keys[4]) < 0) {
            p->angle -= key_step;
            changed();
        }
        if (keys[5] && GetAsyncKeyState(keys[5]) < 0) {
            p->angle += key_step;
            changed();
        }
    }
    auto current = objects;
    for (auto &[id, p] : current) {
        if (!find(id))
            continue;
        if (p->deadline && now >= p->deadline) {
            remove(id);
            continue;
        }
        auto advance = [&](Motion &m, bool rotate) {
            if (!m.interval || now < m.next)
                return;
            bool stop = m.until && now >= m.until;
            int distance = m.step;
            if (m.remaining > 0 && std::abs(distance) > m.remaining)
                distance = distance < 0 ? -m.remaining : m.remaining;
            if (!stop && rotate) {
                p->angle = (p->angle + distance) % 360;
                changed();
            } else if (!stop && !p->route.empty()) {
                POINT target = p->route[p->waypoint];
                double dx = target.x - p->x, dy = target.y - p->y, length = std::hypot(dx, dy);
                double ratio = length ? std::min(1.0, std::abs(distance) / length) : 1;
                if (length)
                    p->angle = int(std::atan2(dx, -dy) * 180 / std::numbers::pi);
                stop = !move(*p, p->x + dx * ratio, p->y + dy * ratio, true);
                if (!stop && ratio == 1 && ++p->waypoint == p->route.size()) {
                    p->waypoint = 0;
                    stop = p->route_repeats > 0 && --p->route_repeats == 0;
                }
            } else if (!stop) {
                stop = !forward(*p, distance);
            }
            if (m.remaining > 0) {
                m.remaining -= std::abs(distance);
                stop |= m.remaining == 0;
            }
            m.next = now + m.interval;
            if (stop) {
                bool destroy = m.destroy;
                m = {};
                box.fire(rotate ? 15 : 14, {id});
                if (destroy)
                    remove(id);
            }
        };
        advance(p->movement, false);
        if (!find(id))
            continue;
        advance(p->rotation, true);
        if (!find(id))
            continue;
        if (!p->next_frame || p->frames.empty() || now < p->next_frame)
            continue;
        ++p->frame;
        bool wrapped = size_t(p->frame) >= p->frames.size();
        if (wrapped) {
            p->frame = 0;
            if (p->loops > 0 && ++p->iterations >= p->loops) {
                p->next_frame = 0;
                box.fire(16, {id});
                if (p->destroy_after)
                    remove(id);
                continue;
            }
        }
        p->next_frame = now + std::max(10, p->frames[p->frame].delay + p->delay + (wrapped ? p->repeat_delay : 0));
        if (p->frames.size() > 1)
            changed();
    }
}
Draw::Draw(Scene &s) : scene(s), dc(s.canvas.dc), saved(SaveDC(dc)) {
    using C = CartoonBox;
    int pens[] = {PS_NULL, PS_SOLID, PS_DASH, PS_DOT, PS_DASHDOT, PS_DASHDOTDOT, PS_INSIDEFRAME};
    int style = s.box.num(C::PenStyle);
    pen = CreatePen(pens[std::clamp(style, 0, 6)], std::max(0, s.box.num(C::PenWidth)), s.box.num(C::PenColor));
    SelectObject(dc, pen);
    int brush_style = s.box.num(C::BrushStyle);
    int color = s.box.num(C::BrushColor);
    int hatch[] = {HS_FDIAGONAL, HS_CROSS, HS_DIAGCROSS, HS_BDIAGONAL, HS_HORIZONTAL, HS_VERTICAL};
    if (brush_style == 1)
        brush = CreateSolidBrush(color);
    else if (brush_style >= 2)
        brush = CreateHatchBrush(hatch[(brush_style - 2) % 6], color);
    SelectObject(dc, brush ? brush : GetStockObject(NULL_BRUSH));
    SetROP2(dc, 1 + std::clamp(s.box.num(C::DrawRop2), 0, 15));
    SelectObject(dc, s.box.font ? s.box.font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, s.box.num(C::TextColor));
    int bg = s.box.num(C::TextBackColor);
    SetBkMode(dc, bg == default_color ? TRANSPARENT : OPAQUE);
    SetBkColor(dc, bg);
}
Draw::~Draw() {
    RestoreDC(dc, saved);
    if (brush)
        DeleteObject(brush);
    if (pen)
        DeleteObject(pen);
    scene.changed();
}
std::wstring display(const abi::mdata_inf &v) {
    switch (v.m_dtDataType) {
    case abi::sdt_text:
        return edk::os::to_wide(v.m_pText ? v.m_pText : "");
    case abi::sdt_int:
        return std::to_wstring(v.m_int);
    case abi::sdt_byte:
        return std::to_wstring(v.m_byte);
    case abi::sdt_short:
        return std::to_wstring(v.m_short);
    case abi::sdt_int64:
        return std::to_wstring(v.m_int64);
    case abi::sdt_double:
        return std::to_wstring(v.m_double);
    case abi::sdt_float:
        return std::to_wstring(v.m_float);
    case abi::sdt_bool:
        return v.m_bool ? L"真" : L"假";
    default:
        return {};
    }
}
SIZE write_text(Scene &scene, std::wstring_view text, int x, int y, bool render, bool newline) {
    Draw d(scene);
    SIZE size{};
    TEXTMETRICW metric{};
    GetTextMetricsW(d.dc, &metric);
    GetTextExtentPoint32W(d.dc, text.data(), static_cast<int>(text.size()), &size);
    if (!size.cy)
        size.cy = metric.tmHeight;
    if (render) {
        TextOutW(d.dc, x, y, text.data(), static_cast<int>(text.size()));
        scene.canvas.cursor = newline ? POINT{0, y + size.cy} : POINT{x + size.cx, y};
    }
    return size;
}
} // namespace iext2
