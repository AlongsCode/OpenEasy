#include "controls.hpp"
#include "properties.hpp"
#include <windowsx.h>

namespace vclbase {
namespace prop = property;
namespace {

void set_text(HWND window, std::string_view text) {
    SetWindowTextW(window, edk::os::to_wide(text).c_str());
}

void set_edit_case(HWND window, int value) {
    const LONG casing = value == 1 ? ES_UPPERCASE : value == 2 ? ES_LOWERCASE : 0;
    SetWindowLongW(window, GWL_STYLE, (GetWindowLongW(window,GWL_STYLE) & ~(ES_UPPERCASE | ES_LOWERCASE)) | casing);
}

void set_brush(HBRUSH& brush, COLORREF color) {
    HBRUSH next = CreateSolidBrush(color);
    if (auto previous = std::exchange(brush, next))
        DeleteObject(previous);
}

void set_tip(HWND tooltip, HWND target, std::wstring& stored, std::string_view text) {
    TOOLINFOW info{sizeof(info), TTF_IDISHWND | TTF_SUBCLASS, GetParent(target),
                   reinterpret_cast<UINT_PTR>(target)};
    SendMessageW(tooltip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&info));
    stored = edk::os::to_wide(text);
    if (!stored.empty()) {
        info.lpszText = stored.data();
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
    }
}

LRESULT CALLBACK mask_parent_proc(HWND owner, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto* state = reinterpret_cast<Control*>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(owner, mask_parent_proc, key);
    } else if ((msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORSTATIC) &&
               reinterpret_cast<HWND>(lp) == state->window && state->background) {
        auto dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc,property_color(state->num(prop::MaskEdit::TextColor), GetSysColor(COLOR_WINDOWTEXT)));
        SetBkColor(dc,property_color(state->num(prop::MaskEdit::BackColor), GetSysColor(COLOR_WINDOW)));
        return reinterpret_cast<LRESULT>(state->background);
    }
    return DefSubclassProc(owner,msg,wp,lp);
}

LRESULT CALLBACK labeled_edit_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    if (msg == WM_LBUTTONDBLCLK)
        reinterpret_cast<Control*>(data)->fire(1);
    return DefSubclassProc(window, msg, wp, lp);
}

void paint_nonvisual_design_icon(HWND window, HDC hdc, UINT bmp_id) {
    if (!window || !hdc) return;
    RECT rc{};
    GetClientRect(window, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    FillRect(hdc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);
    if (bmp_id == 0u) return;
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&paint_nonvisual_design_icon), &mod) || !mod) {
        return;
    }
    HBITMAP hbmp = static_cast<HBITMAP>(
        LoadImageW(mod, MAKEINTRESOURCEW(bmp_id), IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR));
    if (!hbmp) return;
    BITMAP bm{};
    if (GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
        HDC src_dc = CreateCompatibleDC(hdc);
        if (src_dc) {
            HGDIOBJ old_src = SelectObject(src_dc, hbmp);
            const int w = bm.bmWidth;
            const int h = bm.bmHeight;
            const int dx = rc.left + ((rc.right - rc.left) - w) / 2;
            const int dy = rc.top + ((rc.bottom - rc.top) - h) / 2;
            const COLORREF key = GetPixel(src_dc, 0, 0);
            TransparentBlt(hdc, dx, dy, w, h, src_dc, 0, 0, w, h, key);
            SelectObject(src_dc, old_src);
            DeleteDC(src_dc);
        }
    }
    DeleteObject(hbmp);
}

} // namespace

COLORREF property_color(int value, COLORREF fallback) {
    const auto raw = static_cast<unsigned>(value);
    if (raw == 0xff000000u)
        return fallback;
    if ((raw & 0xff000000u) == 0xff000000u || (raw & 0xff000000u) == 0x80000000u)
        return GetSysColor(raw & 0xffu);
    return static_cast<COLORREF>(raw & 0xffffffu);
}

Control::~Control() {
    if (tooltip && IsWindow(tooltip)) DestroyWindow(tooltip);
    if (background) DeleteObject(background);
    if (captionBackground) DeleteObject(captionBackground);
    if (labelFont) DeleteObject(labelFont);
    if (instance) CloseHandle(instance);
}

