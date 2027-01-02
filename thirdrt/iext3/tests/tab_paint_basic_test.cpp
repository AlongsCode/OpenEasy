#include "../components.hpp"
#include "../units/controls.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern "C" abi::notify_ret_t EDK_WINAPI iext3_ProcessNotifyLib(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);
extern "C" void EDK_WINAPI iext3_fn_PageCtrl_AddPage(abi::mdata_inf *, int, abi::mdata_inf *);
extern "C" void EDK_WINAPI iext3_fn_PageCtrl_SetTabBackColors(abi::mdata_inf *, int, abi::mdata_inf *);

namespace {
void check(bool ok, const char *msg) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

std::unordered_map<abi::hunit_t, HWND> g_units;
abi::hunit_t g_next_unit = 100;

abi::notify_ret_t EDK_WINAPI mock_host(abi::NotifySys msg, abi::notify_param_t a, abi::notify_param_t) {
    switch (msg) {
    case abi::NotifySys::NasCreateCwndObjectFromHwnd: {
        abi::hunit_t id = g_next_unit++;
        g_units[id] = reinterpret_cast<HWND>(a);
        return id;
    }
    case abi::NotifySys::NasGetHwndOfCwndObject: {
        auto it = g_units.find(static_cast<abi::hunit_t>(a));
        return it == g_units.end() ? 0 : reinterpret_cast<abi::notify_ret_t>(it->second);
    }
    case abi::NotifySys::NrsMalloc:
        return reinterpret_cast<abi::notify_ret_t>(std::malloc(static_cast<size_t>(a)));
    case abi::NotifySys::NrsMfree:
        std::free(reinterpret_cast<void *>(a));
        return 1;
    case abi::NotifySys::NrsRuntimeErr:
        check(false, reinterpret_cast<const char *>(a));
        break;
    default:
        break;
    }
    return 0;
}

struct Surface {
    int w{}, h{};
    std::vector<DWORD> pixels; // BGRX from 32bpp DIB (top-down)

    COLORREF at(int x, int y) const {
        check(x >= 0 && x < w && y >= 0 && y < h, "pixel coords in bounds");
        DWORD p = pixels[size_t(y) * w + x];
        return RGB((p >> 16) & 0xFF, (p >> 8) & 0xFF, p & 0xFF);
    }

    bool has_color(RECT rc, COLORREF target) const {
        int l = std::max(0, int(rc.left));
        int t = std::max(0, int(rc.top));
        int r = std::min(w, int(rc.right));
        int b = std::min(h, int(rc.bottom));
        for (int y = t; y < b; ++y)
            for (int x = l; x < r; ++x)
                if (at(x, y) == target)
                    return true;
        return false;
    }
};

Surface render_print_client(HWND hwnd) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    Surface s{rc.right - rc.left, rc.bottom - rc.top};
    check(s.w > 0 && s.h > 0, "valid client rect");
    s.pixels.resize(size_t(s.w) * s.h);

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = s.w;
    bmi.bmiHeader.biHeight = -s.h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits{};
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    check(bmp && bits, "CreateDIBSection");
    HGDIOBJ old = SelectObject(mem, bmp);
    SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem), PRF_CLIENT);
    std::memcpy(s.pixels.data(), bits, s.pixels.size() * sizeof(DWORD));
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return s;
}

void set_int_prop(abi::pfn_notify_property_changed_t change, abi::hunit_t unit, int prop, int value) {
    abi::unit_property_value v{};
    v.m_int = value;
    change(unit, prop, &v, nullptr);
}

int get_int_prop(abi::pfn_get_property_data_t get, abi::hunit_t unit, int prop) {
    abi::unit_property_value v{};
    check(get(unit, prop, &v) != FALSE, "GetPropertyData");
    return v.m_int;
}
} // namespace

