#pragma once
#ifndef EDK_OS_WIN32_UTF8_HPP
#define EDK_OS_WIN32_UTF8_HPP

// 显式 CP_UTF8 <-> UTF-16 转换（短串优先栈缓冲）及 *W 版本的窗口/ListView/TreeView/菜单辅助。

#ifndef _WIN32
#error "edk/os/win32/utf8.hpp is Windows-only."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

#include <cstddef>
#include <cwchar>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace edk::os::win32 {

// 短文本优先走栈缓冲的 UTF-8 -> UTF-16 转换器
template <std::size_t StackChars = 256>
class WideBuf {
    static_assert(StackChars >= 2, "WideBuf StackChars must be at least 2");

public:
    WideBuf() noexcept { stack_[0] = L'\0'; }

    explicit WideBuf(std::string_view utf8) { assign(utf8); }

    explicit WideBuf(const char* utf8) {
        if (utf8 && *utf8 != '\0') {
            assign(std::string_view(utf8));
        } else {
            stack_[0] = L'\0';
        }
    }

    WideBuf(const WideBuf&) = delete;
    WideBuf& operator=(const WideBuf&) = delete;

    void assign(std::string_view utf8) {
        heap_.clear();
        size_ = 0;
        stack_[0] = L'\0';

        if (utf8.empty()) return;
        if (utf8.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return;

        const int srcLen = static_cast<int>(utf8.size());

        // Fast path: UTF-16 code units never exceed UTF-8 byte count (<= 1 wchar_t/byte).
        if (utf8.size() < StackChars) {
            const int written = ::MultiByteToWideChar(
                CP_UTF8, 0, utf8.data(), srcLen, stack_, static_cast<int>(StackChars - 1));
            if (written > 0) {
                stack_[written] = L'\0';
                size_ = static_cast<std::size_t>(written);
            }
            return;
        }

        const int need = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), srcLen, nullptr, 0);
        if (need <= 0) return;

        if (static_cast<std::size_t>(need) < StackChars) {
            const int written = ::MultiByteToWideChar(
                CP_UTF8, 0, utf8.data(), srcLen, stack_, need);
            if (written > 0) {
                stack_[written] = L'\0';
                size_ = static_cast<std::size_t>(written);
            }
            return;
        }

        heap_.resize(static_cast<std::size_t>(need));
        const int written = ::MultiByteToWideChar(
            CP_UTF8, 0, utf8.data(), srcLen, heap_.data(), need);
        if (written > 0) {
            heap_.resize(static_cast<std::size_t>(written));
            size_ = heap_.size();
        } else {
            heap_.clear();
        }
    }

    [[nodiscard]] const wchar_t* c_str() const noexcept {
        return heap_.empty() ? stack_ : heap_.c_str();
    }

    [[nodiscard]] wchar_t* data() noexcept {
        return heap_.empty() ? stack_ : heap_.data();
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] bool uses_heap() const noexcept { return !heap_.empty(); }

    [[nodiscard]] std::wstring_view view() const noexcept {
        return std::wstring_view(c_str(), size_);
    }

    operator LPCWSTR() const noexcept { return c_str(); }

private:
    wchar_t      stack_[StackChars]{};
    std::wstring heap_;
    std::size_t  size_ = 0;
};

// Explicit CP_UTF8 conversions (never CP_ACP / GBK).
[[nodiscard]] inline std::wstring to_wide(std::string_view utf8) {
    if (utf8.empty()) return {};
    if (utf8.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return {};
    const int srcLen = static_cast<int>(utf8.size());
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), srcLen, nullptr, 0);
    if (need <= 0) return {};
    std::wstring out(static_cast<std::size_t>(need), L'\0');
    const int written = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), srcLen, out.data(), need);
    if (written <= 0) return {};
    out.resize(static_cast<std::size_t>(written));
    return out;
}