bool Control::nonvisual() const {
    return kind == Kind::ColorDialog || kind == Kind::FindDialog || kind == Kind::PictureDialog ||
        kind == Kind::SingleInstance;
}

LPCWSTR Control::window_class() const {
    switch (kind) {
    case Kind::Combo: {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_USEREX_CLASSES};
        InitCommonControlsEx(&controls);
        return WC_COMBOBOXEXW;
    }
    case Kind::MaskEdit: return WC_EDITW;
    case Kind::HotKey: return HOTKEY_CLASSW;
    case Kind::BitButton:
    case Kind::RadioGroup:
    case Kind::GifButton: return WC_BUTTONW;
    default: return WC_STATICW;
    }
}

DWORD Control::style() {
    switch (kind) {
    case Kind::Combo: {
        constexpr DWORD styles[]{CBS_SIMPLE, CBS_DROPDOWN, CBS_DROPDOWNLIST};
        return WS_TABSTOP | WS_VSCROLL | styles[std::clamp(num(prop::Combo::Type),0,2)];
    }
    case Kind::MaskEdit: return WS_TABSTOP | ES_AUTOHSCROLL;
    case Kind::HotKey: return WS_TABSTOP;
    case Kind::BitButton:
    case Kind::GifButton: return WS_TABSTOP | BS_PUSHBUTTON;
    case Kind::RadioGroup: return BS_GROUPBOX | WS_CLIPCHILDREN;
    case Kind::Grid:
    case Kind::ValueList: return WS_TABSTOP | SS_NOTIFY;
    case Kind::Splitter:
    case Kind::RbSplitter: return SS_NOTIFY;
    case Kind::Form:
    case Kind::Panel:
    case Kind::ScrollBox:
    case Kind::LabeledEdit: return WS_CLIPCHILDREN;
    default: return 0;
    }
}

DWORD Control::ex_style() {
    switch (kind) {
    case Kind::Grid: return num(prop::Grid::HasBorder) ? WS_EX_CLIENTEDGE : 0;
    case Kind::Panel:
    case Kind::Form:
    case Kind::RadioGroup:
    case Kind::LabeledEdit:
    case Kind::ScrollBox: return WS_EX_CONTROLPARENT;
    default: return 0;
    }
}

void Control::set_hint(std::string_view hint) {
    if (!tooltip)
        tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                  window, nullptr, GetModuleHandleW(nullptr), nullptr);
    set_tip(tooltip, edit ? edit : window, hintWide, hint);
}

std::string Control::window_text(HWND source) const {
    auto length = GetWindowTextLengthW(source);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    text.resize(GetWindowTextW(source, text.data(), length + 1));
    return edk::os::from_wide(text);
}

