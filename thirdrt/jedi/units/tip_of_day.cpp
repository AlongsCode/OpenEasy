#include "units.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>

namespace jedi {
namespace {
enum ChildId { Heading = 100, Content, OnStartup, NextTip };

constexpr int kDlgClientW = 390;
constexpr int kDlgClientH = 250;
constexpr int kCardLeft = 10;
constexpr int kCardTop = 10;
constexpr int kSidebarW = 52;
constexpr int kHeaderH = 44;

std::wstring_view display_or(std::wstring_view value, std::wstring_view fallback) {
    return value.empty() ? fallback : value;
}

std::vector<std::wstring> split_tips(std::wstring_view content) {
    std::vector<std::wstring> tips;
    while (!content.empty()) {
        auto end = content.find_first_of(L"\r\n");
        tips.emplace_back(content.substr(0, end));
        if (end == std::wstring_view::npos)
            break;
        content.remove_prefix(end + (content.substr(end, 2) == L"\r\n" ? 2 : 1));
    }
    return tips;
}

void show_tip(HWND dialog, TipOfDay &unit) {
    SetDlgItemTextW(dialog, Content, unit.tips.empty() ? L"" : unit.tips[unit.current].c_str());
    InvalidateRect(dialog, nullptr, FALSE);
}

HFONT create_default_ui_font(int point_height, bool bold, LPCWSTR face = L"Microsoft YaHei UI") {
    LOGFONTW lf{};
    lf.lfHeight = -point_height;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    return CreateFontIndirectW(&lf);
}

void draw_lightbulb(HDC dc, int cx, int cy) {
    // 光芒短线（与原版每日一贴灯泡图标视觉对齐）
    HPEN ray_pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 160));
    auto old_pen = SelectObject(dc, ray_pen);
    constexpr int rays[][4] = {
        {0, -18, 0, -14}, {-12, -13, -9, -10}, {12, -13, 9, -10},
        {-16, -2, -12, -2}, {16, -2, 12, -2}, {-12, 8, -9, 6}, {12, 8, 9, 6}
    };
    for (const auto &r : rays) {
        MoveToEx(dc, cx + r[0], cy + r[1], nullptr);
        LineTo(dc, cx + r[2], cy + r[3]);
    }
    SelectObject(dc, old_pen);
    DeleteObject(ray_pen);

    // 灯泡主体（黄底黑边）
    HBRUSH bulb_br = CreateSolidBrush(RGB(255, 240, 96));
    HPEN dark_pen = CreatePen(PS_SOLID, 1, RGB(32, 32, 32));
    auto old_br = SelectObject(dc, bulb_br);
    old_pen = SelectObject(dc, dark_pen);
    Ellipse(dc, cx - 9, cy - 11, cx + 10, cy + 8);
    Rectangle(dc, cx - 5, cy + 5, cx + 6, cy + 10);
    SelectObject(dc, old_br);
    DeleteObject(bulb_br);

    // 金属灯座
    HBRUSH base_br = CreateSolidBrush(RGB(192, 192, 192));
    old_br = SelectObject(dc, base_br);
    Rectangle(dc, cx - 4, cy + 9, cx + 5, cy + 14);
    SelectObject(dc, old_br);
    DeleteObject(base_br);

    // 灯泡内的感叹号
    MoveToEx(dc, cx, cy - 7, nullptr);
    LineTo(dc, cx, cy);
    MoveToEx(dc, cx + 1, cy - 7, nullptr);
    LineTo(dc, cx + 1, cy);
    SetPixel(dc, cx, cy + 2, RGB(32, 32, 32));
    SetPixel(dc, cx + 1, cy + 2, RGB(32, 32, 32));
    SelectObject(dc, old_pen);
    DeleteObject(dark_pen);
}

void add_control(HWND dialog, LPCWSTR cls, std::wstring_view text, DWORD style, int id, RECT rect,
                 HFONT font = nullptr) {
    HWND control = CreateWindowExW(0, cls, std::wstring(text).c_str(), WS_CHILD | WS_VISIBLE | style,
                                   rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                                   dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                   GetModuleHandleW(nullptr), nullptr);
    SendMessageW(control, WM_SETFONT,
                 reinterpret_cast<WPARAM>(font ? font : GetStockObject(DEFAULT_GUI_FONT)), FALSE);
}

