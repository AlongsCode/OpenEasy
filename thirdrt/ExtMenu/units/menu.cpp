#include "menu.hpp"
#include <olectl.h>
#pragma comment(lib, "oleaut32")
namespace ExtMenu {
namespace {
struct MenuQuery {
    uint32_t form, command;
    char title[256];
    uint32_t unit, level;
    int visible;
};
LRESULT CALLBACK form_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR token, DWORD_PTR data) {
    auto *menu = reinterpret_cast<Menu *>(data);
    auto state = std::dynamic_pointer_cast<Menu>(find(menu->window));
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, form_proc, token);
        if (state)
            state->form = nullptr;
    } else if (state) {
        try {
            if (auto result = state->form_message(msg, w, l))
                return *result;
        } catch (const std::exception &e) {
            edk::host::report_error(e.what());
        }
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
UINT item_id(HMENU menu, int pos) {
    MENUITEMINFOW info{sizeof(info)};
    info.fMask = MIIM_ID;
    return GetMenuItemInfoW(menu, pos, TRUE, &info) ? info.wID : 0;
}
void fill(HDC dc, const RECT &r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void side_image(HDC dc, const RECT &r, const BandPicture &band) {
    auto stream = SHCreateMemStream(band.bytes.data(), UINT(band.bytes.size()));
    if (!stream)
        return;
    IPicture *pic{};
    OleLoadPicture(stream, LONG(band.bytes.size()), FALSE, __uuidof(IPicture), reinterpret_cast<void **>(&pic));
    stream->Release();
    if (!pic)
        return;
    OLE_XSIZE_HIMETRIC w{};
    OLE_YSIZE_HIMETRIC h{};
    pic->get_Width(&w);
    pic->get_Height(&h);
    LONG height = band.stretch ? r.bottom - r.top : std::max(1, MulDiv(h, GetDeviceCaps(dc, LOGPIXELSY), 2540));
    auto saved = SaveDC(dc);
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    pic->Render(dc, r.left, band.stretch ? r.top : r.bottom - height, r.right - r.left, height, 0, h, w, -h,
                nullptr);
    RestoreDC(dc, saved);
    pic->Release();
}
} // namespace
std::vector<MenuEntry> Menu::entries() const {
    std::vector<MenuEntry> result;
    MenuQuery query{id.form, menu_command_base};
    for (;
         query.command <= 0xffff && edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query));
         ++query.command)
        result.push_back({query.command, {id.form, query.unit}, query.level});
    return result;
}
std::vector<abi::munit> Menu::children(std::optional<abi::munit> parent) const {
    std::vector<abi::munit> result;
    auto items = entries();
    if (items.empty())
        return result;
    if (!parent) {
        unsigned root = items.front().level;
        for (auto &item : items)
            if (item.level == root)
                result.push_back(item.unit);
        return result;
    }
    if (parent->form_id != id.form)
        return result;
    auto it =
        std::find_if(items.begin(), items.end(), [&](auto &item) { return item.unit.unit_id == parent->unit_id; });
    if (it == items.end())
        return result;
    unsigned depth = it->level;
    for (++it; it != items.end() && it->level > depth; ++it)
        if (it->level == depth + 1)
            result.push_back(it->unit);
    return result;
}
Menu::~Menu() {
    restore();
    if (form)
        RemoveWindowSubclass(form, form_proc, reinterpret_cast<UINT_PTR>(this));
}
void Menu::apply(int p) {
    if (p == -1) {
        form = GetAncestor(window, GA_ROOT);
        if (!id.design) {
            SetWindowSubclass(form, form_proc, reinterpret_cast<UINT_PTR>(this),
                              reinterpret_cast<DWORD_PTR>(this));
            ShowWindow(window, SW_HIDE);
        }
    }
    if (p == ImageIndices)
        restore_icons();
    if (p == -1 || p == Font)
        set_font(Font);
    if (p == -1 || p == ImageList)
        icons.load(blob(ImageList));
    if ((p == -1 || p == BarBack) && form) {
        if (auto main = GetMenu(form)) {
            auto next =
                CreateSolidBrush(num(BarBack) == -16777216 ? GetSysColor(COLOR_MENU) : COLORREF(num(BarBack)));
            MENUINFO info{sizeof(info), MIM_BACKGROUND};
            info.hbrBack = next;
            if (SetMenuInfo(main, &info)) {
                auto &old = menu_brushes[main];
                if (old)
                    DeleteObject(old);
                old = next;
                DrawMenuBar(form);
            } else
                DeleteObject(next);
        }
    }
}
void Menu::set_icon(abi::munit item, int index) {
    if (item.form_id != id.form)
        return;
    auto it =
        std::find_if(index_map.begin(), index_map.end(), [&](auto &pair) { return pair.first == item.unit_id; });
    if (it != index_map.end())
        it->second = index;
    else
        index_map.emplace_back(item.unit_id, index);
}
void Menu::set_band(abi::munit item, edk::bytes_view picture, bool stretch) {
    if (item.form_id != id.form)
        return;
    if (picture.empty()) {
        bands.erase(item.unit_id);
        return;
    }
    bands[item.unit_id] = {edk::bytes(picture.data(), picture.data() + picture.size()), stretch};
}
void Menu::attach_popup(HMENU menu) {
    for (int i = 0; i < GetMenuItemCount(menu); ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_DATA | MIIM_STRING;
        wchar_t title[512]{};
        info.dwTypeData = title;
        info.cch = 511;
        if (!GetMenuItemInfoW(menu, i, TRUE, &info) || (info.fType & MFT_OWNERDRAW))
            continue;
        auto item = std::make_unique<Drawing>(Drawing{menu, info.wID, title, info.fType, info.dwItemData});
        auto id = reinterpret_cast<ULONG_PTR>(item.get());
        info.fMask = MIIM_FTYPE | MIIM_DATA;
        info.fType |= MFT_OWNERDRAW;
        info.dwItemData = id;
        if (SetMenuItemInfoW(menu, i, TRUE, &info))
            drawing_items.emplace(id, std::move(item));
    }
}
void Menu::restore() {
    for (auto &[key, item] : drawing_items)
        if (IsMenu(item->menu)) {
            for (int i = 0; i < GetMenuItemCount(item->menu); ++i) {
                MENUITEMINFOW info{sizeof(info)};
                info.fMask = MIIM_DATA | MIIM_FTYPE;
                if (GetMenuItemInfoW(item->menu, i, TRUE, &info) && info.dwItemData == key) {
                    info.fType = item->original_type;
                    info.dwItemData = item->original_data;
                    SetMenuItemInfoW(item->menu, i, TRUE, &info);
                    break;
                }
            }
        }
    drawing_items.clear();
    band_units.clear();
    for (auto [menu, brush] : menu_brushes) {
        if (IsMenu(menu)) {
            MENUINFO info{sizeof(info), MIM_BACKGROUND};
            SetMenuInfo(menu, &info);
        }
        DeleteObject(brush);
    }
    menu_brushes.clear();
}
void Menu::measure(MEASUREITEMSTRUCT &m, const Drawing &item) {
    auto dc = GetDC(form);
    auto previous = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SIZE size{};
    GetTextExtentPoint32W(dc, item.title.c_str(), int(item.title.size()), &size);
    SelectObject(dc, previous);
    ReleaseDC(form, dc);
    m.itemWidth = UINT(std::max(80L, size.cx + std::max(22L, icons.size().cx + 6) + 22));
    m.itemHeight =
        UINT(item.original_type & MFT_SEPARATOR ? 8 : std::max({20L, icons.size().cy + 6, size.cy + 6}));
}
void Menu::draw(DRAWITEMSTRUCT &d, const Drawing &item) {
    auto dc = d.hDC;
    auto r = d.rcItem;
    bool selected = (d.itemState & ODS_SELECTED) != 0;
    fill(dc, r, selected ? num(FocusColor) : num(MenuBack));
    int margin = std::max(22L, icons.size().cx + 6);
    RECT strip = r;
    strip.right = r.left + margin;
    fill(dc, strip, num(Gradient1));
    if (auto unit = band_units.find(item.menu); unit != band_units.end())
        if (auto band = bands.find(unit->second); band != bands.end())
            side_image(dc, strip, band->second);
    if (selected) {
        SetDCBrushColor(dc, num(FocusBorder));
        FrameRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    if (item.original_type & MFT_SEPARATOR) {
        int center = (r.top + r.bottom) / 2;
        fill(dc, {r.left + margin + 3, center, r.right - 4, center + 1}, num(Separator));
        return;
    }
    MenuQuery query{id.form, item.id};
    if (edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query))) {
        if (auto it =
                std::find_if(index_map.begin(), index_map.end(), [&](auto &i) { return i.first == query.unit; });
            it != index_map.end())
            icons.draw(dc, it->second, r.left + 3, (r.top + r.bottom - icons.size().cy) / 2);
    }
    if (d.itemState & ODS_CHECKED) {
        RECT check = strip;
        InflateRect(&check, -3, -3);
        DrawFrameControl(dc, &check, DFC_MENU, DFCS_MENUCHECK);
    }
    r.left += margin + 5;
    r.right -= 14;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, (d.itemState & ODS_DISABLED) ? num(DisabledText) : num(TextColor));
    auto old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    auto tab = item.title.find(L'\t');
    DrawTextW(dc, item.title.data(), tab == item.title.npos ? int(item.title.size()) : int(tab), &r,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    if (tab != item.title.npos)
        DrawTextW(dc, item.title.c_str() + tab + 1, -1, &r, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, old);
}
Reply Menu::form_message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITMENUPOPUP) {
        HMENU popup = reinterpret_cast<HMENU>(w);
        if (!HIWORD(l)) {
            attach_popup(popup);
            const auto items = entries();
            if (auto main = GetMenu(form))
                for (int i = 0; i < GetMenuItemCount(main); ++i)
                    if (GetSubMenu(main, i) == popup) {
                        size_t nth = 0;
                        for (auto &item : items)
                            if (item.level == items.front().level && nth++ == size_t(i)) {
                                band_units[popup] = item.unit.unit_id;
                                break;
                            }
                        break;
                    }
        }
    }
    if (m == WM_MEASUREITEM && l) {
        auto &d = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        auto it = drawing_items.find(d.itemData);
        if (it != drawing_items.end()) {
            measure(d, *it->second);
            return TRUE;
        }
    }
    if (m == WM_DRAWITEM && l) {
        auto &d = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        auto it = drawing_items.find(d.itemData);
        if (it != drawing_items.end()) {
            draw(d, *it->second);
            return TRUE;
        }
    }
    if (m == WM_MENUSELECT && l) {
        auto menu = reinterpret_cast<HMENU>(l);
        UINT cmd = HIWORD(w) & MF_POPUP ? item_id(menu, LOWORD(w)) : LOWORD(w);
        MenuQuery query{id.form, cmd};
        if (edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query))) {
            abi::event_notify2 e{};
            e.m_dwFormId = id.form;
            e.m_dwUnitId = id.unit;
            e.m_nEventIndex = 0;
            e.m_nArgCount = 1;
#ifdef EASY_SUPPORT_ERT
            auto type = static_cast<abi::data_type_t>(
                edk::host::notify(abi::NotifySys::NrsGetUnitDataType, id.form, query.unit));
            if ((type & 0xffffu) != (menu_type & 0xffffu))
                return {};
            e.m_arg[0].m_inf.m_dtDataType = type;
#else
            e.m_arg[0].m_inf.m_dtDataType = menu_type;
#endif
            e.m_arg[0].m_inf.m_unit = {id.form, query.unit};
            e.m_arg[0].m_dwState = abi::EventArgValueFlag::IsWinUnit;
            edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
        }
    }
    if (m == WM_EXITMENULOOP)
        fire(1);
    return {};
}
} // namespace ExtMenu