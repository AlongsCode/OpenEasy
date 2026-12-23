#include "mvision.hpp"
#include <imm.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#pragma comment(lib, "imm32.lib")

namespace mv {

namespace {

static std::vector<POINT> generate_real_mouse_path(int mode, int step_cfg, int x0, int y0, int x1, int y1,
                                                   int bx0, int by0, int bx1, int by1) {
    std::vector<POINT> pts;
    const int kOff = 6000;
    int sx = x0 + kOff, sy = y0 + kOff;
    int tx = x1 + kOff, ty = y1 + kOff;
    int rx0 = bx0 + kOff, ry0 = by0 + kOff;
    int rx1 = bx1 + kOff, ry1 = by1 + kOff;

    auto rand_step = [&]() -> int {
        if (step_cfg <= 0) return 1;
        return std::max(1, (std::rand() % step_cfg) - (step_cfg >> 1) + step_cfg);
    };

    double dx = static_cast<double>(tx - sx);
    double dy = static_cast<double>(ty - sy);
    double dist = std::sqrt(dx * dx + dy * dy);

    switch (mode) {
        case 1: {
            if (dist > 4.0) {
                double ux = dx / dist, uy = dy / dist;
                int walked = 0;
                while (static_cast<double>(walked) < dist) {
                    int px = static_cast<int>(ux * walked + sx);
                    int py = static_cast<int>(uy * walked + sy);
                    pts.push_back({px - kOff, py - kOff});
                    walked += rand_step();
                }
            }
            pts.push_back({x1, y1});
            break;
        }
        case 2: {
            int cx = sx, cy = sy;
            int guard = 0;
            while (dist > 4.0 && ++guard < 4096) {
                double ux = static_cast<double>(tx - cx) / dist;
                double uy = static_cast<double>(ty - cy) / dist;
                double jitter = static_cast<double>(std::rand() % 10) * 0.02;
                if (std::rand() & 1) {
                    ux = std::min(1.0, ux + jitter);
                    uy = std::max(-1.0, uy - jitter);
                } else {
                    ux = std::max(-1.0, ux - jitter);
                    uy = std::min(1.0, uy + jitter);
                }
                int st = rand_step();
                if (dist <= static_cast<double>(st)) st = static_cast<int>(dist);
                int nx = static_cast<int>(ux * st + cx);
                int ny = static_cast<int>(uy * st + cy);
                while (nx == cx && ny == cy) {
                    ++st;
                    nx = static_cast<int>(ux * st + cx);
                    ny = static_cast<int>(uy * st + cy);
                }
                pts.push_back({nx - kOff, ny - kOff});
                cx = nx; cy = ny;
                dist = std::sqrt(static_cast<double>((tx - cx) * (tx - cx) + (ty - cy) * (ty - cy)));
            }
            pts.push_back({x1, y1});
            break;
        }
        case 3: {
            int bw = std::max(2, rx1 - rx0 - 1);
            int bh = std::max(2, ry1 - ry0 - 1);
            if (dist > 4.0 && step_cfg > 0 && static_cast<double>(step_cfg) < dist) {
                double dt = static_cast<double>(step_cfg) / dist;
                double c1x = static_cast<double>((std::rand() % bw) + rx0 + 1);
                double c1y = static_cast<double>((std::rand() % bh) + ry0 + 1);
                for (double t = 0.0; t <= 1.0; t += dt) {
                    double u = 1.0 - t;
                    int px = static_cast<int>(u * u * sx + 2.0 * u * t * c1x + t * t * tx);
                    int py = static_cast<int>(u * u * sy + 2.0 * u * t * c1y + t * t * ty);
                    pts.push_back({px - kOff, py - kOff});
                }
            }
            pts.push_back({x1, y1});
            break;
        }
        case 4: {
            int bw = std::max(2, rx1 - rx0 - 1);
            int bh = std::max(2, ry1 - ry0 - 1);
            if (dist > 4.0 && step_cfg > 0 && static_cast<double>(step_cfg) < dist) {
                double dt = static_cast<double>(step_cfg) / dist;
                double c1x = static_cast<double>((std::rand() % bw) + rx0 + 1);
                double c1y = static_cast<double>((std::rand() % bh) + ry0 + 1);
                double c2x = static_cast<double>((std::rand() % bw) + rx0 + 1);
                double c2y = static_cast<double>((std::rand() % bh) + ry0 + 1);
                for (double t = 0.0; t <= 1.0; t += dt) {
                    double u = 1.0 - t;
                    double b0 = u * u * u;
                    double b1 = 3.0 * u * u * t;
                    double b2 = 3.0 * u * t * t;
                    double b3 = t * t * t;
                    int px = static_cast<int>(b0 * sx + b1 * c1x + b2 * c2x + b3 * tx);
                    int py = static_cast<int>(b0 * sy + b1 * c1y + b2 * c2y + b3 * ty);
                    pts.push_back({px - kOff, py - kOff});
                }
            }
            pts.push_back({x1, y1});
            break;
        }
        default:
            pts.push_back({x1, y1});
            break;
    }
    return pts;
}

static void send_abs_mouse_move(int sx, int sy) {
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 1) { vx = 0; vw = GetSystemMetrics(SM_CXSCREEN); }
    if (vh <= 1) { vy = 0; vh = GetSystemMetrics(SM_CYSCREEN); }
    INPUT inp{};
    inp.type = INPUT_MOUSE;
    inp.mi.dx = static_cast<LONG>(((sx - vx) * 65535LL) / std::max(1, vw - 1));
    inp.mi.dy = static_cast<LONG>(((sy - vy) * 65535LL) / std::max(1, vh - 1));
    inp.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &inp, sizeof(INPUT));
}

