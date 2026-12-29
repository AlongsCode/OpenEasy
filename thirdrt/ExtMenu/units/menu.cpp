#include "menu.hpp"
#include <olectl.h>
#include <utility>
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "msimg32")
namespace ExtMenu {
namespace {
struct MenuQuery {
    uint32_t form, command;
    char title[256];
    uint32_t unit, level;
    int visible;
};
struct ColorPalette {
    COLORREF menu_back;
    COLORREF gradient1;
    COLORREF gradient2;
    COLORREF focus_color;
    COLORREF bar_focus1;
    COLORREF bar_focus2;
    COLORREF text_color;
    COLORREF focus_border;
    COLORREF separator;
    COLORREF disabled_text;
};
constexpr ColorPalette kSchemes[] = {
    // 1: 蓝色
    {0x00F7F8F9, 0x00FFEFE3, 0x00E4AE88, 0x00C2EEFF, 0x00CCF4FF, 0x009DD7FF, 0x00000000, 0x00800000, 0x00CB8C6A,
     0x008D8D8D},
    // 2: 灰色
    {0x00F7F8F9, 0x00F7F8F9, 0x00CCD4D7, 0x00D2BDB6, 0x00D2BDB6, 0x00D2BDB6, 0x00000000, 0x006A240A, 0x00A6A6A6,
     0x008D8D8D},
    // 3: 雅绿
    {0x00F7F8F9, 0x00FFFFFF, 0x0098B198, 0x00B1E9D7, 0x00FFFFFF, 0x0098B198, 0x00000000, 0x00666600, 0x0080A080,
     0x008D8D8D},
    // 4: 粉红
    {0x00F5ECFF, 0x00FFFFFF, 0x00C080FF, 0x00DAC1FF, 0x00FFFFFF, 0x00C080FF, 0x00000000, 0x00000080, 0x000060C0,
     0x00513793},
    // 5: 青春
    {0x00F5EBED, 0x00FFFFFF, 0x00FDAEC6, 0x00FCC7F0, 0x00FFFFFF, 0x00FDAEC6, 0x00000000, 0x00A00000, 0x00BB5040,
     0x00C68692},
    // 6: 古朴
    {0x00D7EBFF, 0x00A4D1FF, 0x000060C0, 0x00637BED, 0x00A4D1FF, 0x000060C0, 0x00000000, 0x00000080, 0x000060C0,
     0x000060C0},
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
void fill(HDC dc, const RECT &r, COLORREF c) {
    if (r.right <= r.left || r.bottom <= r.top)
        return;
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
COLORREF blend_color(COLORREF a, COLORREF b, int weight_a, int weight_b) {
    int total = weight_a + weight_b;
    if (total <= 0)
        return a;
    int r = (GetRValue(a) * weight_a + GetRValue(b) * weight_b) / total;
    int g = (GetGValue(a) * weight_a + GetGValue(b) * weight_b) / total;
    int bl = (GetBValue(a) * weight_a + GetBValue(b) * weight_b) / total;
    return RGB(r, g, bl);
}
void gradient_fill_h(HDC dc, const RECT &r, COLORREF left_color, COLORREF right_color) {
    if (r.right <= r.left || r.bottom <= r.top)
        return;
    if (left_color == right_color) {
        fill(dc, r, left_color);
        return;
    }
    TRIVERTEX v[2]{};
    v[0].x = r.left;
    v[0].y = r.top;
    v[0].Red = COLOR16(GetRValue(left_color) << 8);
    v[0].Green = COLOR16(GetGValue(left_color) << 8);
    v[0].Blue = COLOR16(GetBValue(left_color) << 8);
    v[1].x = r.right;
    v[1].y = r.bottom;
    v[1].Red = COLOR16(GetRValue(right_color) << 8);
    v[1].Green = COLOR16(GetGValue(right_color) << 8);
    v[1].Blue = COLOR16(GetBValue(right_color) << 8);
    GRADIENT_RECT gr{0, 1};
    GradientFill(dc, v, 2, &gr, 1, GRADIENT_FILL_RECT_H);
}
void draw_checkmark(HDC dc, const RECT &box, COLORREF color) {
    int cx = (box.left + box.right) / 2;
    int cy = (box.top + box.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    if (!pen)
        return;
    auto old = SelectObject(dc, pen);
    for (int dy = 0; dy <= 1; ++dy) {
        MoveToEx(dc, cx - 3, cy - 1 + dy, nullptr);
        LineTo(dc, cx - 1, cy + 1 + dy);
        LineTo(dc, cx + 4, cy - 4 + dy);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}
std::wstring strip_mnemonics(std::wstring_view text) {
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'&') {
            if (i + 1 < text.size() && text[i + 1] == L'&') {
                out.push_back(L'&');
                ++i;
            }
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}
std::wstring decode_face_name(const char *raw, size_t max_len) {
    size_t len = strnlen(raw, max_len);
    if (!len)
        return {};
    auto convert_cp = [&](UINT cp, DWORD flags) -> std::wstring {
        int needed = MultiByteToWideChar(cp, flags, raw, int(len), nullptr, 0);
        if (needed <= 0)
            return {};
        std::wstring result(size_t(needed), L'\0');
        if (MultiByteToWideChar(cp, flags, raw, int(len), result.data(), needed) <= 0)
            return {};
        return result;
    };
    if (auto utf8 = convert_cp(CP_UTF8, MB_ERR_INVALID_CHARS); !utf8.empty())
        return utf8;
    if (auto gbk = convert_cp(936, 0); !gbk.empty())
        return gbk;
    return convert_cp(CP_ACP, 0);
}
LOGFONTW system_menu_logfont() {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
        return ncm.lfMenuFont;
    LOGFONTW lf{};
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
    return lf;
}
} // namespace

BandPicture::BandPicture(BandPicture &&other) noexcept
    : bytes(std::move(other.bytes)), stretch(other.stretch), bitmap(std::exchange(other.bitmap, nullptr)),
      width(std::exchange(other.width, 0)), height(std::exchange(other.height, 0)),
      scaled(std::exchange(other.scaled, nullptr)), scaled_height(std::exchange(other.scaled_height, 0)) {}

BandPicture &BandPicture::operator=(BandPicture &&other) noexcept {
    if (this != &other) {
        release_bitmaps();
        bytes = std::move(other.bytes);
        stretch = other.stretch;
        bitmap = std::exchange(other.bitmap, nullptr);
        width = std::exchange(other.width, 0);
        height = std::exchange(other.height, 0);
        scaled = std::exchange(other.scaled, nullptr);
        scaled_height = std::exchange(other.scaled_height, 0);
    }
    return *this;
}

BandPicture::~BandPicture() {
    release_bitmaps();
}

void BandPicture::release_bitmaps() noexcept {
    if (scaled) {
        DeleteObject(scaled);
        scaled = nullptr;
    }
    scaled_height = 0;
    if (bitmap) {
        DeleteObject(bitmap);
        bitmap = nullptr;
    }
    width = 0;
    height = 0;
}

bool BandPicture::decode(COLORREF fallback_bg) {
    release_bitmaps();
    if (bytes.empty())
        return false;
    IStream *stream = SHCreateMemStream(bytes.data(), UINT(bytes.size()));
    if (!stream)
        return false;
    IPicture *pic{};
    HRESULT hr = OleLoadPicture(stream, LONG(bytes.size()), FALSE, __uuidof(IPicture), reinterpret_cast<void **>(&pic));
    stream->Release();
    if (FAILED(hr) || !pic)
        return false;

    OLE_XSIZE_HIMETRIC him_w{};
    OLE_YSIZE_HIMETRIC him_h{};
    pic->get_Width(&him_w);
    pic->get_Height(&him_h);

    int px_w = 0;
    int px_h = 0;
    SHORT pic_type = PICTYPE_NONE;
    if (SUCCEEDED(pic->get_Type(&pic_type)) && pic_type == PICTYPE_BITMAP) {
        OLE_HANDLE h{};
        if (SUCCEEDED(pic->get_Handle(&h)) && h) {
            BITMAP bm{};
            auto hbm = reinterpret_cast<HBITMAP>(static_cast<INT_PTR>(h));
            if (GetObjectW(hbm, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
                px_w = bm.bmWidth;
                px_h = bm.bmHeight;
            }
        }
    }

    HDC screen = GetDC(nullptr);
    if (!screen) {
        pic->Release();
        return false;
    }
    if (px_w <= 0 || px_h <= 0) {
        px_w = std::max(1, MulDiv(him_w, GetDeviceCaps(screen, LOGPIXELSX), 2540));
        px_h = std::max(1, MulDiv(him_h, GetDeviceCaps(screen, LOGPIXELSY), 2540));
    }

    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(screen, px_w, px_h) : nullptr;
    if (mem && bmp) {
        auto old = SelectObject(mem, bmp);
        fill(mem, {0, 0, px_w, px_h}, fallback_bg);
        pic->Render(mem, 0, 0, px_w, px_h, 0, him_h, him_w, -him_h, nullptr);
        SelectObject(mem, old);
        bitmap = bmp;
        width = px_w;
        height = px_h;
    } else if (bmp) {
        DeleteObject(bmp);
    }
    if (mem)
        DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    pic->Release();
    return bitmap != nullptr;
}

HBITMAP BandPicture::ensure_scaled(HDC ref_dc, int target_height) {
    if (!bitmap || width <= 0 || height <= 0 || target_height <= 0)
        return nullptr;
    if (target_height == height)
        return bitmap;
    if (scaled && scaled_height == target_height)
        return scaled;
    if (scaled) {
        DeleteObject(scaled);
        scaled = nullptr;
        scaled_height = 0;
    }
    HDC src = CreateCompatibleDC(ref_dc);
    HDC dst = CreateCompatibleDC(ref_dc);
    HBITMAP out = (src && dst) ? CreateCompatibleBitmap(ref_dc, width, target_height) : nullptr;
    if (src && dst && out) {
        auto old_src = SelectObject(src, bitmap);
        auto old_dst = SelectObject(dst, out);
        SetStretchBltMode(dst, HALFTONE);
        SetBrushOrgEx(dst, 0, 0, nullptr);
        StretchBlt(dst, 0, 0, width, target_height, src, 0, 0, width, height, SRCCOPY);
        SelectObject(dst, old_dst);
        SelectObject(src, old_src);
        scaled = out;
        scaled_height = target_height;
    } else if (out) {
        DeleteObject(out);
    }
    if (src)
        DeleteDC(src);
    if (dst)
        DeleteDC(dst);
    return scaled;
}

std::vector<MenuEntry> Menu::entries() const {
    std::vector<MenuEntry> result;
    MenuQuery query{id.form, menu_command_base};
    for (; query.command <= 0xffff && edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query));
         ++query.command)
        result.push_back({query.command, {id.form, query.unit}, query.level, query.visible != 0});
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
    if (default_menu_font) {
        DeleteObject(default_menu_font);
        default_menu_font = nullptr;
    }
    if (form)
        RemoveWindowSubclass(form, form_proc, reinterpret_cast<UINT_PTR>(this));
}

void Menu::apply_color_scheme(int scheme) {
    if (scheme < 1 || scheme > int(std::size(kSchemes)))
        return;
    const auto &p = kSchemes[scheme - 1];
    num(MenuBack) = int(p.menu_back);
    num(Gradient1) = int(p.gradient1);
    num(Gradient2) = int(p.gradient2);
    num(FocusColor) = int(p.focus_color);
    num(BarFocus1) = int(p.bar_focus1);
    num(BarFocus2) = int(p.bar_focus2);
    num(TextColor) = int(p.text_color);
    num(FocusBorder) = int(p.focus_border);
    num(Separator) = int(p.separator);
    num(DisabledText) = int(p.disabled_text);
}

void Menu::after_change(int p) {
    if (p == ColorScheme) {
        apply_color_scheme(num(ColorScheme));
        return;
    }
    switch (p) {
    case MenuBack:
    case TextColor:
    case DisabledText:
    case FocusColor:
    case Gradient1:
    case Gradient2:
    case BarFocus1:
    case BarFocus2:
    case FocusBorder:
    case Separator:
        num(ColorScheme) = 0;
        break;
    default:
        break;
    }
}

void Menu::rebuild_font() {
    HFONT next{};
    const auto &data = blob(Font);
    if (data.size() == sizeof(LOGFONTA)) {
        LOGFONTA stored{};
        std::memcpy(&stored, data.data(), sizeof(stored));
        auto face = decode_face_name(stored.lfFaceName, LF_FACESIZE);
        bool has_any = !face.empty() || stored.lfHeight != 0 || stored.lfWeight != 0 || stored.lfItalic != 0 ||
                       stored.lfUnderline != 0 || stored.lfStrikeOut != 0;
        if (has_any) {
            LOGFONTW lf = system_menu_logfont();
            if (stored.lfHeight != 0)
                lf.lfHeight = stored.lfHeight;
            lf.lfWidth = stored.lfWidth;
            // Menu items are always rendered horizontally in single-line rows.
            lf.lfEscapement = 0;
            lf.lfOrientation = 0;
            lf.lfWeight = stored.lfWeight ? stored.lfWeight : FW_NORMAL;
            lf.lfItalic = stored.lfItalic ? 1 : 0;
            lf.lfUnderline = stored.lfUnderline ? 1 : 0;
            lf.lfStrikeOut = stored.lfStrikeOut ? 1 : 0;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
            lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
            lf.lfQuality = CLEARTYPE_QUALITY;
            lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
            if (!face.empty())
                wcsncpy_s(lf.lfFaceName, face.c_str(), _TRUNCATE);
            next = CreateFontIndirectW(&lf);
        }
    }
    if (window)
        SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(next ? next : effective_font()), TRUE);
    if (auto old = std::exchange(font, next))
        DeleteObject(old);
}

HFONT Menu::effective_font() {
    if (font)
        return font;
    if (!default_menu_font) {
        LOGFONTW lf = system_menu_logfont();
        lf.lfEscapement = 0;
        lf.lfOrientation = 0;
        lf.lfQuality = CLEARTYPE_QUALITY;
        default_menu_font = CreateFontIndirectW(&lf);
    }
    return default_menu_font ? default_menu_font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
}

void Menu::invalidate_layout() {
    ++layout_gen;
}

void Menu::sync_bar_back() {
    if (!form)
        return;
    HMENU main = GetMenu(form);
    if (!main)
        return;
    last_main_menu = main;
    auto next = CreateSolidBrush(num(BarBack) == -16777216 ? GetSysColor(COLOR_MENU) : COLORREF(num(BarBack)));
    if (!next)
        return;
    MENUINFO info{sizeof(info), MIM_BACKGROUND};
    info.hbrBack = next;
    if (SetMenuInfo(main, &info)) {
        auto &old = menu_brushes[main];
        if (old)
            DeleteObject(old);
        old = next;
        DrawMenuBar(form);
    } else {
        DeleteObject(next);
    }
}

void Menu::apply(int p) {
    if (p == -1) {
        form = GetAncestor(window, GA_ROOT);
        if (!id.design && form) {
            SetWindowSubclass(form, form_proc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this));
            ShowWindow(window, SW_HIDE);
        }
    }
    if (p == ImageIndices)
        restore_icons();
    if (p == -1 || p == Font) {
        rebuild_font();
        invalidate_layout();
    }
    if (p == -1 || p == ImageList) {
        icons.load(blob(ImageList));
        invalidate_layout();
    }
    if (p == -1 || p == BarBack)
        sync_bar_back();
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
        if (bands.erase(item.unit_id) > 0)
            invalidate_layout();
        return;
    }
    BandPicture band;
    band.bytes = edk::bytes(picture.data(), picture.data() + picture.size());
    band.stretch = stretch;
    if (band.decode(COLORREF(num(MenuBack)))) {
        bands[item.unit_id] = std::move(band);
    } else {
        bands.erase(item.unit_id);
    }
    invalidate_layout();
}

void Menu::prune_dead_menus() {
    for (auto it = drawing_items.begin(); it != drawing_items.end();) {
        if (!IsMenu(it->second->menu))
            it = drawing_items.erase(it);
        else
            ++it;
    }
    for (auto it = band_units.begin(); it != band_units.end();) {
        if (!IsMenu(it->first))
            it = band_units.erase(it);
        else
            ++it;
    }
    for (auto it = popup_gens.begin(); it != popup_gens.end();) {
        if (!IsMenu(it->first))
            it = popup_gens.erase(it);
        else
            ++it;
    }
    for (auto it = menu_brushes.begin(); it != menu_brushes.end();) {
        if (!IsMenu(it->first)) {
            DeleteObject(it->second);
            it = menu_brushes.erase(it);
        } else {
            ++it;
        }
    }
}

std::optional<uint32_t> Menu::resolve_popup_unit(HMENU popup, const std::vector<MenuEntry> &items, int depth) const {
    if (!popup || items.empty() || depth > 8)
        return std::nullopt;
    int item_count = GetMenuItemCount(popup);
    // Primary resolution: match any leaf command ID inside this popup and walk up to its parent menu unit.
    // Works for menu bar popups, nested submenus, hidden menus, right-click context menus, and tray menus.
    for (int i = 0; i < item_count; ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_FTYPE;
        if (!GetMenuItemInfoW(popup, i, TRUE, &info))
            continue;
        if (!info.hSubMenu && !(info.fType & MFT_SEPARATOR) && info.wID >= menu_command_base) {
            for (size_t idx = 0; idx < items.size(); ++idx) {
                if (items[idx].command == info.wID) {
                    unsigned child_level = items[idx].level;
                    for (size_t k = idx; k > 0; --k) {
                        if (items[k - 1].level < child_level)
                            return items[k - 1].unit.unit_id;
                    }
                    break;
                }
            }
        }
    }
    // If this popup contains only submenus, resolve via the first submenu's parent and walk up one more level.
    for (int i = 0; i < item_count; ++i) {
        if (HMENU sub = GetSubMenu(popup, i)) {
            if (auto sub_unit = resolve_popup_unit(sub, items, depth + 1)) {
                for (size_t idx = 0; idx < items.size(); ++idx) {
                    if (items[idx].unit.unit_id == *sub_unit) {
                        unsigned sub_level = items[idx].level;
                        for (size_t k = idx; k > 0; --k) {
                            if (items[k - 1].level < sub_level)
                                return items[k - 1].unit.unit_id;
                        }
                        break;
                    }
                }
            }
        }
    }
    // Fallback: match against visible top-level menu bar entries.
    if (form) {
        if (HMENU main = GetMenu(form)) {
            unsigned root_level = items.front().level;
            for (int i = 0; i < GetMenuItemCount(main); ++i) {
                if (GetSubMenu(main, i) == popup) {
                    size_t nth = 0;
                    for (const auto &entry : items) {
                        if (entry.level == root_level && entry.visible) {
                            if (nth++ == size_t(i))
                                return entry.unit.unit_id;
                        }
                    }
                    break;
                }
            }
        }
    }
    return std::nullopt;
}

BandPicture *Menu::find_band(HMENU popup) {
    auto u = band_units.find(popup);
    if (u == band_units.end())
        return nullptr;
    auto b = bands.find(u->second);
    if (b == bands.end() || !b->second.bitmap || b->second.width <= 0 || b->second.height <= 0)
        return nullptr;
    return &b->second;
}

const BandPicture *Menu::find_band(HMENU popup) const {
    auto u = band_units.find(popup);
    if (u == band_units.end())
        return nullptr;
    auto b = bands.find(u->second);
    if (b == bands.end() || !b->second.bitmap || b->second.width <= 0 || b->second.height <= 0)
        return nullptr;
    return &b->second;
}

int Menu::popup_total_height(HMENU popup, HDC dc, const RECT &item_rect) const {
    int sum_h = 0;
    for (const auto &[key, entry] : drawing_items) {
        if (entry->menu == popup)
            sum_h += int(entry->measured_height);
    }
    int client_h = 0;
    if (HWND menu_hwnd = WindowFromDC(dc)) {
        RECT cr{};
        if (GetClientRect(menu_hwnd, &cr) && cr.bottom > cr.top)
            client_h = cr.bottom - cr.top;
    }
    int total = sum_h > 0 ? sum_h : client_h;
    if (client_h > 0 && client_h > total && (client_h - total) <= 8)
        total = client_h;
    if (item_rect.bottom > total)
        total = item_rect.bottom;
    return std::max(1, total);
}

void Menu::attach_popup(HMENU menu) {
    const auto items = entries();
    bool need_remeasure = (popup_gens[menu] != layout_gen);
    bool had_ownerdraw = false;
    int item_count = GetMenuItemCount(menu);
    for (int i = 0; i < item_count; ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_DATA | MIIM_STRING | MIIM_SUBMENU;
        wchar_t title[512]{};
        info.dwTypeData = title;
        info.cch = 511;
        if (!GetMenuItemInfoW(menu, i, TRUE, &info))
            continue;
        if (info.fType & MFT_OWNERDRAW) {
            had_ownerdraw = true;
            auto existing = drawing_items.find(info.dwItemData);
            if (existing != drawing_items.end() && need_remeasure)
                existing->second->measured_height = 0;
            continue;
        }
        uint32_t unit_id = 0;
        if (info.hSubMenu) {
            if (auto resolved = resolve_popup_unit(info.hSubMenu, items))
                unit_id = *resolved;
        } else if (!(info.fType & MFT_SEPARATOR) && info.wID >= menu_command_base) {
            for (const auto &entry : items) {
                if (entry.command == info.wID) {
                    unit_id = entry.unit.unit_id;
                    break;
                }
            }
        }
        auto item =
            std::make_unique<Drawing>(Drawing{menu, info.wID, unit_id, title, info.fType, info.dwItemData, 0});
        auto key = reinterpret_cast<ULONG_PTR>(item.get());
        MENUITEMINFOW owner{sizeof(owner)};
        owner.fMask = MIIM_FTYPE | MIIM_DATA;
        owner.fType = info.fType | MFT_OWNERDRAW;
        owner.dwItemData = key;
        if (SetMenuItemInfoW(menu, i, TRUE, &owner))
            drawing_items.emplace(key, std::move(item));
    }
    if (had_ownerdraw && need_remeasure) {
        // Win32 caches per-item (cxItem, cyItem) on each kernel MENUITEM until the item is
        // re-inserted. RemoveMenu (never DeleteMenu, to keep submenus intact) + InsertMenuItemW
        // preserves every item's ID, submenu, state, type, and dwItemData while resetting cached
        // dimensions so Windows immediately sends fresh WM_MEASUREITEM callbacks.
        int count = GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW cur{sizeof(cur)};
            cur.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_DATA | MIIM_CHECKMARKS | MIIM_BITMAP;
            if (!GetMenuItemInfoW(menu, i, TRUE, &cur))
                continue;
            if (RemoveMenu(menu, i, MF_BYPOSITION))
                InsertMenuItemW(menu, i, TRUE, &cur);
        }
    }
    popup_gens[menu] = layout_gen;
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
    popup_gens.clear();
    for (auto [menu, brush] : menu_brushes) {
        if (IsMenu(menu)) {
            MENUINFO info{sizeof(info), MIM_BACKGROUND};
            SetMenuInfo(menu, &info);
        }
        DeleteObject(brush);
    }
    menu_brushes.clear();
    last_main_menu = nullptr;
}

