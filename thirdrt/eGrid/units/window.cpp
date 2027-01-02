#include "window_internal.hpp"

#include <commctrl.h>
#include <windowsx.h>

namespace egrid {
namespace {

using window_detail::k_flash_timer_id;
using window_detail::k_keydown_tracker_id;
using window_detail::k_msg_finish_edit;
using window_detail::paint_buffered;

int scroll_position(HWND window, int bar, WPARAM wp, int current, int page) {
    switch (LOWORD(wp)) {
    case SB_LINELEFT: return current - 1;
    case SB_LINERIGHT: return current + 1;
    case SB_PAGELEFT: return current - page;
    case SB_PAGERIGHT: return current + page;
    case SB_LEFT: return INT_MIN;
    case SB_RIGHT: return INT_MAX;
    case SB_THUMBPOSITION:
    case SB_THUMBTRACK: {
        SCROLLINFO info{sizeof(info), SIF_TRACKPOS | SIF_POS | SIF_RANGE};
        GetScrollInfo(window, bar, &info);
        const int hi = static_cast<int>(HIWORD(wp));
        if (info.nMax <= 0xffff && info.nTrackPos == info.nPos && hi != (info.nPos & 0xffff))
            return hi;
        return info.nTrackPos;
    }
    default: return current;
    }
}

LRESULT CALLBACK keydown_tracker(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, &keydown_tracker, key);
        return DefSubclassProc(window, message, wp, lp);
    }
    if (message == WM_KEYDOWN) {
        if (auto base = find(window)) {
            auto *grid = static_cast<Grid *>(base.get());
            const auto prev_seq = grid->keydown_start_caret_seq;
            grid->keydown_start_caret_seq = grid->caret_api_seq;
            ++grid->keydown_depth;
            struct Guard {
                std::shared_ptr<Unit> keep;
                Grid *grid;
                std::uint64_t prev_seq;
                ~Guard() {
                    --grid->keydown_depth;
                    grid->keydown_start_caret_seq = prev_seq;
                }
            } guard{std::move(base), grid, prev_seq};
            return DefSubclassProc(window, message, wp, lp);
        }
    }
    return DefSubclassProc(window, message, wp, lp);
}

} // namespace

void install_keydown_tracker(HWND window) {
    if (window && IsWindow(window))
        SetWindowSubclass(window, &keydown_tracker, k_keydown_tracker_id, 0);
}

