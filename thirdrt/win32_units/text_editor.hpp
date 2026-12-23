#pragma once
#include "library.hpp"
namespace THIRDRT_UNIT_NAMESPACE {
namespace editor_detail {
struct State {
    const wchar_t *title;
    std::wstring text;
};
constexpr int dialog_resource = 9900, text_control = 9901;
inline INT_PTR CALLBACK dialog(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto state = reinterpret_cast<State *>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<State *>(lp);
        SetWindowLongPtrW(hwnd, DWLP_USER, lp);
        SetWindowTextW(hwnd, state->title);
        SetDlgItemTextW(hwnd, text_control, state->text.c_str());
        return TRUE;
    }
    if (msg == WM_COMMAND && state) {
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK) {
            HWND field = GetDlgItem(hwnd, text_control);
            state->text.resize(size_t(GetWindowTextLengthW(field)) + 1);
            state->text.resize(GetWindowTextW(field, state->text.data(), int(state->text.size())));
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
    }
    return FALSE;
}
} // namespace editor_detail
inline std::optional<std::wstring> edit_text(HWND owner, const wchar_t *title, std::wstring data) {
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&editor_detail::dialog), &module);
    editor_detail::State state{title, std::move(data)};
    if (DialogBoxParamW(module, MAKEINTRESOURCEW(editor_detail::dialog_resource), GetAncestor(owner, GA_ROOT),
                        editor_detail::dialog, reinterpret_cast<LPARAM>(&state)) != IDOK)
        return {};
    return std::move(state.text);
}
} // namespace THIRDRT_UNIT_NAMESPACE