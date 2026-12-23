#include "../library.hpp"

#include <array>
#include <cstdint>
#include <cstring>

#if defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 1「模拟按键」

namespace {

#if defined(_WIN32)

bool isExtendedVirtualKey(WORD vk) noexcept {
    switch (vk) {
    case VK_RMENU:
    case VK_RCONTROL:
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:
    case VK_NEXT:
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN:
    case VK_NUMLOCK:
    case VK_CANCEL:
    case VK_SNAPSHOT:
    case VK_DIVIDE:
    case VK_LWIN:
    case VK_RWIN:
    case VK_APPS:
        return true;
    default:
        return false;
    }
}

WORD resolveWinVirtualKey(const edk::any_arg& arg) {
    const auto* raw = arg.raw();
    if (!raw) {
        return 0;
    }
    const HKL hkl = ::GetKeyboardLayout(0);
    switch (arg.type()) {
    case abi::sdt_text: {
        const std::wstring wide = edk::os::to_wide(arg.as_text());
        if (wide.empty()) {
            return 0;
        }
        const SHORT scan = ::VkKeyScanExW(wide[0], hkl);
        return (scan == -1) ? 0 : static_cast<WORD>(scan & 0xFF);
    }
    case abi::sdt_bin: {
        const auto bytes = arg.as_bytes();
        if (bytes.size() < sizeof(wchar_t)) {
            return 0;
        }
        wchar_t ch = L'\0';
        std::memcpy(&ch, bytes.data(), sizeof(ch));
        if (ch == L'\0') {
            return 0;
        }
        const SHORT scan = ::VkKeyScanExW(ch, hkl);
        return (scan == -1) ? 0 : static_cast<WORD>(scan & 0xFF);
    }
    case abi::sdt_byte:
        return static_cast<WORD>(raw->m_byte);
    case abi::sdt_short:
        return static_cast<WORD>(raw->m_short & 0xFF);
    case abi::sdt_uint16:
        return static_cast<WORD>(raw->m_uint16 & 0xFF);
    case abi::sdt_int:
        return static_cast<WORD>(raw->m_int & 0xFF);
    case abi::sdt_uint32:
        return static_cast<WORD>(raw->m_uint & 0xFF);
    case abi::sdt_int64:
        return static_cast<WORD>(raw->m_int64 & 0xFF);
    case abi::sdt_uint64:
        return static_cast<WORD>(raw->m_uint64 & 0xFF);
    case abi::sdt_int_ptr:
        return static_cast<WORD>(raw->m_intptr & 0xFF);
    case abi::sdt_ptr:
        return static_cast<WORD>(raw->m_uintptr & 0xFF);
    default:
        return 0;
    }
}

#elif defined(__linux__)

struct XDisplay;

template <typename Fn>
bool loadSym(void* lib, const char* name, Fn& out) noexcept {
    void* sym = ::dlsym(lib, name);
    if (!sym) {
        out = nullptr;
        return false;
    }
    std::memcpy(&out, &sym, sizeof(out));
    return true;
}

unsigned long vkToX11KeySym(std::uint8_t vk) noexcept {
    if (vk >= 0x30 && vk <= 0x39) {
        return static_cast<unsigned long>(vk); // '0'..'9'
    }
    if (vk >= 0x41 && vk <= 0x5A) {
        return static_cast<unsigned long>(vk + 0x20); // 'a'..'z'
    }
    if (vk >= 0x60 && vk <= 0x69) {
        return 0xFFB0UL + static_cast<unsigned long>(vk - 0x60); // XK_KP_0..9
    }
    if (vk >= 0x70 && vk <= 0x87) {
        return 0xFFBEUL + static_cast<unsigned long>(vk - 0x70); // XK_F1..F24
    }

    switch (vk) {
    case 0x08: return 0xFF08UL; // XK_BackSpace
    case 0x09: return 0xFF09UL; // XK_Tab
    case 0x0C: return 0xFF0BUL; // XK_Clear
    case 0x0D: return 0xFF0DUL; // XK_Return
    case 0x10:
    case 0xA0: return 0xFFE1UL; // XK_Shift_L
    case 0xA1: return 0xFFE2UL; // XK_Shift_R
    case 0x11:
    case 0xA2: return 0xFFE3UL; // XK_Control_L
    case 0xA3: return 0xFFE4UL; // XK_Control_R
    case 0x12:
    case 0xA4: return 0xFFE9UL; // XK_Alt_L
    case 0xA5: return 0xFFEAUL; // XK_Alt_R
    case 0x13: return 0xFF13UL; // XK_Pause
    case 0x14: return 0xFFE5UL; // XK_Caps_Lock
    case 0x1B: return 0xFF1BUL; // XK_Escape
    case 0x20: return 0x0020UL; // XK_space
    case 0x21: return 0xFF55UL; // XK_Page_Up
    case 0x22: return 0xFF56UL; // XK_Page_Down
    case 0x23: return 0xFF57UL; // XK_End
    case 0x24: return 0xFF50UL; // XK_Home
    case 0x25: return 0xFF51UL; // XK_Left
    case 0x26: return 0xFF52UL; // XK_Up
    case 0x27: return 0xFF53UL; // XK_Right
    case 0x28: return 0xFF54UL; // XK_Down
    case 0x2C: return 0xFF61UL; // XK_Print
    case 0x2D: return 0xFF63UL; // XK_Insert
    case 0x2E: return 0xFFFFUL; // XK_Delete
    case 0x5B: return 0xFFEBUL; // XK_Super_L
    case 0x5C: return 0xFFECUL; // XK_Super_R
    case 0x5D: return 0xFF67UL; // XK_Menu
    case 0x6A: return 0xFFAAUL; // XK_KP_Multiply
    case 0x6B: return 0xFFABUL; // XK_KP_Add
    case 0x6C: return 0xFFACUL; // XK_KP_Separator
    case 0x6D: return 0xFFADUL; // XK_KP_Subtract
    case 0x6E: return 0xFFAEUL; // XK_KP_Decimal
    case 0x6F: return 0xFFAFUL; // XK_KP_Divide
    case 0x90: return 0xFF7FUL; // XK_Num_Lock
    case 0x91: return 0xFF14UL; // XK_Scroll_Lock
    case 0xBA: return 0x003BUL; // ';'
    case 0xBB: return 0x003DUL; // '='
    case 0xBC: return 0x002CUL; // ','
    case 0xBD: return 0x002DUL; // '-'
    case 0xBE: return 0x002EUL; // '.'
    case 0xBF: return 0x002FUL; // '/'
    case 0xC0: return 0x0060UL; // '`'
    case 0xDB: return 0x005BUL; // '['
    case 0xDC: return 0x005CUL; // '\\'
    case 0xDD: return 0x005DUL; // ']'
    case 0xDE: return 0x0027UL; // '\''
    default:   return 0UL;
    }
}

unsigned long resolveLinuxKeySym(const edk::any_arg& arg) noexcept {
    const auto* raw = arg.raw();
    if (!raw) {
        return 0UL;
    }
    switch (arg.type()) {
    case abi::sdt_text: {
        const auto text = arg.as_text();
        if (text.empty()) {
            return 0UL;
        }
        const auto ch = static_cast<unsigned char>(text[0]);
        if (ch >= 0x20 && ch <= 0x7E) {
            return static_cast<unsigned long>(ch);
        }
        return vkToX11KeySym(ch);
    }
    case abi::sdt_bin: {
        const auto bytes = arg.as_bytes();
        if (bytes.size() < 2) {
            return 0UL;
        }
        const std::uint16_t code = static_cast<std::uint16_t>(bytes[0]) |
            (static_cast<std::uint16_t>(bytes[1]) << 8);
        if (code >= 0x20 && code <= 0x7E) {
            return static_cast<unsigned long>(code);
        }
        return code > 0 ? (0x01000000UL | static_cast<unsigned long>(code)) : 0UL;
    }
    case abi::sdt_byte:
        return vkToX11KeySym(raw->m_byte);
    case abi::sdt_short:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_short & 0xFF));
    case abi::sdt_uint16:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_uint16 & 0xFF));
    case abi::sdt_int:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_int & 0xFF));
    case abi::sdt_uint32:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_uint & 0xFF));
    case abi::sdt_int64:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_int64 & 0xFF));
    case abi::sdt_uint64:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_uint64 & 0xFF));
    case abi::sdt_int_ptr:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_intptr & 0xFF));
    case abi::sdt_ptr:
        return vkToX11KeySym(static_cast<std::uint8_t>(raw->m_uintptr & 0xFF));
    default:
        return 0UL;
    }
}

