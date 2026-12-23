#include "controls.hpp"
#include "properties.hpp"
#include "edit_mask.hpp"
#include <windowsx.h>
#include <cwctype>
#include <algorithm>
#include <vector>

namespace vclbase {
namespace prop = property;
namespace {

enum Dock : unsigned { Free, Top, Bottom, Left, Right, Fill };

RECT child_rect(HWND child, HWND parent) {
    RECT rect{};
    GetWindowRect(child, &rect);
    MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&rect), 2);
    return rect;
}

void place(HWND window, const RECT& r) {
    SetWindowPos(window, nullptr, r.left, r.top, std::max(r.right - r.left, 0L), std::max(r.bottom - r.top, 0L),
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

bool for_axis(unsigned align) {
    return align != Top && align != Bottom;
}

bool is_container_kind(Kind kind) {
    return kind == Kind::Form || kind == Kind::Panel || kind == Kind::ScrollBox;
}

void adjust_scroll(int requested, HWND window, int axis, int range, int page, bool visible) {
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(0, range - 1),
                    static_cast<UINT>(std::max(0, page)), requested};
    SetScrollInfo(window, axis, &info, TRUE);
    ShowScrollBar(window, axis, visible && range > page);
}

void dock_container(HWND container) {
    if (!container || !IsWindow(container))
        return;
    auto self = std::static_pointer_cast<Control>(find(container));
    if (self && (self->docking || self->id.design))
        return;
    struct Guard {
        Control* ctrl;
        explicit Guard(Control* c) : ctrl(c) { if (ctrl) ctrl->docking = true; }
        ~Guard() { if (ctrl) ctrl->docking = false; }
    } guard(self.get());

    RECT space{};
    GetClientRect(container, &space);

    struct Item {
        HWND hwnd;
        std::shared_ptr<Control> state;
        RECT rect;
        bool is_splitter;
    };

    for (const auto side : {Top, Bottom, Left, Right, Fill}) {
        std::vector<Item> group;
        for (HWND child = GetWindow(container, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            auto state = std::static_pointer_cast<Control>(find(child));
            if (!state || state->id.design || state->alignment() != side)
                continue;
            const bool is_sp = state->kind == Kind::Splitter || state->kind == Kind::RbSplitter;
            group.push_back({child, std::move(state), child_rect(child, container), is_sp});
        }
        std::stable_sort(group.begin(), group.end(), [side](const Item& a, const Item& b) {
            switch (side) {
            case Top:    if (a.rect.top != b.rect.top) return a.rect.top < b.rect.top; break;
            case Bottom: if (a.rect.bottom != b.rect.bottom) return a.rect.bottom > b.rect.bottom; break;
            case Left:   if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left; break;
            case Right:  if (a.rect.right != b.rect.right) return a.rect.right > b.rect.right; break;
            default: break;
            }
            return a.is_splitter < b.is_splitter;
        });
        for (const auto& item : group) {
            RECT bounds = space;
            switch (side) {
            case Top:
                bounds.bottom = std::min(space.bottom, space.top + (item.rect.bottom - item.rect.top));
                space.top = bounds.bottom;
                break;
            case Bottom:
                bounds.top = std::max(space.top, space.bottom - (item.rect.bottom - item.rect.top));
                space.bottom = bounds.top;
                break;
            case Left:
                bounds.right = std::min(space.right, space.left + (item.rect.right - item.rect.left));
                space.left = bounds.right;
                break;
            case Right:
                bounds.left = std::max(space.left, space.right - (item.rect.right - item.rect.left));
                space.right = bounds.left;
                break;
            case Fill:
                break;
            default:
                break;
            }
            place(item.hwnd, bounds);
            if (is_container_kind(item.state->kind))
                dock_container(item.hwnd);
        }
    }
}

} // namespace

unsigned Control::alignment() const {
    switch (kind) {
    case Kind::Panel: return std::get<int>(props[prop::Panel::Align]);
    case Kind::Splitter: return std::get<int>(props[prop::Splitter::Align]);
    case Kind::RbSplitter: return std::get<int>(props[prop::RbSplitter::Align]);
    default: return Free;
    }
}

void Control::dock_children() {
    if (id.design) return;
    HWND host = window ? GetParent(window) : owner;
    if (!host) return;
    dock_container(host);
}

void Control::dock_owned() {
    if (id.design || !window) return;
    dock_container(window);
}

Reply Control::scroll_box(UINT msg, WPARAM wp) {
    using namespace prop::ScrollBox;
    if (scrolling) return {};
    struct Scrolling {
        bool& active;
        explicit Scrolling(bool& active) : active(active) { active = true; }
        ~Scrolling() { active = false; }
    } updating(scrolling);
    RECT area{};
    GetClientRect(window, &area);
    const bool horizontal = msg != WM_VSCROLL;
    if (msg == WM_SIZE) {
        int neededWidth = num(RangeHorz);
        int neededHeight = num(RangeVert);
        if (num(AutoScroll)) {
            for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                const auto rect = child_rect(child, window);
                neededWidth = std::max(neededWidth, static_cast<int>(rect.right) + scrollX);
                neededHeight = std::max(neededHeight, static_cast<int>(rect.bottom) + scrollY);
            }
        }
        const bool horz = num(VisibleHorz) && neededWidth > area.right;
        const bool vert = num(VisibleVert) && neededHeight > area.bottom;
        adjust_scroll(num(PositionHorz), window, SB_HORZ, neededWidth, area.right, horz);
        adjust_scroll(num(PositionVert), window, SB_VERT, neededHeight, area.bottom, vert);
    } else {
        const int axis = horizontal ? SB_HORZ : SB_VERT;
        SCROLLINFO bar{sizeof(bar), SIF_ALL};
        if (!GetScrollInfo(window, axis, &bar)) return {};
        switch (LOWORD(wp)) {
        case SB_LINEUP: bar.nPos -= 16; break;
        case SB_LINEDOWN: bar.nPos += 16; break;
        case SB_PAGEUP: bar.nPos -= bar.nPage; break;
        case SB_PAGEDOWN: bar.nPos += bar.nPage; break;
        case SB_TOP: bar.nPos = bar.nMin; break;
        case SB_BOTTOM: bar.nPos = bar.nMax; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: bar.nPos = bar.nTrackPos; break;
        default: return {};
        }
        SetScrollPos(window, axis, bar.nPos, TRUE);
    }
    const int x = GetScrollPos(window, SB_HORZ);
    const int y = GetScrollPos(window, SB_VERT);
    if (x != scrollX || y != scrollY)
        ScrollWindowEx(window, scrollX - x, scrollY - y, nullptr, nullptr, nullptr, nullptr,
                       SW_INVALIDATE | SW_SCROLLCHILDREN);
    scrollX = num(PositionHorz) = x;
    scrollY = num(PositionVert) = y;
    return 0;
}

