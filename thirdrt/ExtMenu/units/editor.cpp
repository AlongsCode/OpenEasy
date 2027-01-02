#include "menu.hpp"
#include "text_editor.hpp"
#include <sstream>
namespace ExtMenu {
abi::bool_t EDK_WINAPI customize(abi::hunit_t handle, int property, abi::bool_t *changed, void *) {
    if (!changed)
        return FALSE;
    *changed = FALSE;
    if (property != Menu::ImageIndices)
        return FALSE;
    auto menu = std::dynamic_pointer_cast<Menu>(find(window_of(handle)));
    if (!menu)
        return FALSE;
    try {
        std::wostringstream current;
        for (auto [id, index] : menu->index_map)
            current << id << L" " << index << L"\r\n";
        auto result = edit_text(menu->window, L"菜单项图片索引（每行填写菜单组件编号和图片索引）", current.str());
        if (!result)
            return TRUE;
        std::wistringstream stream(*result);
        std::wstring row;
        std::vector<std::pair<uint32_t, int>> items;
        while (std::getline(stream, row)) {
            std::wistringstream line(row);
            line >> std::ws;
            if (line.eof())
                continue;
            uint32_t id;
            int index;
            std::wstring trailing;
            if (!(line >> id >> index) || (line >> trailing)) {
                MessageBoxW(editor_detail::resolve_dialog_owner(menu->window), L"每行应包含两个整数。",
                            L"菜单项图片索引", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            items.emplace_back(id, index);
        }
        menu->index_map = std::move(items);
        menu->snapshot(Menu::ImageIndices);
        *changed = TRUE;
        return TRUE;
    } catch (const std::exception &) {
        return FALSE;
    }
}
} // namespace ExtMenu