#endif

void fnSimulateKey(
    edk::any_arg 虚拟键值1,
    std::optional<edk::any_arg> 虚拟键值2,
    std::optional<edk::any_arg> 虚拟键值3) {
#if defined(_WIN32)
    std::array<WORD, 3> keys{};
    std::size_t keyCount = 0;

    if (const WORD k1 = resolveWinVirtualKey(虚拟键值1); k1 != 0) {
        keys[keyCount++] = k1;
    }
    if (虚拟键值2.has_value()) {
        if (const WORD k2 = resolveWinVirtualKey(*虚拟键值2); k2 != 0) {
            keys[keyCount++] = k2;
        }
    }
    if (虚拟键值3.has_value()) {
        if (const WORD k3 = resolveWinVirtualKey(*虚拟键值3); k3 != 0) {
            keys[keyCount++] = k3;
        }
    }
    if (keyCount == 0) {
        return;
    }

    std::array<INPUT, 6> inputs{};
    UINT idx = 0;
    for (std::size_t i = 0; i < keyCount; ++i) {
        INPUT& in = inputs[idx++];
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = keys[i];
        in.ki.wScan = static_cast<WORD>(::MapVirtualKeyW(keys[i], MAPVK_VK_TO_VSC));
        in.ki.dwFlags = isExtendedVirtualKey(keys[i]) ? KEYEVENTF_EXTENDEDKEY : 0u;
    }
    for (std::size_t i = keyCount; i > 0; --i) {
        const WORD vk = keys[i - 1];
        INPUT& in = inputs[idx++];
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(::MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        in.ki.dwFlags = KEYEVENTF_KEYUP | (isExtendedVirtualKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0u);
    }
    ::SendInput(idx, inputs.data(), sizeof(INPUT));

#elif defined(__linux__)
    std::array<unsigned long, 3> syms{};
    std::size_t symCount = 0;

    if (const unsigned long s1 = resolveLinuxKeySym(虚拟键值1); s1 != 0UL) {
        syms[symCount++] = s1;
    }
    if (虚拟键值2.has_value()) {
        if (const unsigned long s2 = resolveLinuxKeySym(*虚拟键值2); s2 != 0UL) {
            syms[symCount++] = s2;
        }
    }
    if (虚拟键值3.has_value()) {
        if (const unsigned long s3 = resolveLinuxKeySym(*虚拟键值3); s3 != 0UL) {
            syms[symCount++] = s3;
        }
    }
    if (symCount == 0) {
        return;
    }

    void* x11 = ::dlopen("libX11.so.6", RTLD_LAZY);
    if (!x11) {
        x11 = ::dlopen("libX11.so", RTLD_LAZY);
    }
    if (!x11) {
        return;
    }
    void* xtst = ::dlopen("libXtst.so.6", RTLD_LAZY);
    if (!xtst) {
        xtst = ::dlopen("libXtst.so", RTLD_LAZY);
    }
    if (!xtst) {
        ::dlclose(x11);
        return;
    }

    using OpenDisplayFn = XDisplay* (*)(const char*);
    using CloseDisplayFn = int (*)(XDisplay*);
    using FlushFn = int (*)(XDisplay*);
    using KeysymToKeycodeFn = unsigned char (*)(XDisplay*, unsigned long);
    using FakeKeyEventFn = int (*)(XDisplay*, unsigned int, int, unsigned long);

    OpenDisplayFn openDisplay = nullptr;
    CloseDisplayFn closeDisplay = nullptr;
    FlushFn flush = nullptr;
    KeysymToKeycodeFn keysymToKeycode = nullptr;
    FakeKeyEventFn fakeKeyEvent = nullptr;

    if (loadSym(x11, "XOpenDisplay", openDisplay) &&
        loadSym(x11, "XCloseDisplay", closeDisplay) &&
        loadSym(x11, "XFlush", flush) &&
        loadSym(x11, "XKeysymToKeycode", keysymToKeycode) &&
        loadSym(xtst, "XTestFakeKeyEvent", fakeKeyEvent)) {
        if (XDisplay* dpy = openDisplay(nullptr)) {
            std::array<unsigned int, 3> keycodes{};
            std::size_t codeCount = 0;
            for (std::size_t i = 0; i < symCount; ++i) {
                const unsigned char code = keysymToKeycode(dpy, syms[i]);
                if (code != 0u) {
                    keycodes[codeCount++] = static_cast<unsigned int>(code);
                }
            }
            for (std::size_t i = 0; i < codeCount; ++i) {
                fakeKeyEvent(dpy, keycodes[i], 1, 0UL);
            }
            for (std::size_t i = codeCount; i > 0; --i) {
                fakeKeyEvent(dpy, keycodes[i - 1], 0, 0UL);
            }
            flush(dpy);
            closeDisplay(dpy);
        }
    }

    ::dlclose(xtst);
    ::dlclose(x11);

#else
    (void)虚拟键值1;
    (void)虚拟键值2;
    (void)虚拟键值3;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 1, eapi_fnSimulateKey, fnSimulateKey,
    (edk::command_desc{"模拟按键", "SimulateKey",
        "模拟键盘的输入。", 1,
        edk::cmd_state_cross()}),
    edk::arg("虚拟键值1"),
    edk::arg("虚拟键值2"),
    edk::arg("虚拟键值3"))
