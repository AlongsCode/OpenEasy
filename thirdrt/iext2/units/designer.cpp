#include "designer.hpp"
#include <algorithm>
#include <commdlg.h>
#include <fstream>
#include <filesystem>
namespace iext2 {
namespace {
bool is_window_on_screen(HWND w) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w))
        return false;
    RECT rc{};
    if (!GetWindowRect(w, &rc) || rc.right <= rc.left || rc.bottom <= rc.top)
        return false;
    HMONITOR mon = MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);
    if (!mon)
        return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi))
        return false;
    RECT inter{};
    if (!IntersectRect(&inter, &rc, &mi.rcWork))
        return false;
    if (!IsZoomed(w) && rc.top < mi.rcWork.top)
        return false;
    return (inter.right - inter.left) >= std::min<int>(rc.right - rc.left, 120) &&
           (inter.bottom - inter.top) >= std::min<int>(rc.bottom - rc.top, 48);
}
} // namespace
abi::bool_t EDK_WINAPI default_button(abi::hunit_t h) {
    auto b = std::dynamic_pointer_cast<SuperBtn>(find(window_of(h)));
    return b && b->num(SuperBtn::DefaultStyle) == 1 && !b->num(SuperBtn::CheckBox);
}
abi::bool_t EDK_WINAPI editor_wants_key(abi::hunit_t h, abi::word_t key) {
    auto e = std::dynamic_pointer_cast<RichEdit>(find(window_of(h)));
    return e && key == VK_RETURN && e->num(RichEdit::AllowMultiLines);
}
abi::notify_ret_t EDK_WINAPI ip_notify(abi::NotifyUnit msg, abi::notify_param_t x, abi::notify_param_t y) {
    if (static_cast<int>(msg) != 0 || !x || !y)
        return 0;
    *reinterpret_cast<int *>(x) = 104;
    *reinterpret_cast<int *>(y) = 20;
    return 1;
}
abi::bool_t EDK_WINAPI choose_picture(abi::hunit_t h, int property, abi::bool_t *modified, void *) {
    if (!modified)
        return FALSE;
    *modified = FALSE;
    auto obj = std::dynamic_pointer_cast<CartoonObject>(find(window_of(h)));
    if (!obj || property != CartoonObject::Picture)
        return FALSE;
    wchar_t path[32768]{};
    OPENFILENAMEW d{sizeof d};
    HWND root = (obj->window && IsWindow(obj->window)) ? GetAncestor(obj->window, GA_ROOT) : nullptr;
    d.hwndOwner = is_window_on_screen(root) ? root : nullptr;
    d.lpstrFile = path;
    d.nMaxFile = std::size(path);
    d.lpstrFilter = L"图片文件\0*.bmp;*.gif;*.png;*.jpg;*.jpeg;*.ico\0所有文件\0*.*\0";
    d.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&d))
        return FALSE;
    std::ifstream file(std::filesystem::path(path), std::ios::binary | std::ios::ate);
    auto n = file.tellg();
    if (n < 0 || n > INT_MAX)
        return FALSE;
    edk::bytes bytes;
    bytes.resize(static_cast<size_t>(n));
    file.seekg(0);
    if (n && !file.read(reinterpret_cast<char *>(&bytes[0]), n))
        return FALSE;
    obj->blob(property) = std::move(bytes);
    obj->apply(property);
    *modified = TRUE;
    return TRUE;
}
bool SuperBtn::enabled(int p) {
    if (p == Checked)
        return num(CheckBox);
    if (p == DrawBorder || p == DrawFocus)
        return num(BtnStyle) != 1;
    if (p == TransColorOut || p == TransColorIn || p == TransColorDisabled)
        return !blob(p - 1).empty();
    if (p >= FgColorOut && p <= BkColorFocus)
        return !num(DefaultColor);
    if (p == OverSound)
        return !num(StandardSound) && num(BtnStyle) != 1;
    if (p == ClickSound)
        return !num(StandardSound);
    return p != DefaultStyle || !num(CheckBox);
}
bool CartoonObject::enabled(int p) {
    if (p == Text)
        return blob(Picture).empty();
    if (p == Font || p == TextColor)
        return !str(Text).empty();
    if (p == Picture)
        return str(Text).empty();
    if (p == TransparentColor)
        return !blob(Picture).empty() && !num(AutoGetTransColor);
    if (p == CollidedSound)
        return num(CollideAllowed);
    return p < AutoGetTransColor || p > GIFAutoDestroy || !blob(Picture).empty();
}
} // namespace iext2
