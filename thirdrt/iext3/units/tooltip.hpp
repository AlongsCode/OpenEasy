#pragma once
#include "../library.hpp"
namespace iext3 {
class Tooltip {
    HWND window{};
    std::wstring caption;

  public:
    void show(HWND owner, std::string_view value) {
        auto text = edk::os::to_wide(value);
        if (text == caption)
            return;
        if (!window) {
            window =
                CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!window)
                return;
        }
        TOOLINFOW tool{sizeof(tool)};
        tool.hwnd = owner;
        tool.uId = reinterpret_cast<UINT_PTR>(owner);
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        SendMessageW(window, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        caption = std::move(text);
        if (!caption.empty()) {
            tool.lpszText = caption.data();
            SendMessageW(window, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        }
    }
};
} // namespace iext3