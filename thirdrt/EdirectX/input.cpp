#include "runtime.hpp"
#include "components.hpp"
#include "arguments.hpp"
#include <shellapi.h>
#include <xinput.h>
#include <climits>
namespace dx {
namespace native = edirectx_native;
namespace {
int vk(int k) {
    static constexpr int specials[] = {
        VK_LSHIFT,  VK_RSHIFT,   VK_LCONTROL, VK_RCONTROL, VK_LMENU,   VK_RMENU,    VK_LEFT,
        VK_RIGHT,   VK_UP,       VK_DOWN,     VK_F1,       VK_F2,      VK_F3,       VK_F4,
        VK_F5,      VK_F6,       VK_F7,       VK_F8,       VK_F9,      VK_F10,      VK_F11,
        VK_F12,     VK_INSERT,   VK_DELETE,   VK_HOME,     VK_END,     VK_PRIOR,    VK_NEXT,
        VK_DIVIDE,  VK_MULTIPLY, VK_SUBTRACT, VK_ADD,      VK_RETURN,  VK_DECIMAL,  VK_NUMPAD0,
        VK_NUMPAD1, VK_NUMPAD2,  VK_NUMPAD3,  VK_NUMPAD4,  VK_NUMPAD5, VK_NUMPAD6,  VK_NUMPAD7,
        VK_NUMPAD8, VK_NUMPAD9,  VK_NUMLOCK,  VK_CAPITAL,  VK_SCROLL,  VK_SNAPSHOT, VK_PAUSE};
    if (k >= 128 && k <= 176)
        return specials[k - 128];
    if (k >= 256 && k <= 259) {
        int mouse[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1};
        return mouse[k - 256];
    }
    if (k == 127)
        return VK_DELETE;
    if (k < 32)
        return k == 8 || k == 9 || k == 13 || k == 27 ? k : 0;
    if (k > 126)
        return 0;
    auto code = VkKeyScanW(wchar_t(k));
    return code == -1 ? 0 : LOBYTE(code);
}
struct Pad {
    HMODULE dll = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    decltype(&XInputGetState) poll =
        dll ? (decltype(&XInputGetState))GetProcAddress(dll, "XInputGetState") : nullptr;
    decltype(&XInputSetState) set =
        dll ? (decltype(&XInputSetState))GetProcAddress(dll, "XInputSetState") : nullptr;
    bool connected(XINPUT_STATE &s) const { return poll && poll(0, &s) == ERROR_SUCCESS; }
    bool vibration(int n) const {
        auto v = WORD(std::min(10000LL, std::abs((long long)n)) * 65535 / 10000);
        XINPUT_VIBRATION speed{v, v};
        return set && set(0, &speed) == ERROR_SUCCESS;
    }
    ~Pad() {
        if (dll)
            FreeLibrary(dll);
    }
};
struct Axis {
    int x{}, y{}, u{}, v{}, dx{}, dy{};
    int left = INT_MIN, top = INT_MIN, right = INT_MAX, bottom = INT_MAX;
    float factor = 1;
    void move(int a, int b) {
        dx = int(std::clamp(double(a) * factor, -1e8, 1e8));
        dy = int(std::clamp(double(b) * factor, -1e8, 1e8));
        u += dx;
        v += dy;
        x = std::clamp(x + dx, left, right);
        y = std::clamp(y + dy, top, bottom);
    }
};
struct Input : native::Unit {
    Input() : Unit({0, 0, 24, 24, std::string{}, TRUE, FALSE, 0}) {}
    HWND target{};
    POINT prev{};
    HBITMAP icon{};
    Axis mouse, pad;
    Pad device;
    bool selectMouse = true, selectKeys = true, selectPad = false, exclusive = false, busy = false,
         vibrating = false;
    bool mouseAbs = false, padAbs = false, acceleration = false;
    double slow = 1, fast = 1;
    int low = 0, high = 0;
    int last{}, wheel{};
    std::array<int, 270> key{};
    edk::bytes archiveData;
    LPCWSTR window_class() const override { return WC_STATICW; }
    DWORD style() override { return SS_BITMAP; }
    void apply(int n) override {
        if (n != -1)
            return;
        if (!id.design) {
            ShowWindow(window, SW_HIDE);
            return;
        }
        HMODULE instance{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&watch), &instance);
        icon = (HBITMAP)LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
        if (icon)
            SendMessageW(window, STM_SETIMAGE, IMAGE_BITMAP, LPARAM(icon));
    }
    void archive(edk::archive_reader *in, edk::archive_writer *out) override {
        if (in)
            reserved(in, nullptr, in->remaining(), archiveData);
        else
            out->write_raw(archiveData);
    }
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    static LRESULT CALLBACK watch(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR token, DWORD_PTR data) {
        auto *self = reinterpret_cast<Input *>(data);
        if (m == WM_MOUSEWHEEL && self->selectMouse) {
            const auto v = GET_WHEEL_DELTA_WPARAM(w);
            self->wheel += v;
            if (auto hold = native::find(self->window))
                self->fire(4, {v < 0, std::abs(int(v))});
        }
        if (m == WM_NCDESTROY) {
            RemoveWindowSubclass(h, watch, token);
            self->target = nullptr;
        }
        return DefSubclassProc(h, m, w, l);
    }
    bool bind(HWND h) {
        if (!h || GetWindowThreadProcessId(h, nullptr) != GetCurrentThreadId())
            return false;
        if (target)
            RemoveWindowSubclass(target, watch, UINT_PTR(this));
        target = h;
        GetCursorPos(&prev);
        return SetWindowSubclass(h, watch, UINT_PTR(this), DWORD_PTR(this));
    }
    ~Input() override {
        if (target)
            RemoveWindowSubclass(target, watch, UINT_PTR(this));
        if (vibrating)
            device.vibration(0);
        if (icon)
            DeleteObject(icon);
    }
    void change(int k, bool down, int event) {
        int old = key[k];
        int state = down ? (old >= 2 ? 3 : 2) : (old >= 2 ? 1 : 0);
        key[k] = state;
        if (state == 2 || state == 1) {
            if (state == 2)
                last = k;
            fire(event, {k, state});
        }
    }
    bool update() {
        if (!target || busy)
            return false;
        busy = true;
        BYTE keys[256]{};
        GetKeyboardState(keys);
        for (int k = 8; k <= 176; ++k) {
            int v = vk(k);
            if (!v)
                continue;
            change(k, selectKeys && (keys[v] & 128), 5);
        }
        if (selectMouse) {
            POINT pt = prev;
            GetCursorPos(&pt);
            auto accel = [&](int v) {
                if (!acceleration)
                    return v;
                double f = abs(v) > high ? fast : abs(v) < low ? slow : 1;
                return int(std::clamp(v * f, -1e7, 1e7));
            };
            mouse.move(accel(pt.x - prev.x), accel(pt.y - prev.y));
            prev = pt;
            if (mouseAbs) {
                ScreenToClient(target, &pt);
                mouse.x = std::clamp<int>(pt.x, mouse.left, mouse.right);
                mouse.y = std::clamp<int>(pt.y, mouse.top, mouse.bottom);
            }
            if (mouse.dx || mouse.dy)
                fire(2, {mouse.x, mouse.y, mouse.u, mouse.v, mouse.dx, mouse.dy});
            for (int k = 256; k < 260; ++k)
                change(k, keys[vk(k)] & 128, 3);
        }
        XINPUT_STATE state{};
        if (selectPad) {
            device.connected(state);
            auto &gp = state.Gamepad;
            auto delta = [](int v) { return abs(v) < XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ? 0 : v / 4096; };
            pad.move(delta(gp.sThumbLX), -delta(gp.sThumbLY));
            if (padAbs) {
                pad.x = std::clamp<int>(gp.sThumbLX, pad.left, pad.right);
                pad.y = std::clamp<int>(-gp.sThumbLY, pad.top, pad.bottom);
            }
            if (pad.dx || pad.dy)
                fire(0, {pad.x, pad.y, pad.u, pad.v, pad.dx, pad.dy});
            constexpr WORD buttons[] = {4096, 8192, 16384, 32768, 256, 512, 32, 16, 64, 128};
            for (int k = 0; k < 10; ++k)
                change(260 + k, gp.wButtons & buttons[k], 1);
        }
        busy = false;
        return true;
    }
    native::Reply message(UINT m, WPARAM w, LPARAM) override {
        if (m == WM_TIMER && w == 1) {
            update();
            return 0;
        }
        return {};
    }
};
} // namespace
void input(int id, V &o, Args a) {
    if (id < 14)
        return;
    auto self = native::Arguments{a.data, a.count}.unit<Input>();
    if (!self)
        return;
    auto &d = *self;
    int x = a.n(1), y = a.n(2), z = a.n(3), q = a.n(4), v = vk(x);
    XINPUT_STATE state{};
    if (id >= 26 && id <= 32 && id != 29) {
        auto &axis = id >= 30 ? d.pad : d.mouse;
        int mode = id >= 30 ? id - 30 : id - 26;
        a.put(1, mode == 0 ? axis.x : mode == 1 ? axis.u : axis.dx);
        a.put(2, mode == 0 ? axis.y : mode == 1 ? axis.v : axis.dy);
        o.m_bool = 1;
        return;
    }
    switch (id) {
    case 14:
        o.m_bool = d.bind(a.hwnd(1));
        return;
    case 15:
        o.m_bool = d.update();
        return;
    case 16:
        if (x)
            d.last = 0;
        else
            d.update();
        break;
    case 17:
        d.key.fill(0);
        d.last = 0;
        break;
    case 18:
    case 19: {
        if (x > z || y > q)
            return;
        auto &axis = id == 18 ? d.pad : d.mouse;
        axis.left = x;
        axis.top = y;
        axis.right = z;
        axis.bottom = q;
        axis.move(0, 0);
        break;
    }
    case 20:
    case 21:
        if (!std::isfinite(a.f(1)))
            return;
        (id == 20 ? d.mouse : d.pad).factor = a.f(1);
        break;
    case 22:
    case 24: {
        auto &axis = id == 22 ? d.mouse : d.pad;
        axis.x = std::clamp(x, axis.left, axis.right);
        axis.y = std::clamp(y, axis.top, axis.bottom);
        break;
    }
    case 23:
    case 25: {
        auto &axis = id == 23 ? d.mouse : d.pad;
        axis.u = x;
        axis.v = y;
        break;
    }
    case 29:
        a.put(2, (d.wheel < 0) == bool(x) ? std::abs(d.wheel) : 0);
        d.wheel = 0;
        break;
    case 33:
    case 34:
        o.m_bool = INT_PTR(ShellExecuteW(a.hwnd(1), L"open", L"control.exe", id == 33 ? L"main.cpl" : L"joy.cpl",
                                         nullptr, SW_NORMAL)) > 32;
        return;
    case 35:
        d.selectMouse = x;
        d.selectKeys = y;
        d.selectPad = z;
        d.key.fill(0);
        GetCursorPos(&d.prev);
        break;
    case 36:
        d.mouseAbs = true;
        break;
    case 37:
        d.padAbs = true;
        break;
    case 38:
        KillTimer(d.window, 1);
        if (x < 0 || (x && !SetTimer(d.window, 1, x, nullptr)))
            return;
        break;
    case 39:
    case 40:
        if (id == 39 && !d.exclusive)
            return;
        if (!d.device.vibration(id == 39 ? x : 0))
            return;
        d.vibrating = id == 39;
        break;
    case 41:
    case 42:
        o.m_bool = !x;
        return;
    case 43:
        d.exclusive = x;
        break;
    case 44:
        o.m_int = d.last;
        return;
    case 45:
        o.m_int = (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0;
        return;
    case 46:
        o.m_int = unsigned(x) < d.key.size() ? d.key[x] : 0;
        return;
    case 47:
        o.m_bool = v ? (GetKeyState(v) & 0x8000) != 0 : unsigned(x) < d.key.size() && d.key[x] >= 2;
        return;
    case 48:
    case 59: {
        if (!a.has(2) || !a.data[2].m_ppText)
            return;
        wchar_t name[96]{};
        if (x >= 260 && x < 270)
            swprintf_s(name, L"Joystick %d", x - 260);
        else if (x >= 256 && x < 260)
            swprintf_s(name, L"Mouse %d", x - 256);
        else if (!v ||
                 !GetKeyNameTextW(
                     (MapVirtualKeyW(v, MAPVK_VK_TO_VSC) << 16) | ((x >= 134 && x <= 137) ? 1 << 24 : 0), name, 96))
            return;
        auto str = edk::host::clone_text(edk::os::from_wide(name));
        if (!str)
            return;
        auto &dest = *a.data[2].m_ppText;
        if (dest)
            edk::host::free(dest);
        dest = str;
        break;
    }
    case 49:
        o.m_int = x < 128 ? x : int(MapVirtualKeyW(v, MAPVK_VK_TO_CHAR));
        return;
    case 50:
    case 51:
        o.m_float = (id == 50 ? d.mouse : d.pad).factor;
        return;
    case 52:
    case 54:
        o.m_bool = d.device.connected(state);
        return;
    case 53:
        o.m_bool = GetSystemMetrics(SM_MOUSEPRESENT);
        return;
    case 55:
    case 56:
        o.m_int = d.device.connected(state) ? (id == 55 ? 10 : 1) : 0;
        return;
    case 57:
        o.m_int = vk(d.last);
        return;
    case 58:
        o.m_int = MapVirtualKeyW(v, MAPVK_VK_TO_VSC) | ((x >= 134 && x <= 137) ? 128 : 0);
        return;
    case 60:
        if (!std::isfinite(a.real(3)) || !std::isfinite(a.real(5)))
            return;
        d.acceleration = x;
        d.low = y;
        d.high = q;
        d.slow = a.real(3);
        d.fast = a.real(5);
        break;
    default:
        return;
    }
    o.m_bool = 1;
}
} // namespace dx
namespace support_components {
abi::hunit_t EDK_WINAPI Type0::EdirectX_CDXInput_CreateUnit(abi::byte_t *data, int size, abi::dword_t style,
                                                            abi::handle_t parent, unsigned id, abi::handle_t, int x,
                                                            int y, int w, int h, abi::dword_t form,
                                                            abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return edirectx_native::create(edirectx_native::make<dx::Input>, data, size, style, static_cast<HWND>(parent),
                                   id, x, y, w, h, form, unit, design != 0);
}
abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) {
    return edirectx_native::interface_for(
        id, EdirectX_CDXInput_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&edirectx_native::convert_for<dx::Input>));
}
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI EdirectX_GetInterface_CDXInput(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI edirectx_GetInterface_CDXInput(abi::InterfaceId id) {
    return support_components::Type0::GetInterface(id);
}