void Control::ensure_layout() {
    if (kind != Kind::LabeledEdit || edit)
        return;
    label = CreateWindowExW(0, WC_STATICW, L"", WS_CHILD | WS_VISIBLE | SS_NOTIFY | SS_CENTERIMAGE,
                            0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    edit = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                           0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetWindowSubclass(edit, labeled_edit_proc, 1, reinterpret_cast<DWORD_PTR>(this));
}

void Control::relayout() {
    RECT rect{};
    GetClientRect(window, &rect);
    const int width = rect.right;
    const int height = rect.bottom;
    if (kind == Kind::LabeledEdit && edit && label) {
        SIZE size{};
        const auto text = edk::os::to_wide(str(prop::LabeledEdit::Caption));
        HDC dc = GetDC(label);
        auto previous = SelectObject(dc, labelFont ? labelFont : GetStockObject(DEFAULT_GUI_FONT));
        GetTextExtentPoint32W(dc, text.data(), static_cast<int>(text.size()), &size);
        SelectObject(dc, previous);
        ReleaseDC(label, dc);
        const int w = std::clamp(static_cast<int>(size.cx) + 5, 0, width);
        const int h = std::clamp(static_cast<int>(size.cy) + 3, 0, height);
        switch (num(prop::LabeledEdit::LblPos)) {
        case 1: MoveWindow(label, 0, height-h, width, h, TRUE); MoveWindow(edit, 0, 0, width, height-h, TRUE); break;
        case 2: MoveWindow(label, 0, 0, w, height, TRUE); MoveWindow(edit, w, 0, width-w, height, TRUE); break;
        case 3: MoveWindow(label, width-w, 0, w, height, TRUE); MoveWindow(edit, 0, 0, width-w, height, TRUE); break;
        default: MoveWindow(label, 0, 0, width, h, TRUE); MoveWindow(edit, 0, h, width, height-h, TRUE); break;
        }
    }
    if (kind == Kind::RadioGroup && !radioButtons.empty()) {
        const int count = static_cast<int>(radioButtons.size());
        const int columns = std::clamp(num(prop::RadioGroup::Columns), 1, count);
        const int rows = (count + columns - 1) / columns;
        const int cellWidth = std::max(width - 18, 0) / columns;
        const int cellHeight = std::max(height - 22, 0) / rows;
        for (int index = 0; index < count; ++index) {
            MoveWindow(radioButtons[index], 9 + (index / rows) * cellWidth, 17 + (index % rows) * cellHeight,
                       cellWidth, cellHeight, TRUE);
        }
    }
}

void Control::apply(int property) {
    const auto changed = [=](std::initializer_list<int> fields) {
        return property < 0 || std::find(fields.begin(), fields.end(), property) != fields.end();
    };
    struct Update {
        bool& value;
        bool previous;
        explicit Update(bool& value) : value(value), previous(std::exchange(value, true)) {}
        ~Update() { value = previous; }
    } update(updating);

    if (nonvisual() && !id.design && property < 0) ShowWindow(window, SW_HIDE);
    switch (kind) {
    case Kind::Form:
        if (changed({prop::Form::BackColor})) set_brush(background, property_color(num(prop::Form::BackColor)));
        break;
    case Kind::Panel: {
        using namespace prop::Panel;
        if (changed({Border})) set_border(window, num(Border));
        if (changed({BkColor})) set_brush(background, property_color(num(BkColor)));
        if (changed({BkImage})) load_images(property);
        if (property >= 0 && changed({Align})) dock_children();
        break;
    }
    case Kind::LabeledEdit: {
        using namespace prop::LabeledEdit;
        ensure_layout();
        if (changed({Border})) set_border(edit, num(Border));
        if (changed({Content})) set_text(edit, str(Content));
        if (changed({BkColor})) set_brush(background, property_color(num(BkColor), GetSysColor(COLOR_WINDOW)));
        if (changed({TxtFont})) update_font(edit, font, blob(TxtFont));
        if (changed({Caption})) set_text(label, str(Caption));
        if (changed({CaptionBkColor})) set_brush(captionBackground, property_color(num(CaptionBkColor)));
        if (changed({CaptionTxtFont})) update_font(label, labelFont, blob(CaptionTxtFont));
        if (changed({IsShowHint,Hint})) set_hint(num(IsShowHint) ? str(Hint) : "");
        if (changed({IsCaptionHint,CaptionHint})) set_tip(tooltip, label, captionHintWide, num(IsCaptionHint) ? str(CaptionHint) : "");
        if (changed({ReadOnly})) SendMessageW(edit, EM_SETREADONLY, num(ReadOnly), 0);
        if (changed({Maxlength})) SendMessageW(edit, EM_SETLIMITTEXT, std::max(0, num(Maxlength)), 0);
        if (changed({CharCase})) set_edit_case(edit, num(CharCase));
        relayout();
        break;
    }
    case Kind::MaskEdit: {
        using namespace prop::MaskEdit;
        if (property < 0) SetWindowSubclass(owner,mask_parent_proc,reinterpret_cast<UINT_PTR>(window),
                                            reinterpret_cast<DWORD_PTR>(this));
        if (changed({Border,BevelEdges,beLeft,beTop,beRight,beBottom})) set_border(window, num(Border));
        if (changed({ReadOnly})) SendMessageW(window, EM_SETREADONLY, num(ReadOnly), 0);
        if (changed({CharCase})) set_edit_case(window, (3 - num(CharCase)) % 3);
        if (changed({EditMask,Text})) {
            if (!str(EditMask).empty()) {
                auto formatted = edit_mask::format(str(EditMask), edk::os::to_wide(str(Text)));
                str(Text) = edk::os::from_wide(formatted);
                SetWindowTextW(window, formatted.c_str());
            } else if (changed({Text})) {
                set_text(window, str(Text));
            }
        }
        if (changed({TxtFont})) set_font(TxtFont);
        if (changed({BackColor})) set_brush(background, property_color(num(BackColor), GetSysColor(COLOR_WINDOW)));
        break;
    }
    case Kind::BitButton: {
        using namespace prop::BitButton;
        if (changed({Caption})) set_text(window, str(Caption));
        if (changed({Font})) set_font(Font);
        if (changed({Glyph})) load_images(property);
        if (property == prop::BitButton::Kind && num(prop::BitButton::Kind) > 0)
            image.reset();
        constexpr const wchar_t* captions[] = {
            L"", L"确定", L"取消", L"帮助", L"是", L"否", L"关闭", L"终止", L"重试", L"忽略", L"全部"};
        if (changed({Caption,prop::BitButton::Kind}) && str(Caption).empty()) {
            const auto index = static_cast<unsigned>(num(prop::BitButton::Kind));
            if (index < std::size(captions)) SetWindowTextW(window, captions[index]);
        }
        break;
    }
    case Kind::RadioGroup: {
        using namespace prop::RadioGroup;
        if (changed({Caption})) set_text(window, str(Caption));
        if (changed({Ctl3D})) set_border(window, num(Ctl3D) ? 1 : 0);
        if (changed({BackColor})) set_brush(background, property_color(num(BackColor)));
        if (changed({Items})) {
            for (auto button : radioButtons) DestroyWindow(button);
            radioButtons.clear();
            for (const auto& item : split_lines(str(Items))) {
                const auto style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON |
                                   (radioButtons.empty() ? WS_GROUP : 0);
                auto button = CreateWindowExW(0, WC_BUTTONW, edk::os::to_wide(item).c_str(), style,
                    0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
                radioButtons.push_back(button);
            }
        }
        if (changed({Font,Items})) {
            set_font(Font);
            for (auto button : radioButtons)
                SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        }
        if (changed({Items,ItemIndex}))
            for (unsigned i = 0; i < radioButtons.size(); ++i)
                SendMessageW(radioButtons[i], BM_SETCHECK, i == static_cast<unsigned>(num(ItemIndex)) ? BST_CHECKED : BST_UNCHECKED, 0);
        relayout();
        break;
    }
    case Kind::HotKey: {
        using namespace prop::HotKey;
        if (changed({prop::HotKey::HotKey,Modifiers,hkShift,hkCtrl,hkAlt,hkExt,InvalidKeys,
                     hcNone,hcShift,hcCtrl,hcAlt,hcShiftCtrl,hcShiftAlt,hcCtrlAlt,hcShiftCtrlAlt})) {
            if (property == Modifiers || property == InvalidKeys) {
                const int start = property == Modifiers ? hkShift : hcNone;
                const int end = property == Modifiers ? hkExt : hcShiftCtrlAlt;
                for (int index = start; index <= end; ++index)
                    num(index) = (num(property) & (1 << (index - start))) != 0;
            }
            num(Modifiers) = num(hkShift) * HOTKEYF_SHIFT | num(hkCtrl) * HOTKEYF_CONTROL |
                             num(hkAlt) * HOTKEYF_ALT | num(hkExt) * HOTKEYF_EXT;
            num(InvalidKeys) = 0;
            for (int i = hcNone; i <= hcShiftCtrlAlt; ++i)
                if (num(i)) num(InvalidKeys) |= 1 << (i - hcNone);
            SendMessageW(window, HKM_SETRULES, num(InvalidKeys), num(Modifiers));
            SendMessageW(window, HKM_SETHOTKEY, MAKEWORD(num(prop::HotKey::HotKey), num(Modifiers)), 0);
        }
        break;
    }
    case Kind::ScrollBox:
        if (changed({prop::ScrollBox::Border})) set_border(window, num(prop::ScrollBox::Border));
        if (changed({prop::ScrollBox::Color})) set_brush(background, property_color(num(prop::ScrollBox::Color)));
        scroll_box(WM_SIZE, 0);
        break;
    case Kind::Splitter:
        if (changed({prop::Splitter::BkColor})) set_brush(background, property_color(num(prop::Splitter::BkColor)));
        if (property >= 0 && changed({prop::Splitter::Align})) dock_children();
        break;
    case Kind::RbSplitter:
        if (property >= 0 && changed({prop::RbSplitter::Align})) dock_children();
        break;
    case Kind::SingleInstance: {
        using namespace prop::SingleInstance;
        if (changed({IDText}) && !id.design) {
            auto key = edk::os::to_wide(str(IDText));
            for (auto& ch : key)
                if (ch == L'\\') ch = L'_';
            auto name = L"EasyVCLBase-" + key;
            if (instance) CloseHandle(instance);
            instance = !key.empty() ? CreateMutexW(nullptr, FALSE, name.c_str()) : nullptr;
            num(InstanceExist) = instance && GetLastError() == ERROR_ALREADY_EXISTS;
        }
        break;
    }
    case Kind::GifButton: {
        using namespace prop::GifButton;
        if (changed({Caption})) set_text(window, str(Caption));
        if (changed({Font})) set_font(Font);
        if (changed({Gif1,Gif2})) load_images(property);
        break;
    }
    default: break;
    }
    InvalidateRect(window, nullptr, TRUE);
}

void Control::snapshot(int property) {
    switch (kind) {
    case Kind::LabeledEdit:
        if (property == prop::LabeledEdit::Content || property < 0) str(prop::LabeledEdit::Content) = window_text(edit);
        break;
    case Kind::MaskEdit:
        if (property == prop::MaskEdit::Text || property < 0) str(prop::MaskEdit::Text) = window_text(window);
        break;
    case Kind::HotKey: {
        using namespace prop::HotKey;
        const auto state = SendMessageW(window, HKM_GETHOTKEY, 0, 0);
        num(prop::HotKey::HotKey) = LOBYTE(state);
        num(Modifiers) = HIBYTE(state);
        for (int i = hkShift; i <= hkExt; ++i)
            num(i) = (num(Modifiers) & (1 << (i - hkShift))) != 0;
        break;
    }
    default: break;
    }
}

abi::mdata_inf Control::event_int(int value) {
    abi::mdata_inf result{};
    result.m_dtDataType = abi::sdt_int;
    result.m_int = value;
    return result;
}

abi::mdata_inf Control::event_text(const char* text) {
    abi::mdata_inf result{};
    result.m_dtDataType = abi::sdt_text;
    result.m_pText = const_cast<char*>(text);
    return result;
}

bool Control::emit(int event, std::initializer_list<abi::mdata_inf> values) {
    if (!ready || id.design)
        return true;
    abi::event_notify2 data{};
    data.m_dwFormId = id.form;
    data.m_dwUnitId = id.unit;
    data.m_nEventIndex = event;
    data.m_nArgCount = static_cast<int>(values.size());
    int i = 0;
    for (const auto& arg : values) data.m_arg[i++].m_inf = arg;
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&data));
    return !(handled && data.m_blHasRetVal && !data.m_infRetData.m_bool);
}