[[nodiscard]] inline std::wstring to_wide(const char* utf8) {
    return (utf8 && *utf8 != '\0') ? to_wide(std::string_view(utf8)) : std::wstring{};
}

[[nodiscard]] inline std::string from_wide(std::wstring_view wide) {
    if (wide.empty()) return {};
    if (wide.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return {};
    const int srcLen = static_cast<int>(wide.size());

    // Stack-first fast path for short wide strings (at most 3 UTF-8 bytes per BMP wchar_t,
    // 4 UTF-8 bytes per surrogate pair = 2 bytes per wchar_t, so worst case is 3 * len).
    if (wide.size() <= 85) {
        char stack[256];
        const int written = ::WideCharToMultiByte(
            CP_UTF8, 0, wide.data(), srcLen, stack, static_cast<int>(sizeof(stack)), nullptr, nullptr);
        if (written > 0) {
            return std::string(stack, static_cast<std::size_t>(written));
        }
    }

    const int need = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), srcLen, nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out(static_cast<std::size_t>(need), '\0');
    const int written = ::WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), srcLen, out.data(), need, nullptr, nullptr);
    if (written <= 0) return {};
    out.resize(static_cast<std::size_t>(written));
    return out;
}

[[nodiscard]] inline std::string from_wide(const wchar_t* wide) {
    return (wide && *wide != L'\0') ? from_wide(std::wstring_view(wide)) : std::string{};
}

// ============================================================================
// 2. Explicit *W Window Text & Creation Helpers
// ============================================================================
[[nodiscard]] inline HWND create_window(
    DWORD exStyle,
    std::string_view className,
    std::string_view windowName,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent,
    HMENU menuOrId,
    HINSTANCE instance = nullptr,
    void* param = nullptr) noexcept
{
    WideBuf<128> wClass(className);
    WideBuf<256> wTitle(windowName);
    HINSTANCE hInst = instance ? instance : ::GetModuleHandleW(nullptr);
    return ::CreateWindowExW(
        exStyle, wClass.c_str(), wTitle.c_str(), style,
        x, y, width, height, parent, menuOrId, hInst, param);
}

[[nodiscard]] inline HWND create_child_window(
    DWORD exStyle,
    std::string_view className,
    std::string_view windowName,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent,
    UINT controlId,
    HINSTANCE instance = nullptr,
    void* param = nullptr) noexcept
{
    return create_window(
        exStyle, className, windowName, style | WS_CHILD,
        x, y, width, height, parent,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(controlId)),
        instance, param);
}

inline bool set_window_text(HWND hWnd, std::string_view utf8) noexcept {
    if (!hWnd || !::IsWindow(hWnd)) return false;
    WideBuf<256> wText(utf8);
    return ::SetWindowTextW(hWnd, wText.c_str()) != FALSE;
}

[[nodiscard]] inline std::string get_window_text(HWND hWnd) {
    if (!hWnd || !::IsWindow(hWnd)) return {};
    const int len = ::GetWindowTextLengthW(hWnd);
    if (len <= 0) return {};

    if (len < 256) {
        wchar_t stack[256];
        const int got = ::GetWindowTextW(hWnd, stack, static_cast<int>(sizeof(stack) / sizeof(stack[0])));
        if (got <= 0) return {};
        return from_wide(std::wstring_view(stack, static_cast<std::size_t>(got)));
    }

    std::wstring buf(static_cast<std::size_t>(len) + 1u, L'\0');
    const int got = ::GetWindowTextW(hWnd, buf.data(), len + 1);
    if (got <= 0) return {};
    return from_wide(std::wstring_view(buf.data(), static_cast<std::size_t>(got)));
}

[[nodiscard]] inline std::string get_class_name(HWND hWnd) {
    if (!hWnd || !::IsWindow(hWnd)) return {};
    wchar_t buf[256]{};
    const int got = ::GetClassNameW(hWnd, buf, static_cast<int>(sizeof(buf) / sizeof(buf[0])));
    if (got <= 0) return {};
    return from_wide(std::wstring_view(buf, static_cast<std::size_t>(got)));
}

