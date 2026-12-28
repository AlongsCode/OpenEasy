#include "window.hpp"
#include <windowsx.h>

namespace iext::list_view {
namespace {
using State = std::shared_ptr<Window>;
constexpr UINT_PTR list_subclass = 1;

LRESULT CALLBACK parent_proc(HWND parent, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR child, DWORD_PTR) {
    auto child_hwnd = reinterpret_cast<HWND>(child);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(parent, parent_proc, child);
        if (IsWindow(child_hwnd)) {
            if (auto state = window_state(child_hwnd)) {
                if (state->owner == parent) state->owner = nullptr;
                if (state->notify_owner == parent) state->notify_owner = nullptr;
            }
        }
        return DefSubclassProc(parent, msg, wp, lp);
    }
    if (msg == WM_NOTIFY && lp) {
        const auto& header = *reinterpret_cast<const NMHDR*>(lp);
        if (header.hwndFrom == child_hwnd && IsWindow(child_hwnd)) {
            // 设计期只放行自绘通知，使“隔行变色”在设计器中也能看到效果。
            if (auto state = window_state(child_hwnd);
                state && (!state->id.design || header.code == NM_CUSTOMDRAW)) {
                try {
                    if (auto result = Window::on_notify(state, header)) return *result;
                } catch (const std::exception& ex) {
                    edk::host::report_error(ex.what());
                }
            }
        }
    }
    return DefSubclassProc(parent, msg, wp, lp);
}

void rebind_parent(HWND hwnd, Window& state) {
    HWND cur = GetParent(hwnd);
    if (!cur || cur == state.owner || cur == GetDesktopWindow() || !IsWindow(cur)) return;
    const auto key = reinterpret_cast<UINT_PTR>(hwnd);
    if (!SetWindowSubclass(cur, parent_proc, key, 0)) return;
    const HWND old_owner = state.owner;
    state.owner = cur;
    if (old_owner && old_owner != cur && old_owner != state.notify_owner && IsWindow(old_owner))
        RemoveWindowSubclass(old_owner, parent_proc, key);
}

int checkbox_input_row(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CHAR: case WM_KEYDOWN:
        return wp == VK_SPACE ? ListView_GetNextItem(hwnd, -1, LVNI_FOCUSED) : -1;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: {
        LVHITTESTINFO hit{};
        hit.pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ListView_HitTest(hwnd, &hit);
        return hit.flags & LVHT_ONITEMSTATEICON ? hit.iItem : -1;
    }
    default: return -1;
    }
}

LRESULT CALLBACK list_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto slot = reinterpret_cast<State*>(data);
    auto state = *slot; // 事件子程序可能同步销毁窗口。
    if (msg == WM_NCDESTROY) {
        const auto parent_key = reinterpret_cast<UINT_PTR>(hwnd);
        const HWND owner = std::exchange(state->owner, nullptr);
        const HWND notify_owner = std::exchange(state->notify_owner, nullptr);
        if (owner && IsWindow(owner)) RemoveWindowSubclass(owner, parent_proc, parent_key);
        if (notify_owner && notify_owner != owner && IsWindow(notify_owner))
            RemoveWindowSubclass(notify_owner, parent_proc, parent_key);
        RemoveWindowSubclass(hwnd, list_proc, key);
        delete slot;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_DESTROY) {
        state->end_edit(false);
    } else {
        rebind_parent(hwnd, *state);
    }
    const bool editing = (state->props.editable || state->props.dblClickEdit) &&
        !state->props.hotTrack && state->props.view == 3;
    if (editing) {
        if (msg == WM_LBUTTONDBLCLK) {
            LVHITTESTINFO hit{};
            hit.pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            // 只开“允许编辑”时第一列交给系统原生编辑；开“双击可编辑”则所有列都由自绘编辑框接管。
            if (ListView_SubItemHitTest(hwnd, &hit) >= 0 && hit.iItem >= 0 &&
                (state->props.dblClickEdit || hit.iSubItem > 0) &&
                state->begin_edit(hit.iItem, hit.iSubItem))
                return 0;
        } else if (msg == WM_VSCROLL || msg == WM_HSCROLL || msg == WM_MOUSEWHEEL) {
            state->end_edit(true); // 滚动时先结束编辑，避免编辑框停在错误的行上。
        }
    }
    const int row = state->props.checkBoxes && !state->id.design ? checkbox_input_row(hwnd, msg, wp, lp) : -1;
    const auto before = row < 0 ? 0 : ListView_GetItemState(hwnd, row, LVIS_STATEIMAGEMASK);
    const auto result = DefSubclassProc(hwnd, msg, wp, lp);
    try {
        if (msg == LVM_INSERTITEMW || msg == LVM_INSERTITEMA) {
            if (result >= 0 && static_cast<size_t>(result) < state->tips.size())
                state->tips.emplace(state->tips.begin() + result);
        } else if (msg == LVM_DELETEITEM && result && wp < state->tips.size()) {
            state->tips.erase(state->tips.begin() + wp);
            while (!state->tips.empty() && state->tips.back().empty()) state->tips.pop_back();
        } else if (msg == LVM_DELETEALLITEMS && result) {
            state->tips.clear();
        } else if (row >= 0 && window_state(hwnd) == state) {
            const auto after = ListView_GetItemState(hwnd, row, LVIS_STATEIMAGEMASK);
            if (before != after) state->fire(CheckChanged, {row, static_cast<int>(after >> 12) - 1});
        }
    } catch (const std::exception& ex) {
        edk::host::report_error(ex.what());
    }
    return result;
}
} // namespace

