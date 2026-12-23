#include "html.hpp"
#include "text_editor.hpp"
namespace iext5 {
abi::bool_t EDK_WINAPI customize(abi::hunit_t handle, int property, abi::bool_t *changed, void *) {
    if (!changed)
        return FALSE;
    *changed = FALSE;
    auto unit = find(window_of(handle));
    if (!unit)
        return FALSE;
    bool html = std::dynamic_pointer_cast<Html>(unit) != nullptr;
    if (html && property != Html::HTML && property != Html::CSS)
        return FALSE;
    if (!html && property != Tip::CSS)
        return FALSE;
    try {
        auto &data = unit->blob(property);
        auto result = edit_text(unit->window, html && property == Html::HTML ? L"超文本" : L"层叠样式表",
                                edk::os::to_wide(bytes_text(data)));
        if (result) {
            auto encoded = edk::os::from_wide(*result);
            auto bytes = reinterpret_cast<const abi::byte_t *>(encoded.c_str());
            data = edk::bytes(bytes, bytes + encoded.size() + 1);
            unit->apply(property);
            *changed = TRUE;
        }
        return TRUE;
    } catch (const std::exception &) {
        return FALSE;
    }
}
} // namespace iext5