void Menu::measure(MEASUREITEMSTRUCT &m, Drawing &item) {
    const auto *band = find_band(item.menu);
    const LONG band_w = band ? band->width : 0;
    const SIZE icon_sz = icons.size();
    const LONG icon_w = std::max(16L, icon_sz.cx);
    const LONG icon_h = std::max(16L, icon_sz.cy);
    const LONG gutter_w = icon_w + 6;

    if (item.original_type & MFT_SEPARATOR) {
        m.itemWidth = UINT(band_w + gutter_w + 16);
        m.itemHeight = 6;
        item.measured_height = m.itemHeight;
        return;
    }

    auto dc = GetDC(form);
    auto previous = SelectObject(dc, effective_font());
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    LONG text_h = tm.tmHeight > 0 ? tm.tmHeight : 16;

    auto tab = item.title.find(L'\t');
    std::wstring caption = strip_mnemonics(tab == item.title.npos ? std::wstring_view(item.title)
                                                                  : std::wstring_view(item.title.data(), tab));
    SIZE cap_sz{};
    if (!caption.empty())
        GetTextExtentPoint32W(dc, caption.c_str(), int(caption.size()), &cap_sz);

    SIZE key_sz{};
    bool has_shortcut = (tab != item.title.npos && tab + 1 < item.title.size());
    if (has_shortcut) {
        auto key_sv = std::wstring_view(item.title).substr(tab + 1);
        GetTextExtentPoint32W(dc, key_sv.data(), int(key_sv.size()), &key_sz);
    }
    SelectObject(dc, previous);
    ReleaseDC(form, dc);

    LONG text_w = cap_sz.cx + (has_shortcut ? (20 + key_sz.cx) : 0);
    m.itemWidth = UINT(std::max<LONG>(80, band_w + gutter_w + 5 + text_w + 12));
    m.itemHeight = UINT(std::max<LONG>({16L, icon_h, text_h, cap_sz.cy}) + 8);
    item.measured_height = m.itemHeight;
}

