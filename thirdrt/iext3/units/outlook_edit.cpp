#include "controls.hpp"
namespace iext3 {
namespace {
LRESULT CALLBACK editor_proc(HWND wnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto *ctl = reinterpret_cast<Outlook *>(data);
    if (msg == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
        ctl->finish_edit(w == VK_RETURN);
        return 0;
    }
    if (msg == WM_KILLFOCUS) {
        ctl->finish_edit(true);
        return 0;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(wnd, editor_proc, id);
    return DefSubclassProc(wnd, msg, w, l);
}
} // namespace
void Outlook::edit_name() {
    if (editor)
        return;
    for (auto &row : rows()) {
        if (row.folder != num(FolderIndex) || row.item != num(ItemIndex))
            continue;
        auto &f = folders[row.folder];
        Item &entry = row.item < 0 ? static_cast<Item &>(f) : f.items[row.item];
        if (entry.disabled)
            return;
        auto name = edk::os::to_wide(entry.text);
        auto r = row.rect;
        editor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", name.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 r.left, r.top, r.right - r.left, r.bottom - r.top, window, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
        if (!editor)
            return;
        edit_folder = row.folder;
        edit_item = row.item;
        SetWindowSubclass(editor, editor_proc, 1, reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SetFocus(editor);
        return;
    }
}
void Outlook::finish_edit(bool accept) {
    auto wnd = std::exchange(editor, nullptr);
    if (!wnd)
        return;
    int f = edit_folder, i = edit_item;
    std::wstring wide(GetWindowTextLengthW(wnd) + 1, L'\0');
    wide.resize(GetWindowTextW(wnd, wide.data(), int(wide.size())));
    DestroyWindow(wnd);
    if (!accept)
        return;
    auto text = edk::os::from_wide(wide);
    abi::event_notify2 e{};
    e.m_dwFormId = id.form;
    e.m_dwUnitId = id.unit;
    e.m_nEventIndex = (i < 0 ? 3 : 2);
    e.m_nArgCount = 1;
    e.m_arg[0].m_inf.m_dtDataType = abi::sdt_text;
    e.m_arg[0].m_inf.m_pText = text.data();
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
    if (handled && e.m_blHasRetVal && !e.m_infRetData.m_bool)
        return;
    if (auto folder = at(folders, f)) {
        Item *item = i < 0 ? static_cast<Item *>(folder) : at(folder->items, i);
        if (item) {
            item->text = std::move(text);
            dirty = true;
            refresh();
        }
    }
}
bool Outlook::enabled(int p) {
    return (p != ShowTextOnImage && p != ShowIconOnImage) || !blob(FolderBackImage).empty();
}
bool Tabs::enabled(int p) {
    switch (p) {
    case TabStyle:
    case GradientTabBackColor:
    case NormalTabBackColor:
    case HoverTabBackColor:
    case SelTabBackColor:
    case PageBackColor:
        return !num(UIStyle);
    case CaptionAlign:
        return !num(VerticalCaption) || num(TabDirection) < 2;
    case VerticalCaption:
        return num(TabDirection) >= 2;
    case UseUserGradientColors:
        return !num(UIStyle) && num(GradientTabBackColor);
    case NormalGradientColor:
    case HoverGradientColor:
    case SelGradientColor:
        return !num(UIStyle) && num(GradientTabBackColor) && num(UseUserGradientColors);
    default:
        return true;
    }
}
} // namespace iext3