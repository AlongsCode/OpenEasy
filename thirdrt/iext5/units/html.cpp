#include "html.hpp"
#include <windowsx.h>
#include <intshcut.h>
#pragma comment(lib, "ole32")
#pragma comment(lib, "uuid")
namespace iext5 {
bool fire_event(Unit &unit, int index, std::span<abi::event_arg_value> args) {
    if (!unit.ready || unit.id.design)
        return true;
    abi::event_notify2 e{};
    e.m_dwFormId = unit.id.form;
    e.m_dwUnitId = unit.id.unit;
    e.m_nEventIndex = index;
    e.m_nArgCount = int(args.size());
    std::copy(args.begin(), args.end(), e.m_arg);
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
    return !(handled && e.m_blHasRetVal && !e.m_infRetData.m_bool);
}
void open_link(Unit &unit, const Part &part) {
    if (part.event.empty()) {
        auto url = edk::os::to_wide(part.url);
        if (url.empty())
            return;
        if (url.find(L':') == url.npos)
            url.insert(0, L"https://");
        if (!url.starts_with(L"https://") && !url.starts_with(L"http://"))
            return;
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IUniformResourceLocatorW* locator{};
        if (SUCCEEDED(CoCreateInstance(CLSID_InternetShortcut, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_IUniformResourceLocatorW, reinterpret_cast<void**>(&locator)))) {
            if (SUCCEEDED(locator->SetURL(url.c_str(), 0))) {
                URLINVOKECOMMANDINFOW request{sizeof(request), 0, unit.window, L"open"};
                locator->InvokeCommand(&request);
            }
            locator->Release();
        }
        if (SUCCEEDED(initialized))
            CoUninitialize();
        return;
    }
    std::string value = part.event;
    abi::event_arg_value arg{};
    arg.m_inf.m_dtDataType = abi::sdt_text;
    arg.m_inf.m_pText = value.data();
    fire_event(unit, 0, {&arg, 1});
}
void Html::apply(int p) {
    if (p == -1 || p == Border)
        set_border(window, num(Border));
    if (p == -1 || p == HTML || p == CSS)
        document.parse(bytes_text(blob(HTML)), bytes_text(blob(CSS)));
    if (p == -1 || p == IconImages)
        icons.load(blob(IconImages));
    if (p == -1 || p == PicImages)
        pictures.load(blob(PicImages));
    InvalidateRect(window, nullptr, FALSE);
}
Reply Html::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_PAINT || m == WM_PRINTCLIENT) {
        PAINTSTRUCT p{};
        auto dc = m == WM_PAINT ? BeginPaint(window, &p) : reinterpret_cast<HDC>(w);
        RECT r{};
        GetClientRect(window, &r);
        paint_background(dc, r, num(Effect), num(BackColor), num(BackColor2), num(BackColor3));
        InflateRect(&r, -std::max(0, num(MarginX)), -std::max(0, num(MarginY)));
        document.render(dc, r, icons, pictures, edk::os::to_wide(str(RootPath)), true);
        if (m == WM_PAINT)
            EndPaint(window, &p);
        return 0;
    }
    if (m == WM_SETCURSOR) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(window, &p);
        if (document.link_at(p)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    if (m == WM_LBUTTONUP)
        if (auto link = document.link_at({GET_X_LPARAM(l), GET_Y_LPARAM(l)})) {
            open_link(*this, *link);
            return 0;
        }
    return {};
}
} // namespace iext5