static int parse_key_name(std::string_view key) {
    std::string k;
    k.reserve(key.size());
    for (char c : key) k.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (k.size() == 1) {
        char c = k[0];
        if (c >= 'a' && c <= 'z') return 'A' + (c - 'a');
        if (c >= '0' && c <= '9') return c;
    }
    static const std::unordered_map<std::string, int> kMap = {
        {"back", VK_BACK}, {"tab", VK_TAB}, {"enter", VK_RETURN}, {"return", VK_RETURN},
        {"shift", VK_SHIFT}, {"ctrl", VK_CONTROL}, {"alt", VK_MENU}, {"pause", VK_PAUSE},
        {"caps", VK_CAPITAL}, {"esc", VK_ESCAPE}, {"space", VK_SPACE}, {"pgup", VK_PRIOR},
        {"pgdn", VK_NEXT}, {"end", VK_END}, {"home", VK_HOME}, {"left", VK_LEFT},
        {"up", VK_UP}, {"right", VK_RIGHT}, {"down", VK_DOWN}, {"insert", VK_INSERT},
        {"delete", VK_DELETE}, {"del", VK_DELETE}, {"win", VK_LWIN},
        {"f1", VK_F1}, {"f2", VK_F2}, {"f3", VK_F3}, {"f4", VK_F4},
        {"f5", VK_F5}, {"f6", VK_F6}, {"f7", VK_F7}, {"f8", VK_F8},
        {"f9", VK_F9}, {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12},
        {"-", VK_OEM_MINUS}, {"=", VK_OEM_PLUS}, {"[", VK_OEM_4}, {"]", VK_OEM_6},
        {"\\", VK_OEM_5}, {";", VK_OEM_1}, {"'", VK_OEM_7}, {",", VK_OEM_COMMA},
        {".", VK_OEM_PERIOD}, {"/", VK_OEM_2}, {"`", VK_OEM_3},
    };
    auto it = kMap.find(k);
    if (it != kMap.end()) return it->second;
    if (k.size() == 1) {
        SHORT vk = VkKeyScanA(k[0]);
        if (vk != -1) return vk & 0xFF;
    }
    return std::atoi(k.c_str());
}

static HWND hwnd_i32(std::int32_t h) noexcept {
    return reinterpret_cast<HWND>(static_cast<std::intptr_t>(h));
}