void initialize(HWND dialog, TipOfDay &unit) {
    using P = TipOfDay::Property;

    // 精确按像素设置对话框尺寸（约 406×287，与原版 TJvForm 每日一贴一致）并居中显示
    RECT desired{0, 0, kDlgClientW, kDlgClientH};
    AdjustWindowRectEx(&desired, static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_STYLE)), FALSE,
                       static_cast<DWORD>(GetWindowLongPtrW(dialog, GWL_EXSTYLE)));
    const int win_w = desired.right - desired.left;
    const int win_h = desired.bottom - desired.top;
    RECT ref{};
    HWND owner = GetWindow(dialog, GW_OWNER);
    if (owner && IsWindowVisible(owner))
        GetWindowRect(owner, &ref);
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &ref, 0);
    const int pos_x = ref.left + ((ref.right - ref.left) - win_w) / 2;
    const int pos_y = ref.top + ((ref.bottom - ref.top) - win_h) / 2;
    SetWindowPos(dialog, nullptr, pos_x, pos_y, win_w, win_h, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT client{};
    GetClientRect(dialog, &client);
    constexpr int margin = 10, button_w = 78, button_h = 25, gap = 8;
    const int right = client.right - margin;
    const int bottom = client.bottom - margin;
    const int buttons_top = bottom - button_h;
    const int card_bottom = buttons_top - 10;
    const int text_left = kCardLeft + kSidebarW + 10;
    const int text_right = right - 10;

    auto title = edk::os::to_wide(unit.str(P::Title));
    SetWindowTextW(dialog, std::wstring(display_or(title, L"每日一贴")).c_str());

    update_font(nullptr, unit.heading, unit.blob(P::HeaderFont));
    if (!unit.heading)
        unit.heading = create_default_ui_font(18, true, L"宋体");
    update_font(nullptr, unit.body, unit.blob(P::TipsFont));
    if (!unit.body)
        unit.body = create_default_ui_font(13, false, L"Microsoft YaHei UI");

    auto header = edk::os::to_wide(unit.str(P::Header));
    add_control(dialog, L"STATIC", display_or(header, L"你知道吗？"), SS_LEFT | SS_CENTERIMAGE, Heading,
                {text_left, kCardTop + 4, text_right, kCardTop + kHeaderH - 4}, unit.heading);
    add_control(dialog, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, Content,
                {text_left, kCardTop + kHeaderH + 10, text_right, card_bottom - 8}, unit.body);

    if (!unit.num(P::HideCheckBox)) {
        auto check = edk::os::to_wide(unit.str(P::CheckBoxText));
        add_control(dialog, L"BUTTON", display_or(check, L"在启动时显示"), BS_AUTOCHECKBOX | WS_TABSTOP,
                    OnStartup, {margin, buttons_top + 4, right - 2 * (button_w + gap) - 4, bottom - 2});
        CheckDlgButton(dialog, OnStartup, unit.num(P::ShowOnStartup) ? BST_CHECKED : BST_UNCHECKED);
    }
    int button_right = right;
    if (unit.num(P::CloseVisible)) {
        auto close = edk::os::to_wide(unit.str(P::CloseText));
        add_control(dialog, L"BUTTON", display_or(close, L"关闭 (&C)"), BS_DEFPUSHBUTTON | WS_TABSTOP,
                    IDCANCEL, {button_right - button_w, buttons_top, button_right, bottom});
        EnableWindow(GetDlgItem(dialog, IDCANCEL), !unit.num(P::CloseDisabled));
        button_right -= button_w + gap;
    }
    if (unit.num(P::NextVisible)) {
        auto next = edk::os::to_wide(unit.str(P::NextText));
        add_control(dialog, L"BUTTON", display_or(next, L"下一帖 (&N)"), BS_PUSHBUTTON | WS_TABSTOP, NextTip,
                    {button_right - button_w, buttons_top, button_right, bottom});
        EnableWindow(GetDlgItem(dialog, NextTip), !unit.num(P::NextDisabled) && !unit.tips.empty());
    }
    show_tip(dialog, unit);
}