// ============================================================================
// 3. Explicit *W ListView (SysListView32) Helpers
// ============================================================================
inline int lv_insert_column(
    HWND hList,
    int colIndex,
    std::string_view text,
    int width = 100,
    int fmt = LVCFMT_LEFT) noexcept
{
    if (!hList || !::IsWindow(hList)) return -1;
    WideBuf<256> wText(text);
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    col.fmt = fmt;
    col.cx = width;
    col.iSubItem = colIndex;
    col.pszText = wText.data();
    return static_cast<int>(::SendMessageW(
        hList, LVM_INSERTCOLUMNW, static_cast<WPARAM>(colIndex), reinterpret_cast<LPARAM>(&col)));
}

[[nodiscard]] inline std::string lv_get_column_text(HWND hList, int colIndex) {
    if (!hList || !::IsWindow(hList)) return {};
    std::size_t cap = 256;
    while (cap <= 65536) {
        std::wstring buf(cap, L'\0');
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT;
        col.pszText = buf.data();
        col.cchTextMax = static_cast<int>(cap);
        if (!::SendMessageW(hList, LVM_GETCOLUMNW, static_cast<WPARAM>(colIndex), reinterpret_cast<LPARAM>(&col))) {
            return {};
        }
        const std::size_t len = std::wcslen(buf.c_str());
        if (len + 1 < cap || cap == 65536) {
            return from_wide(std::wstring_view(buf.data(), len));
        }
        cap *= 2;
    }
    return {};
}

inline int lv_insert_item(
    HWND hList,
    int itemIndex,
    std::string_view text,
    LPARAM lParam = 0) noexcept
{
    if (!hList || !::IsWindow(hList)) return -1;
    WideBuf<256> wText(text);
    LVITEMW item{};
    item.mask = LVIF_TEXT | LVIF_PARAM;
    item.iItem = itemIndex;
    item.iSubItem = 0;
    item.pszText = wText.data();
    item.lParam = lParam;
    return static_cast<int>(::SendMessageW(
        hList, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item)));
}

inline bool lv_set_item_text(
    HWND hList,
    int itemIndex,
    int subItemIndex,
    std::string_view text) noexcept
{
    if (!hList || !::IsWindow(hList)) return false;
    WideBuf<256> wText(text);
    LVITEMW item{};
    item.iSubItem = subItemIndex;
    item.pszText = wText.data();
    return ::SendMessageW(
        hList, LVM_SETITEMTEXTW, static_cast<WPARAM>(itemIndex), reinterpret_cast<LPARAM>(&item)) != 0;
}

[[nodiscard]] inline std::string lv_get_item_text(HWND hList, int itemIndex, int subItemIndex = 0) {
    if (!hList || !::IsWindow(hList)) return {};
    std::size_t cap = 256;
    while (cap <= 65536) {
        std::wstring buf(cap, L'\0');
        LVITEMW item{};
        item.iSubItem = subItemIndex;
        item.pszText = buf.data();
        item.cchTextMax = static_cast<int>(cap);
        const auto got = static_cast<std::size_t>(::SendMessageW(
            hList, LVM_GETITEMTEXTW, static_cast<WPARAM>(itemIndex), reinterpret_cast<LPARAM>(&item)));
        if (got + 1 < cap || cap == 65536) {
            return from_wide(std::wstring_view(buf.data(), got));
        }
        cap *= 2;
    }
    return {};
}

// ============================================================================
// 4. Explicit *W TreeView (SysTreeView32) Helpers
// ============================================================================
inline HTREEITEM tv_insert_item(
    HWND hTree,
    HTREEITEM hParent,
    HTREEITEM hInsertAfter,
    std::string_view text,
    LPARAM lParam = 0) noexcept
{
    if (!hTree || !::IsWindow(hTree)) return nullptr;
    WideBuf<256> wText(text);
    TVINSERTSTRUCTW tvis{};
    tvis.hParent = hParent;
    tvis.hInsertAfter = hInsertAfter;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM;
    tvis.item.pszText = wText.data();
    tvis.item.lParam = lParam;
    return reinterpret_cast<HTREEITEM>(::SendMessageW(
        hTree, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&tvis)));
}