static std::uint32_t fnv1a_32(const void* data, std::size_t len) noexcept {
    const auto* p = static_cast<const std::uint8_t*>(data);
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static HKL find_hkl_by_name(std::string_view id) {
    std::wstring target = str_to_wide(id);
    for (auto& c : target) c = towlower(c);
    int n = GetKeyboardLayoutList(0, nullptr);
    if (n <= 0) return nullptr;
    std::vector<HKL> list(static_cast<std::size_t>(n));
    GetKeyboardLayoutList(n, list.data());
    for (HKL hkl : list) {
        wchar_t hex[32]{};
        std::swprintf(hex, _countof(hex), L"%08x", static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(hkl) & 0xFFFFFFFFu));
        std::wstring hs(hex);
        if (!target.empty() && hs.find(target) != std::wstring::npos) return hkl;
        wchar_t desc[256]{};
        if (ImmGetDescriptionW(hkl, desc, _countof(desc)) > 0) {
            std::wstring ds(desc);
            for (auto& c : ds) c = towlower(c);
            if (!target.empty() && ds.find(target) != std::wstring::npos) return hkl;
        }
    }
    return nullptr;
}

} // namespace

void MachineVision::MouseMoveSingle(int x, int y) {
    cur_mouse_x_ = x;
    cur_mouse_y_ = y;
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        WPARAM wp = 0;
        if (lbtn_down_) wp |= MK_LBUTTON;
        if (rbtn_down_) wp |= MK_RBUTTON;
        if (mbtn_down_) wp |= MK_MBUTTON;
        LPARAM lp = MAKELPARAM(x, y);
        PostMessageW(bind_hwnd_, WM_MOUSEMOVE, wp, lp);
    } else {
        int sx = x, sy = y;
        if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
            POINT pt{x, y};
            ::ClientToScreen(bind_hwnd_, &pt);
            sx = pt.x; sy = pt.y;
        }
        send_abs_mouse_move(sx, sy);
    }
}

std::int32_t MachineVision::MoveTo(std::int32_t x, std::int32_t y) {
    if (real_mouse_mode_ >= 1 && real_mouse_mode_ <= 4) {
        int sx0 = cur_mouse_x_, sy0 = cur_mouse_y_;
        int bx0 = 0, by0 = 0, bx1 = GetScreenWidth(), by1 = GetScreenHeight();
        if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
            RECT cr{}; ::GetClientRect(bind_hwnd_, &cr);
            bx1 = cr.right; by1 = cr.bottom;
        } else {
            POINT p{}; ::GetCursorPos(&p);
            sx0 = p.x; sy0 = p.y;
        }
        auto path = generate_real_mouse_path(real_mouse_mode_, real_mouse_step_, sx0, sy0, x, y, bx0, by0, bx1, by1);
        for (const auto& pt : path) {
            MouseMoveSingle(pt.x, pt.y);
            if (real_mouse_delay_ > 0) {
                int d = (std::rand() % real_mouse_delay_) - (real_mouse_delay_ >> 1) + real_mouse_delay_;
                if (d > 0) Sleep(static_cast<DWORD>(d));
            }
        }
        return 1;
    }
    MouseMoveSingle(x, y);
    return 1;
}

std::int32_t MachineVision::MoveR(std::int32_t rx, std::int32_t ry) {
    std::int32_t x = 0, y = 0;
    GetCursorPos(x, y);
    return MoveTo(x + rx, y + ry);
}

std::string MachineVision::MoveToEx(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h) {
    int tx = x + (w > 1 ? (std::rand() % w) : 0);
    int ty = y + (h > 1 ? (std::rand() % h) : 0);
    MoveTo(tx, ty);
    return std::to_string(tx) + "," + std::to_string(ty);
}