Reply Control::parent(UINT msg, WPARAM wp, LPARAM) {
    if (msg == WM_SIZE && alignment() && GetParent(window) == owner) dock_children();
    if (msg != WM_COMMAND || updating)
        return {};
    switch (kind) {
    case Kind::BitButton:
    case Kind::GifButton:
        if (HIWORD(wp) == BN_CLICKED) fire(0);
        break;
    case Kind::MaskEdit:
        if (HIWORD(wp) == EN_CHANGE) {
            snapshot(prop::MaskEdit::Text);
            fire(1);
        }
        break;
    case Kind::HotKey:
        if (HIWORD(wp) == EN_CHANGE) { snapshot(-1); fire(0); }
        break;
    default: break;
    }
    return {};
}

Reply Control::message(UINT msg, WPARAM wp, LPARAM lp) {
    if (kind == Kind::MaskEdit && msg == WM_NCDESTROY)
        RemoveWindowSubclass(owner,mask_parent_proc,reinterpret_cast<UINT_PTR>(window));
    if (kind == Kind::MaskEdit && msg == WM_KILLFOCUS && ready && !id.design)
        validate_mask();
    if (msg == 0x806F) {
        if (kind == Kind::Form || kind == Kind::Panel || kind == Kind::ScrollBox)
            dock_owned();
        if (kind == Kind::ScrollBox)
            scroll_box(WM_SIZE, 0);
        return {};
    }
    if (msg == WM_SIZE) {
        relayout();
        if (kind == Kind::Form || kind == Kind::Panel || kind == Kind::ScrollBox)
            dock_owned();
        if (kind == Kind::ScrollBox) return scroll_box(msg, wp);
    }
    if (kind == Kind::ScrollBox && (msg == WM_HSCROLL || msg == WM_VSCROLL))
        return scroll_box(msg, wp);
    if (kind == Kind::MaskEdit && msg == WM_CHAR)
        return mask_input(wp);
    if (kind == Kind::Splitter || kind == Kind::RbSplitter)
        if (auto result = splitter(msg, wp, lp)) return result;
    if (kind == Kind::LabeledEdit && (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORSTATIC)) {
        const bool isLabel = reinterpret_cast<HWND>(lp) == label;
        const int foreground = isLabel ? prop::LabeledEdit::CaptionFntColor : prop::LabeledEdit::ContentColor;
        auto dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc, property_color(num(foreground), GetSysColor(COLOR_WINDOWTEXT)));
        SetBkColor(dc, property_color(num(isLabel ? prop::LabeledEdit::CaptionBkColor : prop::LabeledEdit::BkColor),
                                      isLabel ? GetSysColor(COLOR_BTNFACE) : GetSysColor(COLOR_WINDOW)));
        if (auto brush = isLabel ? captionBackground : background) return reinterpret_cast<LRESULT>(brush);
    }
    if (kind == Kind::RadioGroup && msg == WM_CTLCOLORBTN && background) {
        SetBkColor(reinterpret_cast<HDC>(wp), property_color(num(prop::RadioGroup::BackColor)));
        return reinterpret_cast<LRESULT>(background);
    }
    if (msg == WM_COMMAND && !updating) {
        const auto source = reinterpret_cast<HWND>(lp);
        if (kind == Kind::LabeledEdit) {
            if (source == edit && HIWORD(wp) == EN_CHANGE) { snapshot(prop::LabeledEdit::Content); fire(0); }
            if (source == label && HIWORD(wp) == STN_CLICKED) fire(2);
            if (source == label && HIWORD(wp) == STN_DBLCLK) fire(3);
        } else if (kind == Kind::RadioGroup && HIWORD(wp) == BN_CLICKED) {
            const auto found = std::find(radioButtons.begin(), radioButtons.end(), source);
            if (found != radioButtons.end()) {
                num(prop::RadioGroup::ItemIndex) = static_cast<int>(found - radioButtons.begin());
                fire(0);
            }
        }
    }
    if (nonvisual() && id.design) {
        UINT bmp_id = 0u;
        switch (kind) {
        case Kind::ColorDialog: bmp_id = 105u; break;
        case Kind::FindDialog: bmp_id = 106u; break;
        case Kind::PictureDialog: bmp_id = 112u; break;
        case Kind::SingleInstance: bmp_id = 116u; break;
        default: break;
        }
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            paint_nonvisual_design_icon(window, dc, bmp_id);
            EndPaint(window, &paint);
            return 0;
        }
        if (msg == WM_PRINTCLIENT) {
            paint_nonvisual_design_icon(window, reinterpret_cast<HDC>(wp), bmp_id);
            return 0;
        }
    }
    const bool surface = kind == Kind::Form || kind == Kind::Panel || kind == Kind::ScrollBox ||
                         kind == Kind::Splitter || kind == Kind::RbSplitter ||
                         kind == Kind::BitButton || kind == Kind::GifButton;
    if (glyph_message(msg,wp)) return 0;
    if ((kind == Kind::BitButton || kind == Kind::GifButton) &&
        (msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_ENABLE || msg == WM_LBUTTONDOWN ||
         msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED)) {
        InvalidateRect(window, nullptr, FALSE);
    }
    if (surface) {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) {
            PAINTSTRUCT paint{};
            auto dc = BeginPaint(window, &paint);
            paint_surface(dc);
            EndPaint(window, &paint);
            return 0;
        }
        if (msg == WM_PRINTCLIENT) { paint_surface(reinterpret_cast<HDC>(wp)); return 0; }
    }
    return {};
}

} // namespace vclbase