Reply Control::splitter(UINT msg, WPARAM, LPARAM lp) {
    const auto side = alignment();
    const auto acrossX = for_axis(side);
    if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && !id.design) {
        SetCursor(LoadCursorW(nullptr, acrossX ? IDC_SIZEWE : IDC_SIZENS));
        return TRUE;
    }
    if (id.design) return {};
    HWND host = GetParent(window);
    if (!host) return {};
    if (msg == WM_LBUTTONDOWN) {
        dragStartSplitter = child_rect(window, host);
        neighbor = nullptr;
        for (HWND child = GetWindow(host, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (child == window || !IsWindowVisible(child)) continue;
            const auto r = child_rect(child, host);
            const auto vs = dragStartSplitter;
            const auto delta = side == Right ? r.left - vs.right : side == Bottom ? r.top - vs.bottom :
                               side == Top ? vs.top - r.bottom : vs.left - r.right;
            const bool overlaps = acrossX ? r.top < vs.bottom && r.bottom > vs.top : r.left < vs.right && r.right > vs.left;
            if (std::abs(delta) <= 2 && overlaps) { neighbor = child; dragStartNeighbor = r; break; }
        }
        if (!neighbor) return {};
        dragStart = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(window, &dragStart);
        dragging = true;
        SetCapture(window);
        return 0;
    }
    if (msg == WM_CAPTURECHANGED) {
        dragging = false;
        neighbor = nullptr;
        return {};
    }
    if (!dragging || (msg != WM_MOUSEMOVE && msg != WM_LBUTTONUP)) return {};
    if (!IsWindow(neighbor)) { ReleaseCapture(); return {}; }
    POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ClientToScreen(window, &point);
    const int move = acrossX ? point.x - dragStart.x : point.y - dragStart.y;
    const bool reverse = side == Right || side == Bottom;
    auto r = dragStartNeighbor;
    auto bar = dragStartSplitter;
    const int original = acrossX ? r.right - r.left : r.bottom - r.top;
    const int minIndex = kind == Kind::Splitter ? static_cast<int>(prop::Splitter::MinSize) : prop::RbSplitter::MinSize;
    const int snapIndex = kind == Kind::Splitter ? static_cast<int>(prop::Splitter::AutoSnap) : prop::RbSplitter::AutoSnap;
    const int styleIndex = kind == Kind::Splitter ? static_cast<int>(prop::Splitter::ResizeStyle) : prop::RbSplitter::ResizeStyle;
    RECT hostClient{};
    GetClientRect(host, &hostClient);
    const int barSize = acrossX ? (bar.right - bar.left) : (bar.bottom - bar.top);
    const int maxSize = std::max(0, static_cast<int>(acrossX ? hostClient.right : hostClient.bottom) - barSize);
    const int proposed = std::min(maxSize, original + (reverse ? -move : move));
    const int minimum = std::max(0, num(minIndex));
    int size = proposed < minimum && num(snapIndex) ? 0 : std::max(minimum, proposed);
    // Delphi exposes the proposed size as a by-reference argument.
    abi::event_notify2 event{};
    event.m_dwFormId = id.form;
    event.m_dwUnitId = id.unit;
    event.m_nEventIndex = 0;
    event.m_nArgCount = 1;
    event.m_arg[0].m_inf.m_dtDataType = abi::sdt_int;
    event.m_arg[0].m_inf.m_pInt = &size;
    event.m_arg[0].m_dwState = abi::EventArgValueFlag::IsPointer;
    const bool handled = ready && edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&event));
    if (!(handled && event.m_blHasRetVal && !event.m_infRetData.m_bool)) {
        const int clamped = std::clamp(size, 0, maxSize);
        const int applied = (clamped - original) * (reverse ? -1 : 1);
        if (acrossX) {
            (reverse ? r.left : r.right) += applied;
            OffsetRect(&bar, applied, 0);
        } else {
            (reverse ? r.top : r.bottom) += applied;
            OffsetRect(&bar, 0, applied);
        }
        if (msg == WM_LBUTTONUP || num(styleIndex) != 0) {
            place(neighbor, r);
            place(window, bar);
            dock_container(host);
        }
    }
    if (msg == WM_LBUTTONUP) { ReleaseCapture(); fire(1); }
    return 0;
}

void Control::validate_mask() {
    const auto spec = edit_mask::parse(str(prop::MaskEdit::EditMask));
    if (spec.tokens.empty()) return;
    const auto text = edk::os::to_wide(window_text(window));
    for (std::size_t i = 0; i < spec.tokens.size(); ++i) {
        const auto& token = spec.tokens[i];
        if (token.literal) {
            if (i < text.size() && text[i] != token.character) { fire(2); return; }
        } else if (std::wstring_view(L"ALC0").find(token.character) != std::wstring_view::npos &&
                   (i >= text.size() || text[i] == spec.blank || !edit_mask::accepts(token.character, text[i]))) {
            fire(2);
            return;
        }
    }
}

Reply Control::mask_input(WPARAM wp) {
    const auto character = static_cast<wchar_t>(wp);
    if (character != L'\b' && std::iswcntrl(character)) return {};
    if (character != L'\b' && !fire(0, {static_cast<int>(character)})) return 0;
    if (apply_edit_mask(window, str(prop::MaskEdit::EditMask), character)) return 0;
    return {};
}

} // namespace vclbase