inline bool tv_set_item_text(HWND hTree, HTREEITEM hItem, std::string_view text) noexcept {
    if (!hTree || !::IsWindow(hTree) || !hItem) return false;
    WideBuf<256> wText(text);
    TVITEMW item{};
    item.mask = TVIF_HANDLE | TVIF_TEXT;
    item.hItem = hItem;
    item.pszText = wText.data();
    return ::SendMessageW(hTree, TVM_SETITEMW, 0, reinterpret_cast<LPARAM>(&item)) != 0;
}

[[nodiscard]] inline std::string tv_get_item_text(HWND hTree, HTREEITEM hItem) {
    if (!hTree || !::IsWindow(hTree) || !hItem) return {};
    std::size_t cap = 256;
    while (cap <= 65536) {
        std::wstring buf(cap, L'\0');
        TVITEMW item{};
        item.mask = TVIF_HANDLE | TVIF_TEXT;
        item.hItem = hItem;
        item.pszText = buf.data();
        item.cchTextMax = static_cast<int>(cap);
        if (!::SendMessageW(hTree, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item))) {
            return {};
        }
        const std::size_t len = std::wcslen(buf.c_str());
        if (len + 1 < cap || cap == 65536) {
            return from_wide(std::wstring_view(buf.data(), len));
        }
        cap *= 2;
    }
    return {};
}

// ============================================================================
// 5. Explicit *W Menu Helpers
// ============================================================================
inline bool menu_append(
    HMENU hMenu,
    UINT id,
    std::string_view text,
    UINT fType = MFT_STRING,
    UINT fState = MFS_ENABLED) noexcept
{
    if (!hMenu) return false;
    WideBuf<256> wText(text);
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);
    mii.fMask = MIIM_ID | MIIM_FTYPE | MIIM_STATE | MIIM_STRING;
    mii.wID = id;
    mii.fType = fType;
    mii.fState = fState;
    mii.dwTypeData = wText.data();
    return ::InsertMenuItemW(hMenu, static_cast<UINT>(-1), TRUE, &mii) != FALSE;
}

inline bool menu_append_popup(HMENU hMenu, HMENU hSubMenu, std::string_view text) noexcept {
    if (!hMenu || !hSubMenu) return false;
    WideBuf<256> wText(text);
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);
    mii.fMask = MIIM_SUBMENU | MIIM_STRING;
    mii.hSubMenu = hSubMenu;
    mii.dwTypeData = wText.data();
    return ::InsertMenuItemW(hMenu, static_cast<UINT>(-1), TRUE, &mii) != FALSE;
}

[[nodiscard]] inline std::string menu_get_text(HMENU hMenu, UINT item, bool byPosition = false) {
    if (!hMenu) return {};
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(MENUITEMINFOW);
    mii.fMask = MIIM_STRING;
    mii.dwTypeData = nullptr;
    mii.cch = 0;
    if (!::GetMenuItemInfoW(hMenu, item, byPosition ? TRUE : FALSE, &mii) || mii.cch == 0) {
        return {};
    }
    std::wstring buf(static_cast<std::size_t>(mii.cch) + 1u, L'\0');
    mii.dwTypeData = buf.data();
    mii.cch = static_cast<UINT>(buf.size());
    if (!::GetMenuItemInfoW(hMenu, item, byPosition ? TRUE : FALSE, &mii)) {
        return {};
    }
    return from_wide(std::wstring_view(buf.data(), static_cast<std::size_t>(mii.cch)));
}

} // namespace edk::os::win32

#endif // EDK_OS_WIN32_UTF8_HPP