void MachineVision::SendMouseButton(UINT wm_msg, DWORD si_flag, bool down, int btn_kind) {
    if (btn_kind == 0) lbtn_down_ = down;
    else if (btn_kind == 1) rbtn_down_ = down;
    else if (btn_kind == 2) mbtn_down_ = down;

    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        WPARAM wp = 0;
        if (lbtn_down_) wp |= MK_LBUTTON;
        if (rbtn_down_) wp |= MK_RBUTTON;
        if (mbtn_down_) wp |= MK_MBUTTON;
        LPARAM lp = MAKELPARAM(cur_mouse_x_, cur_mouse_y_);
        PostMessageW(bind_hwnd_, wm_msg, wp, lp);
    } else {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = si_flag;
        SendInput(1, &inp, sizeof(INPUT));
    }
}

std::int32_t MachineVision::LeftDown() { SendMouseButton(WM_LBUTTONDOWN, MOUSEEVENTF_LEFTDOWN, true, 0); return 1; }
std::int32_t MachineVision::LeftUp() { SendMouseButton(WM_LBUTTONUP, MOUSEEVENTF_LEFTUP, false, 0); return 1; }
std::int32_t MachineVision::LeftClick() {
    LeftDown();
    int d = (mouse_mode_ == InputMode::Windows) ? mouse_delay_windows_ : mouse_delay_normal_;
    if (d > 0) Sleep(static_cast<DWORD>(d));
    LeftUp();
    return 1;
}
std::int32_t MachineVision::LeftDoubleClick() {
    LeftClick();
    Sleep(30);
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        SendMouseButton(WM_LBUTTONDBLCLK, MOUSEEVENTF_LEFTDOWN, true, 0);
        Sleep(static_cast<DWORD>(std::max(1, mouse_delay_windows_)));
        LeftUp();
    } else {
        LeftClick();
    }
    return 1;
}
std::int32_t MachineVision::RightDown() { SendMouseButton(WM_RBUTTONDOWN, MOUSEEVENTF_RIGHTDOWN, true, 1); return 1; }
std::int32_t MachineVision::RightUp() { SendMouseButton(WM_RBUTTONUP, MOUSEEVENTF_RIGHTUP, false, 1); return 1; }
std::int32_t MachineVision::RightClick() {
    RightDown();
    int d = (mouse_mode_ == InputMode::Windows) ? mouse_delay_windows_ : mouse_delay_normal_;
    if (d > 0) Sleep(static_cast<DWORD>(d));
    RightUp();
    return 1;
}
std::int32_t MachineVision::MiddleDown() { SendMouseButton(WM_MBUTTONDOWN, MOUSEEVENTF_MIDDLEDOWN, true, 2); return 1; }
std::int32_t MachineVision::MiddleUp() { SendMouseButton(WM_MBUTTONUP, MOUSEEVENTF_MIDDLEUP, false, 2); return 1; }
std::int32_t MachineVision::MiddleClick() {
    MiddleDown();
    int d = (mouse_mode_ == InputMode::Windows) ? mouse_delay_windows_ : mouse_delay_normal_;
    if (d > 0) Sleep(static_cast<DWORD>(d));
    MiddleUp();
    return 1;
}

std::int32_t MachineVision::WheelDown() {
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        PostMessageW(bind_hwnd_, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), MAKELPARAM(cur_mouse_x_, cur_mouse_y_));
    } else {
        INPUT inp{}; inp.type = INPUT_MOUSE; inp.mi.dwFlags = MOUSEEVENTF_WHEEL;
        inp.mi.mouseData = static_cast<DWORD>(-WHEEL_DELTA);
        SendInput(1, &inp, sizeof(INPUT));
    }
    return 1;
}

std::int32_t MachineVision::WheelUp() {
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        PostMessageW(bind_hwnd_, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(cur_mouse_x_, cur_mouse_y_));
    } else {
        INPUT inp{}; inp.type = INPUT_MOUSE; inp.mi.dwFlags = MOUSEEVENTF_WHEEL;
        inp.mi.mouseData = static_cast<DWORD>(WHEEL_DELTA);
        SendInput(1, &inp, sizeof(INPUT));
    }
    return 1;
}

