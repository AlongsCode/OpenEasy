#include "controls.hpp"
#include <algorithm>
namespace iext3 {
namespace {
enum { Dialog = 900, List, Name, Tip, Update, Remove, Add, AddItem };
using Index = std::pair<int, int>;

bool try_get_on_screen_rect(HWND w, RECT &out_rc) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w))
        return false;
    if (!GetWindowRect(w, &out_rc) || out_rc.right <= out_rc.left || out_rc.bottom <= out_rc.top)
        return false;
    HMONITOR mon = MonitorFromRect(&out_rc, MONITOR_DEFAULTTONULL);
    if (!mon)
        return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi))
        return false;
    RECT inter{};
    if (!IntersectRect(&inter, &out_rc, &mi.rcWork))
        return false;
    if (!IsZoomed(w) && out_rc.top < mi.rcWork.top)
        return false;
    return (inter.right - inter.left) >= std::min<int>(out_rc.right - out_rc.left, 120) &&
           (inter.bottom - inter.top) >= std::min<int>(out_rc.bottom - out_rc.top, 48);
}

bool is_window_on_screen(HWND w) {
    RECT rc{};
    return try_get_on_screen_rect(w, rc);
}

HWND resolve_dialog_owner(HWND unit_hwnd) {
    if (unit_hwnd && IsWindow(unit_hwnd)) {
        HWND root = GetAncestor(unit_hwnd, GA_ROOT);
        if (is_window_on_screen(root))
            return root;
    }
    if (auto main_h = reinterpret_cast<HWND>(edk::host::notify(abi::NotifySys::NesGetMainHwnd))) {
        if (is_window_on_screen(main_h))
            return main_h;
    }
    return nullptr;
}