int main() {
    iext3_ProcessNotifyLib(abi::NotifyLib::SysNotifyFunction, reinterpret_cast<abi::notify_param_t>(&mock_host), 0);

    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Iext3TabBasicTestHost";
    RegisterClassW(&wc);

    HWND host = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 560, 360, nullptr, nullptr,
                                wc.hInstance, nullptr);
    check(host != nullptr, "create host window");

    auto create_fn = reinterpret_cast<abi::pfn_create_unit_t>(iext3_GetInterface_PageControl(abi::InterfaceId::CreateUnit));
    auto change_fn = reinterpret_cast<abi::pfn_notify_property_changed_t>(
        iext3_GetInterface_PageControl(abi::InterfaceId::NotifyPropertyChanged));
    auto get_fn =
        reinterpret_cast<abi::pfn_get_property_data_t>(iext3_GetInterface_PageControl(abi::InterfaceId::GetPropertyData));
    check(create_fn && change_fn && get_fn, "PageControl interfaces");

    abi::hunit_t unit = create_fn(nullptr, 0, WS_VISIBLE, host, 1001, nullptr, 0, 0, 500, 300, 1, 1001, nullptr, FALSE);
    check(unit != 0, "create PageControl unit");
    HWND tab_hwnd = g_units[unit];
    check(IsWindow(tab_hwnd) != FALSE, "valid tab HWND");

    // 1. Check default property values match original Eyuyan (BorderLineColor = #91A7B4, PageBackColor = CLR_DEFAULT).
    check(get_int_prop(get_fn, unit, iext3::Tabs::UIStyle) == 1, "default UIStyle == 1 (Blue XP)");
    check(get_int_prop(get_fn, unit, iext3::Tabs::BorderLineColor) == 11839377, "default BorderLineColor == #91A7B4");
    check(get_int_prop(get_fn, unit, iext3::Tabs::PageBackColor) == -16777216, "default PageBackColor == CLR_DEFAULT");

    auto state = std::dynamic_pointer_cast<iext3::Tabs>(iext3::find(tab_hwnd));
    check(state != nullptr, "find Tabs state");
    for (const char *name : {"问题：", "问题分析", "解决方法"}) {
        iext3::Page p;
        p.text = name;
        // Legacy .e sentinel for unset per-page colors is -1 (0xFFFFFFFF)
        p.colors = {-1, -1, -1, 0};
        state->pages.push_back(std::move(p));
    }
    set_int_prop(change_fn, unit, iext3::Tabs::BackColor, RGB(255, 255, 255));
    set_int_prop(change_fn, unit, iext3::Tabs::TabHeight, 18);
    state->refresh();

    // 2. Verify Blue XP (UIStyle = 1) rendering
    {
        auto s = render_print_client(tab_hwnd);
        RECT rc0{}, rc1{}, rc2{};
        check(TabCtrl_GetItemRect(tab_hwnd, 0, &rc0) != FALSE, "rc0");
        check(TabCtrl_GetItemRect(tab_hwnd, 1, &rc1) != FALSE, "rc1");
        check(TabCtrl_GetItemRect(tab_hwnd, 2, &rc2) != FALSE, "rc2");

        // Active tab 0 must have XP orange + gold top bar and blue text
        RECT active_box{0, 0, rc0.right + 2, rc0.bottom + 2};
        check(s.has_color(active_box, RGB(230, 139, 44)), "Blue XP active tab orange outer bar");
        check(s.has_color(active_box, RGB(255, 200, 60)), "Blue XP active tab gold inner bar");
        check(s.has_color(active_box, RGB(0, 0, 255)), "Blue XP active tab blue text");
        // No classic Win95 3D dark shadow
        check(!s.has_color(RECT{0, 0, 250, 30}, RGB(105, 105, 105)), "No Win95 classic shadow");
        // Pane fill must be #FCFCFE and border must be #91A7B4
        check(s.at(250, 10) == RGB(255, 255, 255), "Strip background uses BackColor (white)");
        check(s.at(250, rc0.bottom) == RGB(145, 167, 180), "Pane top border uses BorderLineColor");
        check(s.at(250, rc0.bottom + 10) == RGB(252, 252, 254), "Blue XP pane fill is #FCFCFE");
        // Active tab seamlessly merges across pane top border
        check(s.at((rc0.left + rc0.right) / 2, rc0.bottom) == RGB(252, 252, 254), "Active tab opens pane border");
        // Inactive tab 1 must have gradient (not flat white from -1 sentinel bug)
        COLORREF top_px = s.at(rc1.left + 3, rc1.top + 2);
        COLORREF bot_px = s.at(rc1.left + 3, rc1.bottom - 2);
        check(top_px != bot_px && bot_px != RGB(255, 255, 255), "Inactive tab has XP gradient");

        // 3. Test hover on inactive tab 2 (synchronous before WM_MOUSELEAVE can dequeue)
        int hx = (rc2.left + rc2.right) / 2;
        int hy = (rc2.top + rc2.bottom) / 2;
        SendMessageW(tab_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(hx, hy));
        auto s_hot = render_print_client(tab_hwnd);
        RECT box2{rc2.left, rc2.top, rc2.right, rc2.bottom};
        check(s_hot.has_color(box2, RGB(230, 139, 44)), "Hover tab 2 orange bar");
        check(s_hot.has_color(box2, RGB(255, 200, 60)), "Hover tab 2 gold bar");
        check(s_hot.has_color(box2, RGB(255, 0, 0)), "Hover tab 2 red caption");

        // 4. Test NotHoverSelTab = 0 vs 1 when hovering selected tab 0
        int sx = (rc0.left + rc0.right) / 2;
        int sy = (rc0.top + rc0.bottom) / 2;
        SendMessageW(tab_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(sx, sy));
        auto s_hot0 = render_print_client(tab_hwnd);
        check(s_hot0.has_color(active_box, RGB(255, 0, 0)), "Hover selected tab turns red when NotHoverSelTab=0");
        set_int_prop(change_fn, unit, iext3::Tabs::NotHoverSelTab, 1);
        auto s_nohot0 = render_print_client(tab_hwnd);
        check(s_nohot0.has_color(active_box, RGB(0, 0, 255)), "Hover selected tab stays blue when NotHoverSelTab=1");
        set_int_prop(change_fn, unit, iext3::Tabs::NotHoverSelTab, 0);

        // 5. Test WM_MOUSELEAVE clears hover completely
        SendMessageW(tab_hwnd, WM_MOUSELEAVE, 0, 0);
        auto s_left = render_print_client(tab_hwnd);
        check(!s_left.has_color(box2, RGB(230, 139, 44)), "WM_MOUSELEAVE clears tab 2 hover accent");
        check(!s_left.has_color(box2, RGB(255, 0, 0)), "WM_MOUSELEAVE clears tab 2 hover caption");
    }

    // 6. Verify Green XP (UIStyle = 2) and Silver XP (UIStyle = 3)
    set_int_prop(change_fn, unit, iext3::Tabs::BorderLineColor, -16777216); // CLR_DEFAULT -> theme border
    set_int_prop(change_fn, unit, iext3::Tabs::UIStyle, 2);
    {
        auto s = render_print_client(tab_hwnd);
        check(s.has_color(RECT{0, 0, 100, 25}, RGB(207, 114, 37)), "Green XP accent outer");
        check(s.has_color(RECT{0, 0, 200, 30}, RGB(164, 185, 127)), "Green XP default border");
        check(s.at(250, 40) == RGB(250, 250, 246), "Green XP pane fill");
    }
    set_int_prop(change_fn, unit, iext3::Tabs::UIStyle, 3);
    {
        auto s = render_print_client(tab_hwnd);
        check(s.has_color(RECT{0, 0, 100, 25}, RGB(230, 139, 44)), "Silver XP accent outer");
        check(s.has_color(RECT{0, 0, 200, 30}, RGB(145, 155, 156)), "Silver XP default border");
        check(s.at(250, 40) == RGB(252, 252, 254), "Silver XP pane fill");
    }

    // 7. Verify Custom style (UIStyle = 0): Rectangle & Trapezoid + custom colors
    set_int_prop(change_fn, unit, iext3::Tabs::UIStyle, 0);
    set_int_prop(change_fn, unit, iext3::Tabs::TabStyle, 0);
    set_int_prop(change_fn, unit, iext3::Tabs::PageBackColor, RGB(220, 240, 255));
    set_int_prop(change_fn, unit, iext3::Tabs::SelTabBackColor, RGB(220, 240, 255));
    set_int_prop(change_fn, unit, iext3::Tabs::NormalTabBackColor, RGB(200, 210, 220));
    set_int_prop(change_fn, unit, iext3::Tabs::BorderLineColor, RGB(80, 90, 100));
    {
        auto s = render_print_client(tab_hwnd);
        check(s.at(250, 40) == RGB(220, 240, 255), "Custom PageBackColor");
        check(s.has_color(RECT{0, 0, 200, 30}, RGB(200, 210, 220)), "Custom NormalTabBackColor");
        check(s.has_color(RECT{0, 0, 200, 30}, RGB(80, 90, 100)), "Custom BorderLineColor");
    }
    set_int_prop(change_fn, unit, iext3::Tabs::TabStyle, 1);
    set_int_prop(change_fn, unit, iext3::Tabs::GradientTabBackColor, 1);
    {
        auto s = render_print_client(tab_hwnd);
        check(s.has_color(RECT{0, 0, 200, 30}, RGB(80, 90, 100)), "Trapezoid border rendered");
    }

    // 8. Verify all 4 TabDirections (0=Top, 1=Bottom, 2=Left, 3=Right) in Blue XP
    set_int_prop(change_fn, unit, iext3::Tabs::UIStyle, 1);
    set_int_prop(change_fn, unit, iext3::Tabs::BorderLineColor, 11839377);
    for (int dir : {1, 2, 3, 0}) {
        set_int_prop(change_fn, unit, iext3::Tabs::TabDirection, dir);
        if (dir >= 2)
            set_int_prop(change_fn, unit, iext3::Tabs::VerticalCaption, dir == 2 ? 1 : 0);
        auto s = render_print_client(tab_hwnd);
        RECT outer_band = (dir == 0)   ? RECT{0, 0, s.w, 12}
                          : (dir == 1) ? RECT{0, s.h - 12, s.w, s.h}
                          : (dir == 2) ? RECT{0, 0, 12, s.h}
                                       : RECT{s.w - 12, 0, s.w, s.h};
        check(s.has_color(outer_band, RGB(230, 139, 44)), "XP accent bar on outer edge for TabDirection");
        check(s.has_color(outer_band, RGB(255, 200, 60)), "XP gold bar on outer edge for TabDirection");
        check(s.at(s.w / 2, s.h / 2) == RGB(252, 252, 254), "XP pane interior centered for TabDirection");
    }

    // 9. Verify HideTabs and HideMe
    set_int_prop(change_fn, unit, iext3::Tabs::HideTabs, 1);
    {
        auto s = render_print_client(tab_hwnd);
        check(s.at(0, 0) == RGB(145, 167, 180), "HideTabs draws pane border at (0,0)");
        check(s.at(10, 10) == RGB(252, 252, 254), "HideTabs fills pane interior at (10,10)");
    }
    set_int_prop(change_fn, unit, iext3::Tabs::HideTabs, 0);
    set_int_prop(change_fn, unit, iext3::Tabs::HideMe, 1);
    set_int_prop(change_fn, unit, iext3::Tabs::BackColor, RGB(12, 34, 56));
    {
        auto s = render_print_client(tab_hwnd);
        check(s.at(0, 0) == RGB(12, 34, 56) && s.at(250, 150) == RGB(12, 34, 56), "HideMe fills entire control with BackColor");
    }

    DestroyWindow(host);
    std::printf("PASS: iext3 tab_paint_basic_test (all styles, directions, hover, leave, HideTabs, HideMe)\n");
    return 0;
}