INT_PTR CALLBACK dialog_proc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    auto unit = reinterpret_cast<TipOfDay *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        unit = reinterpret_cast<TipOfDay *>(lparam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(unit));
        try {
            initialize(dialog, *unit);
        } catch (const std::exception &error) {
            edk::host::report_error(error.what());
            EndDialog(dialog, -1);
        }
        return TRUE;
    }
    if (!unit)
        return FALSE;
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(dialog, &ps);
        RECT client{};
        GetClientRect(dialog, &client);
        const int card_right = client.right - kCardLeft;
        const int card_bottom = client.bottom - 10 - 25 - 10;
        RECT card{kCardLeft, kCardTop, card_right, card_bottom};
        // 右侧白底卡片 + 左侧灰色灯泡栏 + 标题分隔线
        RECT sidebar{card.left + 1, card.top + 1, card.left + kSidebarW, card.bottom - 1};
        RECT content_bg{card.left + kSidebarW, card.top + 1, card.right - 1, card.bottom - 1};
        HBRUSH gray_br = CreateSolidBrush(RGB(128, 128, 128));
        HBRUSH white_br = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &sidebar, gray_br);
        FillRect(dc, &content_bg, white_br);
        DeleteObject(gray_br);
        DeleteObject(white_br);

        draw_lightbulb(dc, (sidebar.left + sidebar.right) / 2, sidebar.top + 28);

        HPEN sep_pen = CreatePen(PS_SOLID, 1, RGB(180, 180, 180));
        auto old_pen = SelectObject(dc, sep_pen);
        MoveToEx(dc, content_bg.left, card.top + kHeaderH, nullptr);
        LineTo(dc, content_bg.right, card.top + kHeaderH);
        SelectObject(dc, old_pen);
        DeleteObject(sep_pen);

        DrawEdge(dc, &card, EDGE_SUNKEN, BF_RECT);
        EndPaint(dialog, &ps);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case IDCANCEL:
            EndDialog(dialog, 0);
            return TRUE;
        case NextTip:
            if (!unit->tips.empty()) {
                unit->current = (unit->current + 1) % unit->tips.size();
                show_tip(dialog, *unit);
            }
            return TRUE;
        case OnStartup:
            unit->num(TipOfDay::ShowOnStartup) = IsDlgButtonChecked(dialog, OnStartup) == BST_CHECKED;
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dialog, 0);
        return TRUE;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORDLG: {
        auto dc = reinterpret_cast<HDC>(wparam);
        if (message == WM_CTLCOLORSTATIC) {
            int id = GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
            if (id == Heading || id == Content) {
                SetDCBrushColor(dc, RGB(255, 255, 255));
                SetBkColor(dc, RGB(255, 255, 255));
                SetTextColor(
                    dc, win_color(unit->num(id == Heading ? TipOfDay::HeaderColor : TipOfDay::TipsColor)));
                return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
            }
        }
        auto color = win_color(unit->num(TipOfDay::Color));
        SetDCBrushColor(dc, color);
        SetBkColor(dc, color);
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    }
    return FALSE;
}
} // namespace

TipOfDay::~TipOfDay() {
    if (heading)
        DeleteObject(heading);
    if (body)
        DeleteObject(body);
}

void paint_tip_design_icon(HWND window, HDC hdc) {
    if (!window || !hdc) return;
    RECT rc{};
    GetClientRect(window, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    FillRect(hdc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&paint_tip_design_icon), &mod) || !mod) {
        return;
    }
    HBITMAP hbmp = static_cast<HBITMAP>(
        LoadImageW(mod, MAKEINTRESOURCEW(105u), IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR));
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

void TipOfDay::apply(int property) {
    if (property == -1 && !id.design)
        ShowWindow(window, SW_HIDE);
    if (id.design && window)
        InvalidateRect(window, nullptr, FALSE);
}

Reply TipOfDay::message(UINT msg, WPARAM wp, LPARAM) {
    if (!id.design)
        return {};
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        paint_tip_design_icon(window, dc);
        EndPaint(window, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        paint_tip_design_icon(window, reinterpret_cast<HDC>(wp));
        return 0;
    }
    return {};
}

bool TipOfDay::load(std::string_view path) {
    std::ifstream input(std::filesystem::path(edk::os::to_wide(path)), std::ios::binary);
    if (!input)
        return false;
    std::string content{std::istreambuf_iterator<char>{input}, {}};
    if (input.bad())
        return false;
    str(Tips) = std::move(content);
    return true;
}

bool TipOfDay::save(std::string_view path) {
    std::ofstream output(std::filesystem::path(edk::os::to_wide(path)), std::ios::binary);
    if (!output)
        return false;
    const auto &content = str(Tips);
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
    output.close();
    return output.good();
}

bool TipOfDay::execute() {
    if (!window || id.design)
        return false;
    fire(0);
    tips = split_tips(edk::os::to_wide(str(Tips)));
    current = tips.empty() ? 0 : current % tips.size();
    struct alignas(DWORD) {
        DLGTEMPLATE header;
        WORD menu{}, window_class{}, title{};
    } tpl{{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER, 0, 0, 0, 0, 200, 130}};
    const auto status =
        DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &tpl.header, GetAncestor(window, GA_ROOT),
                                dialog_proc, reinterpret_cast<LPARAM>(this));
    fire(1);
    return status != -1;
}
} // namespace jedi