std::int32_t MachineVision::GetCursorPos(std::int32_t& x, std::int32_t& y) {
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && mouse_mode_ == InputMode::Windows) {
        x = cur_mouse_x_; y = cur_mouse_y_;
        return 1;
    }
    POINT pt{};
    if (!::GetCursorPos(&pt)) { x = -1; y = -1; return 0; }
    if (bind_hwnd_ && IsWindow(bind_hwnd_)) ::ScreenToClient(bind_hwnd_, &pt);
    x = pt.x; y = pt.y;
    return 1;
}

std::string MachineVision::GetCursorShapeEx(std::int32_t type) {
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || !ci.hCursor) return {};
    ICONINFO ii{};
    if (!GetIconInfo(ci.hCursor, &ii)) return {};
    std::uint32_t h = 0;
    HBITMAP hbm = (type == 1 && ii.hbmColor) ? ii.hbmColor : ii.hbmMask;
    if (hbm) {
        BITMAP bm{};
        if (GetObjectW(hbm, sizeof(bm), &bm) > 0 && bm.bmWidth > 0 && bm.bmHeight > 0) {
            std::size_t sz = static_cast<std::size_t>(bm.bmWidthBytes) * static_cast<std::size_t>(std::abs(bm.bmHeight));
            std::vector<std::uint8_t> bits(sz);
            if (GetBitmapBits(hbm, static_cast<LONG>(sz), bits.data()) > 0) {
                h = fnv1a_32(bits.data(), bits.size());
            }
        }
    }
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    return std::to_string(h);
}

std::string MachineVision::GetCursorShape() { return GetCursorShapeEx(0); }

std::string MachineVision::GetCursorSpot() {
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || !ci.hCursor) return {};
    ICONINFO ii{};
    if (!GetIconInfo(ci.hCursor, &ii)) return {};
    std::string out = std::to_string(ii.xHotspot) + "," + std::to_string(ii.yHotspot);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    return out;
}

std::int32_t MachineVision::LockMouseRect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    if (x1 == 0 && y1 == 0 && x2 == 0 && y2 == 0) {
        return ClipCursor(nullptr) ? 1 : 0;
    }
    RECT rc{x1, y1, x2, y2};
    if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
        POINT tl{x1, y1}, br{x2, y2};
        ::ClientToScreen(bind_hwnd_, &tl);
        ::ClientToScreen(bind_hwnd_, &br);
        rc = {tl.x, tl.y, br.x, br.y};
    }
    return ClipCursor(&rc) ? 1 : 0;
}

std::int32_t MachineVision::SetMouseSpeed(std::int32_t speed) {
    int clamped = std::clamp(speed, 1, 20);
    return SystemParametersInfoW(SPI_SETMOUSESPEED, 0, reinterpret_cast<void*>(static_cast<std::intptr_t>(clamped)), SPIF_SENDCHANGE) ? 1 : 0;
}

std::int32_t MachineVision::GetMouseSpeed() {
    int sp = 10;
    return SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &sp, 0) ? sp : 0;
}

std::int32_t MachineVision::EnableMouseAccuracy(std::int32_t en) {
    int params[3]{0, 0, 0};
    if (!SystemParametersInfoW(SPI_GETMOUSE, 0, params, 0)) return 0;
    params[2] = en ? 1 : 0;
    return SystemParametersInfoW(SPI_SETMOUSE, 0, params, SPIF_SENDCHANGE) ? 1 : 0;
}

void MachineVision::SendKeyEvent(int vk, bool down) {
    UINT scan = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
    if (bind_hwnd_ && IsWindow(bind_hwnd_) && keypad_mode_ == InputMode::Windows) {
        LPARAM lp = static_cast<LPARAM>((scan << 16) | 1u);
        if (!down) lp |= (1u << 30) | (1u << 31);
        PostMessageW(bind_hwnd_, down ? WM_KEYDOWN : WM_KEYUP, static_cast<WPARAM>(vk), lp);
    } else {
        INPUT inp{};
        inp.type = INPUT_KEYBOARD;
        inp.ki.wVk = static_cast<WORD>(vk);
        inp.ki.wScan = static_cast<WORD>(scan);
        inp.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        SendInput(1, &inp, sizeof(INPUT));
    }
}