void Menu::draw(DRAWITEMSTRUCT &d, const Drawing &item) {
    HDC dc = d.hDC;
    RECT r = d.rcItem;
    const bool selected = (d.itemState & ODS_SELECTED) != 0;
    const bool disabled = (d.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
    const bool checked = (d.itemState & ODS_CHECKED) != 0;

    // 1. Optional continuous full-height sidebar picture column (to the LEFT of the icon gutter).
    if (auto *band = find_band(item.menu)) {
        const int band_w = band->width;
        const int item_h = r.bottom - r.top;
        if (band_w > 0 && item_h > 0) {
            const int total_h = popup_total_height(item.menu, dc, r);
            HDC mem = CreateCompatibleDC(dc);
            if (mem) {
                if (band->stretch) {
                    if (HBITMAP scaled = band->ensure_scaled(dc, total_h)) {
                        auto old = SelectObject(mem, scaled);
                        int src_y = std::clamp<int>(r.top, 0, std::max(0, total_h - 1));
                        int copy_h = std::min(item_h, total_h - src_y);
                        if (copy_h > 0)
                            BitBlt(dc, r.left, r.top, band_w, copy_h, mem, 0, src_y, SRCCOPY);
                        if (copy_h < item_h)
                            fill(dc, {r.left, r.top + copy_h, r.left + band_w, r.bottom}, COLORREF(num(MenuBack)));
                        SelectObject(mem, old);
                    }
                } else {
                    auto old = SelectObject(mem, band->bitmap);
                    const int pic_h = band->height;
                    // Bottom-aligned continuous vertical tiling matching original ExtMenu.fne.
                    int src_y = ((r.top - total_h) % pic_h + pic_h) % pic_h;
                    int drawn = 0;
                    while (drawn < item_h) {
                        int chunk = std::min(item_h - drawn, pic_h - src_y);
                        BitBlt(dc, r.left, r.top + drawn, band_w, chunk, mem, 0, src_y, SRCCOPY);
                        drawn += chunk;
                        src_y = 0;
                    }
                    SelectObject(mem, old);
                }
                DeleteDC(mem);
            }
            r.left += band_w;
        }
    }

    const SIZE icon_sz = icons.size();
    const LONG icon_w = std::max(16L, icon_sz.cx);
    const LONG gutter_w = icon_w + 6;
    RECT gutter = {r.left, r.top, std::min(r.right, r.left + gutter_w), r.bottom};
    RECT body = {gutter.right, r.top, r.right, r.bottom};

    const bool is_sep = (item.original_type & MFT_SEPARATOR) != 0;
    const COLORREF menu_back = COLORREF(num(MenuBack));
    const COLORREF grad1 = COLORREF(num(Gradient1));
    const COLORREF grad2 = COLORREF(num(Gradient2));
    const COLORREF focus_bg = COLORREF(num(FocusColor));
    const COLORREF focus_border = COLORREF(num(FocusBorder));

    // 2. Opaque background + horizontal gradient bar / focus highlight.
    if (selected && !disabled && !is_sep) {
        fill(dc, r, focus_bg);
        SetDCBrushColor(dc, focus_border);
        FrameRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    } else {
        gradient_fill_h(dc, gutter, grad1, grad2);
        fill(dc, body, menu_back);
    }

    // 3. Separator line.
    if (is_sep) {
        int cy = (r.top + r.bottom) / 2;
        LONG sep_left = (grad1 == grad2 && grad1 == menu_back) ? (r.left + 2) : (gutter.right + 5);
        fill(dc, {sep_left, cy, std::max(sep_left, r.right - 2), cy + 1}, COLORREF(num(Separator)));
        return;
    }

    // 4. Icon & checkmark inside the icon gutter.
    int icon_idx = -1;
    uint32_t unit_id = item.unit_id;
    if (!unit_id && item.id >= menu_command_base) {
        MenuQuery query{id.form, item.id};
        if (edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query)))
            unit_id = query.unit;
    }
    if (unit_id) {
        auto it = std::find_if(index_map.begin(), index_map.end(), [&](const auto &i) { return i.first == unit_id; });
        if (it != index_map.end())
            icon_idx = it->second;
    }
    const int icon_count = icons.handle ? ImageList_GetImageCount(icons.handle) : 0;
    const bool has_icon = (icon_idx >= 0 && icon_idx < icon_count);

    if (checked) {
        LONG box_w = has_icon ? std::min<LONG>(gutter_w - 4, icon_sz.cx + 4) : std::min<LONG>(gutter_w - 4, 20);
        LONG box_h = has_icon ? std::min<LONG>(r.bottom - r.top - 4, icon_sz.cy + 4) : std::min<LONG>(r.bottom - r.top - 4, 20);
        LONG box_s = has_icon ? 0 : std::min(box_w, box_h);
        if (!has_icon) {
            box_w = box_s;
            box_h = box_s;
        }
        LONG bx = gutter.left + (gutter_w - box_w) / 2;
        LONG by = r.top + (r.bottom - r.top - box_h) / 2;
        RECT check_box = {bx, by, bx + box_w, by + box_h};
        if (check_box.right > check_box.left && check_box.bottom > check_box.top) {
            COLORREF box_fill = selected ? blend_color(focus_bg, focus_border, 4, 1)
                                         : blend_color(focus_bg, menu_back, 3, 2);
            fill(dc, check_box, box_fill);
            SetDCBrushColor(dc, disabled ? COLORREF(num(DisabledText)) : focus_border);
            FrameRect(dc, &check_box, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }

    if (has_icon) {
        int ix = gutter.left + (gutter_w - icon_sz.cx) / 2;
        int iy = r.top + (r.bottom - r.top - icon_sz.cy) / 2;
        if (disabled) {
            if (HICON hico = ImageList_GetIcon(icons.handle, icon_idx, ILD_TRANSPARENT)) {
                DrawStateW(dc, nullptr, nullptr, reinterpret_cast<LPARAM>(hico), 0, ix, iy, icon_sz.cx, icon_sz.cy,
                           DST_ICON | DSS_DISABLED);
                DestroyIcon(hico);
            }
        } else {
            icons.draw(dc, icon_idx, ix, iy);
        }
    } else if (checked) {
        draw_checkmark(dc, gutter, disabled ? COLORREF(num(DisabledText)) : COLORREF(num(TextColor)));
    }

    // 5. Crisp horizontal caption + right-aligned shortcut.
    RECT text_rc = r;
    text_rc.left = gutter.right + 5;
    text_rc.right = std::max(text_rc.left, r.right - 16);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? COLORREF(num(DisabledText)) : COLORREF(num(TextColor)));
    auto old_font = SelectObject(dc, effective_font());
    UINT cap_flags = DT_LEFT | DT_SINGLELINE | DT_VCENTER;
    if (d.itemState & ODS_NOACCEL)
        cap_flags |= DT_HIDEPREFIX;
    auto tab = item.title.find(L'\t');
    DrawTextW(dc, item.title.data(), tab == item.title.npos ? int(item.title.size()) : int(tab), &text_rc, cap_flags);
    if (tab != item.title.npos && tab + 1 < item.title.size())
        DrawTextW(dc, item.title.c_str() + tab + 1, -1, &text_rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

Reply Menu::form_message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITMENUPOPUP) {
        HMENU popup = reinterpret_cast<HMENU>(w);
        if (!HIWORD(l) && IsMenu(popup)) {
            prune_dead_menus();
            if (form && GetMenu(form) != last_main_menu)
                sync_bar_back();
            const auto items = entries();
            if (auto resolved = resolve_popup_unit(popup, items))
                band_units[popup] = *resolved;
            else
                band_units.erase(popup);
            attach_popup(popup);
        }
    }
    if (m == WM_MEASUREITEM && l) {
        auto &d = *reinterpret_cast<MEASUREITEMSTRUCT *>(l);
        if (d.CtlType == ODT_MENU) {
            auto it = drawing_items.find(d.itemData);
            if (it != drawing_items.end()) {
                measure(d, *it->second);
                return TRUE;
            }
        }
    }
    if (m == WM_DRAWITEM && l) {
        auto &d = *reinterpret_cast<DRAWITEMSTRUCT *>(l);
        if (d.CtlType == ODT_MENU) {
            auto it = drawing_items.find(d.itemData);
            if (it != drawing_items.end()) {
                draw(d, *it->second);
                return TRUE;
            }
        }
    }
    if (m == WM_MENUSELECT && l) {
        auto menu = reinterpret_cast<HMENU>(l);
        UINT flags = HIWORD(w);
        if (!(flags & MF_MOUSESELECT) && flags == 0xFFFF)
            return {};
        uint32_t target_unit = 0;
        if (flags & MF_POPUP) {
            if (HMENU sub = GetSubMenu(menu, LOWORD(w))) {
                const auto items = entries();
                if (auto resolved = resolve_popup_unit(sub, items))
                    target_unit = *resolved;
            }
        } else {
            UINT cmd = LOWORD(w);
            if (cmd >= menu_command_base) {
                MenuQuery query{id.form, cmd};
                if (edk::host::notify(abi::NotifySys::NrsGetMenuItemInfo, abi::NotifyPtr(&query)))
                    target_unit = query.unit;
            }
        }
        if (target_unit) {
            abi::event_notify2 e{};
            e.m_dwFormId = id.form;
            e.m_dwUnitId = id.unit;
            e.m_nEventIndex = 0;
            e.m_nArgCount = 1;
#ifdef EASY_SUPPORT_ERT
            auto type = static_cast<abi::data_type_t>(
                edk::host::notify(abi::NotifySys::NrsGetUnitDataType, id.form, target_unit));
            if ((type & 0xffffu) != (menu_type & 0xffffu))
                return {};
            e.m_arg[0].m_inf.m_dtDataType = type;
#else
            e.m_arg[0].m_inf.m_dtDataType = menu_type;
#endif
            e.m_arg[0].m_inf.m_unit = {id.form, target_unit};
            e.m_arg[0].m_dwState = abi::EventArgValueFlag::IsWinUnit;
            edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
        }
    }
    if (m == WM_EXITMENULOOP)
        fire(1);
    return {};
}
} // namespace ExtMenu
