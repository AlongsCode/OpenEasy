#include "window.hpp"
#include <windowsx.h>

namespace iext::list_view {
namespace {
enum Event { CurrentChanged, Activated, ColumnClicked, HotTrack, LeftClick, RightClick,
             BeginEdit, EndEdit, CheckChanged };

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
            if (auto state = window_state(child_hwnd); state && !state->id.design) {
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
    if (msg != WM_DESTROY) rebind_parent(hwnd, *state);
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
    case LVN_ITEMACTIVATE: state->fire(Activated); break;
    case LVN_COLUMNCLICK: state->fire(ColumnClicked, {reinterpret_cast<const NMLISTVIEW&>(header).iSubItem}); break;
    case LVN_HOTTRACK: state->fire(HotTrack, {reinterpret_cast<const NMLISTVIEW&>(header).iItem}); break;
    case NM_CLICK: state->fire(LeftClick); break;
    case NM_RCLICK: state->fire(RightClick); break;
    case LVN_BEGINLABELEDITW:
        return !state->fire(BeginEdit, {reinterpret_cast<const NMLVDISPINFOW&>(header).item.iItem});
    case LVN_ENDLABELEDITW: {
        const auto& item = reinterpret_cast<const NMLVDISPINFOW&>(header).item;
        auto previous = std::move(state->editingText);
        state->editingText = edk::os::from_wide(item.pszText ? item.pszText : state->caption(item.iItem, 0));
        const bool accept = state->fire(EndEdit, {item.iItem});
        state->editingText = std::move(previous);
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