Reply Grid::message(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_DESTROY:
    case WM_NCDESTROY:
        end_edit(false);
        stop_flash();
        tracking_mouse = false;
        hot_control = {-1, -1};
        hot_control_index = -1;
        pressed_control = {-1, -1};
        pressed_control_index = -1;
        return {};
    case WM_NCHITTEST:
        // STATIC 窗口类的默认 StaticWndProc 在非客户区滚动条上仍返回 HTCLIENT，导致原生滚动条无法点击/拖动；
        // 运行期交由 DefWindowProcW 正确返回 HTVSCROLL / HTHSCROLL / HTCLIENT。
        if (!id.design)
            return DefWindowProcW(window, msg, wp, lp);
        return {};
    case k_msg_finish_edit: {
        if (!editor)
            return 0;
        const bool save = wp != VK_ESCAPE;
        const Position edited = editing;
        end_edit(save);
        if (!IsWindow(window))
            return 0;
        SetFocus(window);
        if (wp == VK_TAB) {
            const Position next{edited.row, edited.col + (lp ? -1 : 1)};
            if (valid(next))
                set_caret(next);
        } else if (wp == VK_RETURN) {
            if (num(EnterFunction) == 1) {
                const Position next{edited.row, edited.col + 1};
                if (valid(next))
                    set_caret(next);
            } else if (num(EnterFunction) == 2) {
                const Position next{edited.row + 1, edited.col};
                if (valid(next))
                    set_caret(next);
            }
        }
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTTAB | DLGC_WANTCHARS;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        RECT rect{};
        GetClientRect(window, &rect);
        paint_buffered(*this, dc, rect);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {
        RECT rect{};
        GetClientRect(window, &rect);
        paint_buffered(*this, reinterpret_cast<HDC>(wp), rect);
        return 0;
    }
    case WM_TIMER:
        if (wp == k_flash_timer_id) {
            if (!flash_running) {
                KillTimer(window, k_flash_timer_id);
                return 0;
            }
            if (++flash_phase >= 6)
                stop_flash();
            else
                redraw();
            return 0;
        }
        return {};
    case WM_SIZE:
        scrollbar();
        redraw();
        return {};
    case WM_SETFOCUS:
        fire(-7);
        redraw();
        return {};
    case WM_KILLFOCUS:
        if (!editor)
            fire(-8);
        if (pressed_control_index >= 0)
            set_pressed_control({-1, -1}, -1);
        redraw();
        return {};
    case WM_CAPTURECHANGED:
        if (pressed_control_index >= 0)
            set_pressed_control({-1, -1}, -1);
        return {};
    case WM_MOUSELEAVE:
        tracking_mouse = false;
        set_hot_control({-1, -1}, -1);
        return 0;
    case WM_MOUSEWHEEL:
    case WM_HSCROLL:
    case WM_VSCROLL: {
        const bool wheel = msg == WM_MOUSEWHEEL;
        // Shift + 滚轮用于横向滚动；没有横向可滚空间时仍按纵向处理。
        bool horizontal = msg == WM_HSCROLL || (wheel && (LOWORD(wp) & MK_SHIFT));
        if (wheel && horizontal && hscroll_max_origin <= fixed_cols())
            horizontal = false;
        WORD code = 0;
        if (wheel) {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            code = delta < 0 ? static_cast<WORD>(horizontal ? SB_LINERIGHT : SB_LINEDOWN)
                             : static_cast<WORD>(horizontal ? SB_LINELEFT : SB_LINEUP);
        } else {
            code = LOWORD(wp);
        }
        if (!wheel && code == SB_ENDSCROLL)
            return 0;
        const int bar = horizontal ? SB_HORZ : SB_VERT;
        int &axis = horizontal ? first_visible.col : first_visible.row;
        const int fixed_begin = horizontal ? fixed_cols() : fixed_rows();
        const int old_pos = axis;
        const int old_max = horizontal ? hscroll_max_origin : vscroll_max_origin;

        int index = old_pos;
        bool downward_intent = false;
        if (wheel) {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int step = (delta / WHEEL_DELTA) * 3;
            if (step == 0 && delta != 0)
                step = delta > 0 ? 1 : -1;
            index = old_pos - step;
            downward_intent = delta < 0;
        } else {
            SCROLLINFO page_info{sizeof(page_info), SIF_PAGE};
            const int page = (GetScrollInfo(window, bar, &page_info) && page_info.nPage > 0)
                                 ? static_cast<int>(page_info.nPage)
                                 : 5;
            index = scroll_position(window, bar, wp, old_pos, page);
            downward_intent = (code == SB_LINEDOWN || code == SB_PAGEDOWN || code == SB_BOTTOM);
        }

        if (old_pos != index)
            end_edit(true);
        const bool dragging = !wheel && code == SB_THUMBTRACK;
        if (dragging) {
            axis = std::clamp(index, fixed_begin, std::max(fixed_begin, old_max));
            SCROLLINFO pos_info{sizeof(pos_info), SIF_POS, 0, 0, 0, axis};
            SetScrollInfo(window, bar, &pos_info, TRUE);
        } else {
            axis = index;
            scrollbar();
        }
        redraw();

        const int new_pos = axis;
        const bool has_scroll = horizontal ? hscroll_visible : vscroll_visible;
        const int max_origin = horizontal ? hscroll_max_origin : vscroll_max_origin;
        const bool moved = (new_pos != old_pos);

        if (moved) {
            fire(horizontal ? HScrollChanged : VScrollChanged, {static_cast<int>(code), new_pos});
            if (!IsWindow(window))
                return 0;
        }
        if (!horizontal && has_scroll && new_pos >= max_origin) {
            const bool reached_bottom =
                (old_pos < old_max && moved) ||
                downward_intent ||
                ((code == SB_THUMBPOSITION || code == SB_THUMBTRACK) && old_pos < max_origin);
            if (reached_bottom)
                fire(ScrolledToBottom);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        end_edit(true);
        SetFocus(window);
        const auto p = hit(point);
        if (!valid(p))
            return 0;
        auto bounds = cell_rect(p);
        const bool col_resize = p.row < fixed_rows() && num(IsResizeWidth) && std::abs(point.x - bounds.right) <= 4;
        const bool row_resize = p.col < fixed_cols() && num(IsResizeHeight) && std::abs(point.y - bounds.bottom) <= 4;
        if (msg == WM_LBUTTONDOWN && (col_resize || row_resize)) {
            resizing = true;
            resize_horizontal = col_resize;
            resize_index = col_resize ? p.col : p.row;
            resize_initial = col_resize ? widths[p.col] : heights[p.row];
            resize_start = col_resize ? point.x : point.y;
            SetCapture(window);
            return 0;
        }
        if (fixed(p)) {
            fire(msg == WM_LBUTTONDBLCLK ? HeaderDoubleClick : HeaderClick, {p.row, p.col});
            if (num(ProcessClickFixed))
                set_caret({p.row < fixed_rows() ? fixed_rows() : p.row,
                           p.col < fixed_cols() ? fixed_cols() : p.col});
        } else {
            const auto anchor = merge_range(p).first;
            const int control_index = control_hit(anchor, point);
            if (control_index >= 0) {
                // 组件点击同样移动光标，否则随后的「被单击」事件会带着上一个单元格的行列号。
                set_caret(anchor);
                // 按下只记录状态并画按下态，真正的切换与事件在松开时触发（和标准按钮一致）。
                set_pressed_control(anchor, control_index);
                SetCapture(window);
                return 0;
            }
            set_caret(p);
            if (msg == WM_LBUTTONDBLCLK)
                begin_edit();
            else if (num(CanSelection))
                SetCapture(window);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (GetCapture() == window && (wp & MK_LBUTTON)) {
            POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (resizing) {
                int distance = (resize_horizontal ? point.x : point.y) - resize_start;
                set_extent(resize_index, std::max(0, resize_initial + distance), resize_horizontal);
            } else if (num(CanSelection) && valid(caret)) {
                auto p = hit(point);
                if (valid(p)) {
                    if (num(SelectRow))
                        select({{std::min(caret.row, p.row), 0}, {std::max(caret.row, p.row), cols() - 1}});
                    else
                        select({{std::min(caret.row, p.row), std::min(caret.col, p.col)},
                                {std::max(caret.row, p.row), std::max(caret.col, p.col)}});
                }
            }
            return 0;
        }
        {
            // 悬停高亮：鼠标移到单元格内组件上时给出可点击的视觉反馈，并订阅 TME_LEAVE 以便离窗清除。
            const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            const auto p = hit(point);
            const auto anchor = valid(p) ? merge_range(p).first : Position{-1, -1};
            const int index = valid(anchor) ? control_hit(anchor, point) : -1;
            set_hot_control(index >= 0 ? anchor : Position{-1, -1}, index);
            if (index >= 0 && !tracking_mouse) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, window, 0};
                if (TrackMouseEvent(&tme))
                    tracking_mouse = true;
            }
        }
        return {};
    case WM_LBUTTONUP: {
        if (pressed_control_index >= 0) {
            const Position pressed = pressed_control;
            const int index = pressed_control_index;
            const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            set_pressed_control({-1, -1}, -1);
            if (GetCapture() == window)
                ReleaseCapture();
            const auto target = hit(point);
            const auto target_anchor = valid(target) ? merge_range(target).first : Position{-1, -1};
            const bool inside = valid(target_anchor) && target_anchor == pressed && control_hit(pressed, point) == index;
            if (inside && valid(pressed) && index >= 0 &&
                index < static_cast<int>(read_cell(pressed).controls.size())) {
                auto &list = cell(pressed).controls;
                auto &control = list[static_cast<std::size_t>(index)];
                const int control_id = control.id;
                if (control.kind == ControlKind::Radio) {
                    for (auto &item : list)
                        if (item.kind == ControlKind::Radio)
                            item.checked = false;
                    control.checked = true;
                } else if (control.kind == ControlKind::Check || control.kind == ControlKind::Switch) {
                    control.checked = !control.checked;
                }
                start_flash(pressed, index);
                fire(ButtonClicked, {pressed.row, pressed.col, index, control_id});
                if (!IsWindow(window))
                    return 0;
            }
            redraw();
            return 0;
        }
        if (GetCapture() == window)
            ReleaseCapture();
        if (std::exchange(resizing, false)) {
            fire(resize_horizontal ? WidthChanged : HeightChanged, {resize_index});
            return 0;
        }
        auto p = hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        if (valid(p) && caret == merge_range(p).first && editable(caret) &&
            (type(caret) == CellType::Check || type(caret) == CellType::List || type(caret) == CellType::EditList))
            begin_edit();
        fire(Clicked, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        return 0;
    }
    case WM_KEYDOWN: {
        const bool control = GetKeyState(VK_CONTROL) < 0;
        if (editor && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE)) {
            const bool save = wp != VK_ESCAPE;
            const Position edited = editing;
            end_edit(save);
            if (!IsWindow(window))
                return 0;
            SetFocus(window);
            if (wp == VK_TAB) {
                const Position next{edited.row, edited.col + (GetKeyState(VK_SHIFT) < 0 ? -1 : 1)};
                if (valid(next))
                    set_caret(next);
            }
            return 0;
        }
        if (control && (wp == 'C' || wp == 'X' || wp == 'V')) {
            clipboard(wp == 'X' ? 0 : wp == 'C' ? 1 : 2);
            return 0;
        }
        if (keydown_depth > 0 && caret_api_seq != keydown_start_caret_seq &&
            (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN)) {
            return 0;
        }
        Position next = valid(caret) ? caret : Position{fixed_rows(), fixed_cols()};
        switch (wp) {
        case VK_LEFT: --next.col; break;
        case VK_RIGHT: ++next.col; break;
        case VK_UP: --next.row; break;
        case VK_DOWN: ++next.row; break;
        case VK_TAB: next.col += GetKeyState(VK_SHIFT) < 0 ? -1 : 1; break;
        case VK_RETURN:
            if (num(EnterFunction) == 0)
                begin_edit();
            else if (num(EnterFunction) == 1)
                set_caret({next.row, next.col + 1});
            else if (num(EnterFunction) == 2)
                set_caret({next.row + 1, next.col});
            return 0;
        case VK_F2: begin_edit(); return 0;
        case VK_DELETE: if (editable(caret)) write_text(caret, {}); return 0;
        default: return {};
        }
        if (valid(next))
            set_caret(next);
        return 0;
    }
    case WM_CHAR:
        if (wp >= 32 && wp != 127 && !editor && GetKeyState(VK_CONTROL) >= 0) {
            begin_edit(static_cast<wchar_t>(wp));
            return 0;
        }
        return {};
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        if (editor && reinterpret_cast<HWND>(lp) == editor && edit_brush) {
            auto dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, edit_fg);
            SetBkColor(dc, edit_bg);
            return reinterpret_cast<LRESULT>(edit_brush);
        }
        return {};
    case WM_COMMAND:
        if (editor && reinterpret_cast<HWND>(lp) == editor) {
            auto code = HIWORD(wp);
            if (code == EN_KILLFOCUS || code == CBN_KILLFOCUS) {
                end_edit(true);
            } else if (code == CBN_SELCHANGE && ready && !id.design) {
                const auto index = SendMessageW(editor, CB_GETCURSEL, 0, 0);
                if (index != CB_ERR && valid(editing) && index < static_cast<LRESULT>(columns[editing.col].choices.size())) {
                    auto text = edk::os::from_wide(columns[editing.col].choices[index]);
                    abi::event_notify2 event{};
                    event.m_dwFormId = id.form;
                    event.m_dwUnitId = id.unit;
                    event.m_nEventIndex = ComboSelection;
                    event.m_nArgCount = 3;
                    event.m_arg[0].m_inf.m_dtDataType = event.m_arg[1].m_inf.m_dtDataType = abi::sdt_int;
                    event.m_arg[0].m_inf.m_int = editing.row;
                    event.m_arg[1].m_inf.m_int = editing.col;
                    event.m_arg[2].m_inf.m_dtDataType = abi::sdt_text;
                    event.m_arg[2].m_inf.m_pText = text.data();
                    edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&event));
                }
            }
        }
        return {};
    }
    return {};
}

} // namespace egrid