void center_dialog_on_screen(HWND dlg, HWND owner) {
    RECT dr{};
    if (!GetWindowRect(dlg, &dr))
        return;
    const int dw = dr.right - dr.left;
    const int dh = dr.bottom - dr.top;
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    RECT pr{};
    HMONITOR mon = nullptr;
    const bool has_owner = try_get_on_screen_rect(owner, pr);
    if (has_owner) {
        mon = MonitorFromRect(&pr, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT pt{};
        GetCursorPos(&pt);
        mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    }
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi))
            work = mi.rcWork;
    }
    auto compute_origin = [&](int w, int h) -> POINT {
        int x = has_owner ? (pr.left + ((pr.right - pr.left) - w) / 2)
                          : (work.left + ((work.right - work.left) - w) / 2);
        int y = has_owner ? (pr.top + ((pr.bottom - pr.top) - h) / 2)
                          : (work.top + ((work.bottom - work.top) - h) / 2);
        x = std::clamp(x, static_cast<int>(work.left), std::max<int>(work.left, work.right - w));
        y = std::clamp(y, static_cast<int>(work.top), std::max<int>(work.top, work.bottom - h));
        return POINT{x, y};
    };
    const POINT p1 = compute_origin(dw, dh);
    SetWindowPos(dlg, nullptr, p1.x, p1.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT dr2{};
    if (GetWindowRect(dlg, &dr2)) {
        const int dw2 = dr2.right - dr2.left;
        const int dh2 = dr2.bottom - dr2.top;
        if (dw2 != dw || dh2 != dh) {
            const POINT p2 = compute_origin(dw2, dh2);
            SetWindowPos(dlg, nullptr, p2.x, p2.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}

struct Editor {
    bool tabs;
    HWND owner{};
    std::vector<Page> pages;
    std::vector<Folder> folders;
    std::vector<Index> rows;
    Index selected(HWND h) {
        auto i = int(SendDlgItemMessageW(h, List, LB_GETCURSEL, 0, 0));
        return at(rows, i) ? rows[i] : Index{-1, -1};
    }
    template <class F> void edit(Index row, F fn) {
        auto [f, i] = row;
        if (f < 0)
            return;
        if (tabs)
            fn(pages[f]);
        else if (i < 0)
            fn(folders[f]);
        else
            fn(folders[f].items[i]);
    }
    void show(HWND h) {
        auto row = selected(h);
        SetDlgItemTextW(h, Name, L"");
        SetDlgItemTextW(h, Tip, L"");
        edit(row, [&](auto &item) {
            SetDlgItemTextW(h, Name, edk::os::u8_to_os_string(item.text).c_str());
            SetDlgItemTextW(h, Tip, edk::os::u8_to_os_string(item.tip).c_str());
        });
    }
    void refresh(HWND h, Index focus) {
        SendDlgItemMessageW(h, List, LB_RESETCONTENT, 0, 0);
        rows.clear();
        int sel = 0;
        auto add = [&](Index index, const std::string &text) {
            if (index == focus)
                sel = int(rows.size());
            rows.push_back(index);
            auto w = edk::os::u8_to_os_string(text);
            if (index.second >= 0)
                w = L"    " + w;
            SendDlgItemMessageW(h, List, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(w.c_str()));
        };
        if (tabs) {
            for (int p = 0; p < int(pages.size()); p++)
                add({p, -1}, pages[p].text);
        } else
            for (int f = 0; f < int(folders.size()); ++f) {
                add({f, -1}, folders[f].text);
                for (int i = 0; i < int(folders[f].items.size()); ++i)
                    add({f, i}, folders[f].items[i].text);
            }
        SendDlgItemMessageW(h, List, LB_SETCURSEL, sel, 0);
        show(h);
    }
    void update(HWND h) {
        auto read = [&](int id, std::string &original) {
            auto e = GetDlgItem(h, id);
            std::wstring value(GetWindowTextLengthW(e) + 1, L'\0');
            value.resize(GetWindowTextW(e, value.data(), int(value.size())));
            if (edk::os::u8_to_os_string(original) != value)
                original = edk::os::from_wide(value);
        };
        edit(selected(h), [&](auto &item) {
            read(Name, item.text);
            read(Tip, item.tip);
        });
    }
};
INT_PTR CALLBACK dialog(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto state = reinterpret_cast<Editor *>(GetWindowLongPtrW(h, DWLP_USER));
    if (m == WM_INITDIALOG) {
        state = reinterpret_cast<Editor *>(l);
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, state->tabs ? L"子夹管理" : L"卷帘式菜单项目");
        SetDlgItemTextW(h, Add, state->tabs ? L"新增子夹" : L"新增菜单");
        ShowWindow(GetDlgItem(h, AddItem), state->tabs ? SW_HIDE : SW_SHOW);
        center_dialog_on_screen(h, state->owner);
        state->refresh(h, {0, -1});
        return TRUE;
    }
    if (m != WM_COMMAND || !state)
        return FALSE;
    auto pos = state->selected(h);
    auto [f, i] = pos;
    switch (LOWORD(w)) {
    case List:
        if (HIWORD(w) == LBN_SELCHANGE)
            state->show(h);
        break;
    case IDOK:
        state->update(h);
        EndDialog(h, IDOK);
        break;
    case IDCANCEL:
        EndDialog(h, IDCANCEL);
        break;
    case Update:
        state->update(h);
        state->refresh(h, pos);
        break;
    case Remove:
        if (f < 0)
            break;
        if (state->tabs)
            state->pages.erase(state->pages.begin() + f);
        else if (i < 0)
            state->folders.erase(state->folders.begin() + f);
        else
            state->folders[f].items.erase(state->folders[f].items.begin() + i);
        state->refresh(h, {f, -1});
        break;
    case Add:
        if (state->tabs) {
            Page p;
            p.text = edk::os::from_wide(L"新子夹");
            state->pages.push_back(std::move(p));
            pos = {int(state->pages.size()) - 1, -1};
        } else {
            Folder folder;
            folder.text = edk::os::from_wide(L"新菜单");
            state->folders.push_back(std::move(folder));
            pos = {int(state->folders.size()) - 1, -1};
        }
        state->refresh(h, pos);
        break;
    case AddItem:
        if (f >= 0 && !state->tabs) {
            Item item;
            item.text = edk::os::from_wide(L"新项目");
            auto &items = state->folders[f].items;
            items.push_back(std::move(item));
            state->refresh(h, {f, int(items.size()) - 1});
        }
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
} // namespace
abi::bool_t EDK_WINAPI edit_items(abi::hunit_t handle, int property, abi::bool_t *modified, void *) {
    if (!modified)
        return FALSE;
    *modified = FALSE;
    auto u = find(window_of(handle));
    if (!u)
        return FALSE;
    auto t = std::dynamic_pointer_cast<Tabs>(u);
    auto o = std::dynamic_pointer_cast<Outlook>(u);
    if (t ? property != int(Tabs::Items) : !o || property != int(Outlook::Items))
        return FALSE;
    try {
        HWND owner = resolve_dialog_owner(u->window);
        Editor e{bool(t), owner};
        if (t)
            e.pages = t->pages;
        else
            e.folders = o->folders;
        HMODULE module{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&dialog), &module);
        if (DialogBoxParamW(module, MAKEINTRESOURCEW(Dialog), owner, dialog,
                            reinterpret_cast<LPARAM>(&e)) != IDOK)
            return TRUE;
        if (t) {
            t->pages = std::move(e.pages);
            t->page_format = 3;
            t->dirty = true;
            t->pack();
            t->refresh();
        } else {
            o->folders = std::move(e.folders);
            o->version = 6;
            o->dirty = true;
            o->pack();
            o->refresh();
        }
        *modified = TRUE;
        return TRUE;
    } catch (const std::exception &) {
        return FALSE;
    }
}
} // namespace iext3