std::int32_t MachineVision::KeyDown(std::int32_t vk) { SendKeyEvent(vk, true); return 1; }
std::int32_t MachineVision::KeyUp(std::int32_t vk) { SendKeyEvent(vk, false); return 1; }
std::int32_t MachineVision::KeyPress(std::int32_t vk) {
    KeyDown(vk);
    int d = (keypad_mode_ == InputMode::Windows) ? keypad_delay_windows_ : keypad_delay_normal_;
    if (real_keypad_ && d > 0) d = (std::rand() % d) + (d >> 1);
    if (d > 0) Sleep(static_cast<DWORD>(d));
    KeyUp(vk);
    return 1;
}

std::int32_t MachineVision::KeyPressChar(std::string_view key_str) { return KeyPress(parse_key_name(key_str)); }
std::int32_t MachineVision::KeyDownChar(std::string_view key_str) { return KeyDown(parse_key_name(key_str)); }
std::int32_t MachineVision::KeyUpChar(std::string_view key_str) { return KeyUp(parse_key_name(key_str)); }

std::int32_t MachineVision::KeyPressStr(std::string_view key_str, std::int32_t delay_ms) {
    for (char c : key_str) {
        SHORT vk = VkKeyScanA(c);
        if (vk == -1) continue;
        bool shift = (vk & 0x100) != 0;
        if (shift) KeyDown(VK_SHIFT);
        KeyPress(vk & 0xFF);
        if (shift) KeyUp(VK_SHIFT);
        if (delay_ms > 0) Sleep(static_cast<DWORD>(delay_ms));
    }
    return 1;
}

std::int32_t MachineVision::WaitKey(std::int32_t key_code, std::int32_t time_out) {
    ULONGLONG t0 = GetTickCount64();
    while (true) {
        if (key_code == 0) {
            for (int vk = 1; vk < 255; ++vk) {
                if (GetAsyncKeyState(vk) & 0x8000) return vk;
            }
        } else {
            if (GetAsyncKeyState(key_code) & 0x8000) return 1;
        }
        if (time_out > 0 && static_cast<int>(GetTickCount64() - t0) >= time_out) return 0;
        Sleep(10);
    }
}

std::int32_t MachineVision::GetKeyState(std::int32_t vk) {
    return (GetAsyncKeyState(vk) & 0x8000) ? 1 : 0;
}

std::int32_t MachineVision::SetMouseDelay(std::string_view type, std::int32_t delay_ms) {
    if (type == "windows") mouse_delay_windows_ = std::max(0, delay_ms);
    else mouse_delay_normal_ = std::max(0, delay_ms);
    return 1;
}

std::int32_t MachineVision::SetKeypadDelay(std::string_view type, std::int32_t delay_ms) {
    if (type == "windows") keypad_delay_windows_ = std::max(0, delay_ms);
    else keypad_delay_normal_ = std::max(0, delay_ms);
    return 1;
}

std::int32_t MachineVision::EnableRealMouse(std::int32_t en, std::int32_t mousedelay, std::int32_t mousestep) {
    if (en < 0 || en > 4) return 0;
    real_mouse_mode_ = en;
    real_mouse_delay_ = std::max(0, mousedelay);
    real_mouse_step_ = std::max(1, mousestep);
    return 1;
}

std::int32_t MachineVision::EnableRealKeypad(std::int32_t en) {
    real_keypad_ = (en != 0);
    return 1;
}

std::int32_t MachineVision::SetSendStringDelay(std::int32_t delay_ms) {
    send_string_delay_ = std::max(0, delay_ms);
    return 1;
}