std::shared_ptr<Window> window_state(HWND hwnd) {
    DWORD_PTR data{};
    if (!hwnd || !GetWindowSubclass(hwnd, list_proc, list_subclass, &data)) return {};
    return *reinterpret_cast<State*>(data);
}

bool watch_window(const State& state) {
    auto slot = std::make_unique<State>(state);
    if (!SetWindowSubclass(state->window, list_proc, list_subclass, reinterpret_cast<DWORD_PTR>(slot.get())))
        return false;
    slot.release();
    return SetWindowSubclass(state->owner, parent_proc, reinterpret_cast<UINT_PTR>(state->window), 0) != FALSE;
}

namespace {
// CLR_DEFAULT 表示该行沿用控件的默认背景，不参与交替着色。
COLORREF row_color(std::int32_t configured) {
    return configured == static_cast<std::int32_t>(CLR_DEFAULT) ? CLR_NONE : static_cast<COLORREF>(configured);
}
} // namespace

std::optional<LRESULT> custom_draw(const std::shared_ptr<Window>& state, const NMLVCUSTOMDRAW& draw) {
    if (!state->props.alternate) return std::nullopt;
    switch (draw.nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: {
        if (draw.nmcd.uItemState & (CDIS_SELECTED | CDIS_HOT | CDIS_FOCUS)) return CDRF_DODEFAULT;
        // 第 1、3、5… 行用“隔行背景色”，第 2、4、6… 行用“隔行背景色二”。
        const bool first = (static_cast<int>(draw.nmcd.dwItemSpec) & 1) == 0;
        const auto color = row_color(first ? state->props.alternateColor : state->props.alternateColor2);
        if (color == CLR_NONE) return CDRF_DODEFAULT;
        const_cast<NMLVCUSTOMDRAW&>(draw).clrTextBk = color;
        return CDRF_NEWFONT;
    }
    default:
        return std::nullopt;
    }
}

bool Window::fire(int event, std::initializer_list<int> args) const {
    abi::event_notify message{};
    message.m_dwFormId = id.form;
    message.m_dwUnitId = id.unit;
    message.m_nEventIndex = event;
    message.m_nArgCount = static_cast<int>(args.size());
    std::copy(args.begin(), args.end(), message.m_nArgValue);
    const auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify, abi::NotifyPtr(&message));
    return !(handled && message.m_blHasRetVal && !message.m_nRetVal);
}

std::optional<LRESULT> Window::on_notify(const std::shared_ptr<Window>& route, const NMHDR& header) {
    // 普通焦点、键盘、鼠标等通用事件由 1007 安装的核心库子类派发。
    switch (header.code) {
    case LVN_INSERTITEM:
    case LVN_ITEMCHANGING:
        return std::nullopt;
    case LVN_ITEMCHANGED: {
        const auto& change = reinterpret_cast<const NMLISTVIEW&>(header);
        if ((change.uNewState & LVIS_FOCUSED) && !(change.uOldState & LVIS_FOCUSED)) {
            auto state = route;
            state->fire(CurrentChanged);
        }
        return 0;
    }
    default: break;
    }

    const auto state = route; // 事件和同步查询可能重入并销毁窗口。
    switch (header.code) {
    case NM_CUSTOMDRAW:
        if (const auto painted = custom_draw(state, reinterpret_cast<const NMLVCUSTOMDRAW&>(header)))
            return *painted;
        break;
    case LVN_ITEMACTIVATE: state->fire(Activated); break;
    case LVN_COLUMNCLICK: {
        const int column = reinterpret_cast<const NMLISTVIEW&>(header).iSubItem;
        if (state->props.sortOnClick && state->props.view == 3 && column >= 0) {
            const bool descending = state->sortColumn == column && !state->sortDescending;
            state->sort_rows(column, descending);
        }
        state->fire(ColumnClicked, {column});
        break;
    }
    case LVN_HOTTRACK: state->fire(HotTrack, {reinterpret_cast<const NMLISTVIEW&>(header).iItem}); break;
    case NM_CLICK: state->fire(LeftClick); break;
    case NM_RCLICK: state->fire(RightClick); break;
    case LVN_BEGINLABELEDITW:
        state->props.editColumn = 0;
        return !state->fire(BeginEdit, {reinterpret_cast<const NMLVDISPINFOW&>(header).item.iItem});
    case LVN_ENDLABELEDITW: {
        const auto& item = reinterpret_cast<const NMLVDISPINFOW&>(header).item;
        auto previous = std::move(state->editingText);
        state->editingText = edk::os::from_wide(item.pszText ? item.pszText : state->caption(item.iItem, 0));
        const bool accept = state->fire(EndEdit, {item.iItem});
        state->editingText = std::move(previous);
        state->props.editColumn = -1;
        return item.pszText && accept;
    }
    case LVN_GETINFOTIPW: {
        const auto& tip = reinterpret_cast<const NMLVGETINFOTIPW&>(header);
        if (tip.pszText && tip.cchTextMax > 0 && tip.iItem >= 0) {
            if (static_cast<size_t>(tip.iItem) < state->tips.size())
                wcsncpy_s(tip.pszText, tip.cchTextMax, state->tips[tip.iItem].c_str(), _TRUNCATE);
            else if (tip.iItem < ListView_GetItemCount(state->window))
                tip.pszText[0] = L'\0';
        }
        break;
    }
    default: return std::nullopt;
    }
    return 0;
}
} // namespace iext::list_view
