#include "bars.hpp"
#include "../components.hpp"

namespace iext::units {
Status::Status() : Unit({int(CLR_DEFAULT), 0, 0, edk::bytes{}, edk::bytes{}, edk::bytes{}}) {}
Status::~Status() {
    for (auto icon : icons)
        if (icon) DestroyIcon(icon);
    if (images) ImageList_Destroy(images);
}
DWORD Status::style() {
    return SBARS_TOOLTIPS | (num(Grip) ? SBARS_SIZEGRIP : 0) |
           (num(Position) == 2   ? CCS_NOPARENTALIGN | CCS_NORESIZE
            : num(Position) == 1 ? CCS_TOP
                                 : CCS_BOTTOM);
}
void Status::archive(edk::archive_reader* in, edk::archive_writer* out) {
    version_one(in, out);
    fields(in, out, {Background, Position, Grip, Font, Images, Parts});
}
void Status::snapshot(int p) {
    if (p < 0 || p == Parts) blob(Parts) = write_entries(parts);
}
void Status::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    parts = read_entries<Part>(blob(Parts));
    for (auto& part : parts) {
        convert_string(part.text, fn, arg);
        convert_string(part.tip, fn, arg);
    }
    snapshot(Parts);
}
RECT Status::rect(int i) const {
    RECT r{};
    if (valid(i)) SendMessageW(window, SB_GETRECT, i, reinterpret_cast<LPARAM>(&r));
    return r;
}
void Status::render() {
    std::vector<int> edges;
    int edge = 0;
    for (const auto& part : parts) {
        if (part.width >= 0) edge += std::min(part.width, INT_MAX - edge);
        edges.push_back(part.width < 0 ? -1 : edge);
    }
    SendMessageW(window, SB_SIMPLE, parts.empty(), 0);
    if (!edges.empty()) SendMessageW(window, SB_SETPARTS, edges.size(), reinterpret_cast<LPARAM>(edges.data()));
    for (auto icon : icons)
        if (icon) DestroyIcon(icon);
    icons.clear();
    for (int i = 0; i < static_cast<int>(parts.size()); ++i) {
        const auto& part = parts[i];
        SendMessageW(window, SB_SETTEXTW, i | part.style,
                     reinterpret_cast<LPARAM>(edk::os::to_wide(part.text).c_str()));
        SendMessageW(window, SB_SETTIPTEXTW, i, reinterpret_cast<LPARAM>(edk::os::to_wide(part.tip).c_str()));
        auto icon = images && part.image >= 0 ? ImageList_GetIcon(images, part.image, ILD_TRANSPARENT) : nullptr;
        icons.push_back(icon);
        SendMessageW(window, SB_SETICON, i, reinterpret_cast<LPARAM>(icon));
    }
}
void Status::apply(int p) {
    if (p < 0 || p == Font) set_font(Font);
    if (p < 0 || p == Background) SendMessageW(window, SB_SETBKCOLOR, 0, num(Background));
    if (p < 0 || p == Images) {
        auto replacement = load_images(blob(Images));
        if (auto old = std::exchange(images, replacement)) ImageList_Destroy(old);
    }
    if (p < 0 || p == Parts) parts = read_entries<Part>(blob(Parts));
    if (p < 0 || p == Images || p == Parts) render();
    if (p == Position || p == Grip) restyle(CCS_TOP | CCS_BOTTOM | CCS_NOPARENTALIGN | CCS_NORESIZE | SBARS_SIZEGRIP);
    if (num(Position) != 2) SendMessageW(window, WM_SIZE, 0, 0);
}
Reply Status::parent(UINT msg, WPARAM, LPARAM) {
    if (msg == WM_SIZE && num(Position) != 2) SendMessageW(window, WM_SIZE, 0, 0);
    return {};
}
} // namespace iext::units

abi::hunit_t EDK_WINAPI support_components::StatusBar::iext_StatusBar_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x, int y,
    int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    using namespace iext::units;
    return create(make<Status>, data, size, style, static_cast<HWND>(parent), id, x, y, width, height, form, unit,
                  design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_StatusBar(abi::InterfaceId id) {
    using namespace iext::units;
    return interface_for(id, &support_components::StatusBar::iext_StatusBar_CreateUnit,
                         reinterpret_cast<abi::pfn_interface_t>(&convert_for<Status>));
}