std::int32_t MachineVision::SendString(std::int32_t hwnd_val, std::string_view str) {
    HWND hwnd = hwnd_i32(hwnd_val);
    if (!IsWindow(hwnd)) return 0;
    std::wstring w = str_to_wide(str);
    for (wchar_t ch : w) {
        SendMessageW(hwnd, WM_CHAR, static_cast<WPARAM>(ch), 1);
        if (send_string_delay_ > 0) Sleep(static_cast<DWORD>(send_string_delay_));
    }
    return 1;
}

std::int32_t MachineVision::SendString2(std::int32_t hwnd_val, std::string_view str) {
    HWND hwnd = hwnd_i32(hwnd_val);
    if (!IsWindow(hwnd)) return 0;
    std::wstring w = str_to_wide(str);
    for (wchar_t ch : w) {
        PostMessageW(hwnd, WM_CHAR, static_cast<WPARAM>(ch), 1);
        if (send_string_delay_ > 0) Sleep(static_cast<DWORD>(send_string_delay_));
    }
    return 1;
}

std::int32_t MachineVision::SendStringIme(std::string_view str) {
    std::wstring w = str_to_wide(str);
    for (wchar_t ch : w) {
        INPUT inp[2]{};
        inp[0].type = INPUT_KEYBOARD;
        inp[0].ki.wScan = ch;
        inp[0].ki.dwFlags = KEYEVENTF_UNICODE;
        inp[1].type = INPUT_KEYBOARD;
        inp[1].ki.wScan = ch;
        inp[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(2, inp, sizeof(INPUT));
        if (send_string_delay_ > 0) Sleep(static_cast<DWORD>(send_string_delay_));
    }
    return 1;
}

std::int32_t MachineVision::SendStringIme2(std::int32_t hwnd_val, std::string_view str, std::int32_t mode) {
    if (mode == 0) {
        HWND hwnd = hwnd_i32(hwnd_val);
        if (!IsWindow(hwnd)) return 0;
        std::wstring w = str_to_wide(str);
        for (wchar_t ch : w) {
            SendMessageW(hwnd, WM_IME_CHAR, static_cast<WPARAM>(ch), 1);
            if (send_string_delay_ > 0) Sleep(static_cast<DWORD>(send_string_delay_));
        }
        return 1;
    }
    return SendStringIme(str);
}

std::int32_t MachineVision::SendPaste(std::int32_t hwnd_val) {
    HWND hwnd = hwnd_i32(hwnd_val);
    if (!IsWindow(hwnd)) return 0;
    SendMessageW(hwnd, WM_PASTE, 0, 0);
    return 1;
}

std::int32_t MachineVision::ActiveInputMethod(std::int32_t hwnd_val, std::string_view id) {
    HKL hkl = find_hkl_by_name(id);
    if (!hkl) return 0;
    HWND hwnd = hwnd_i32(hwnd_val);
    if (IsWindow(hwnd)) {
        PostMessageW(hwnd, WM_INPUTLANGCHANGEREQUEST, 0, reinterpret_cast<LPARAM>(hkl));
        return 1;
    }
    return ActivateKeyboardLayout(hkl, KLF_SETFORPROCESS) ? 1 : 0;
}

std::int32_t MachineVision::CheckInputMethod(std::int32_t hwnd_val, std::string_view id) {
    HKL target = find_hkl_by_name(id);
    if (!target) return 0;
    DWORD tid = hwnd_val ? GetWindowThreadProcessId(hwnd_i32(hwnd_val), nullptr) : GetCurrentThreadId();
    return (GetKeyboardLayout(tid) == target) ? 1 : 0;
}

std::int32_t MachineVision::FindInputMethod(std::string_view id) {
    return find_hkl_by_name(id) ? 1 : 0;
}

std::int32_t MachineVision::EnableIme(std::int32_t en) {
    HWND h = bind_hwnd_ ? bind_hwnd_ : ::GetForegroundWindow();
    if (!h) return 0;
    HIMC himc = ImmGetContext(h);
    if (!himc) return 0;
    BOOL ok = ImmSetOpenStatus(himc, en != 0);
    ImmReleaseContext(h, himc);
    return ok ? 1 : 0;
}

} // namespace mv
