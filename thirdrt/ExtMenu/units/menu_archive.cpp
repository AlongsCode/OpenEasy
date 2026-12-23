#include "menu.hpp"
namespace ExtMenu {
namespace {
unsigned count(edk::archive_reader &in) {
    std::uint16_t n{};
    in >> n;
    if (n != 0xffff)
        return n;
    std::uint32_t value{};
    in >> value;
    return value;
}
void write_count(edk::archive_writer &out, unsigned n) {
    if (n < 0xffff)
        out << std::uint16_t(n);
    else
        out << std::uint16_t(0xffff) << std::uint32_t(n);
}
void map_entries(edk::archive_reader *in, edk::archive_writer *out,
                 std::vector<std::pair<uint32_t, int>> &entries) {
    if (in) {
        auto n = count(*in);
        if (n > in->remaining() / 8)
            throw edk::archive_error("Invalid menu icon map");
        entries.resize(n);
        for (auto &[unit, index] : entries)
            *in >> unit >> index;
    } else {
        write_count(*out, unsigned(entries.size()));
        for (auto [unit, index] : entries)
            *out << unit << index;
    }
}
} // namespace
Menu::Menu() : Unit({}) {
    version = 4;
    props.resize(16, 0);
    for (int i : {ImageList, ImageIndices, Font, BarPicture})
        props[i] = edk::bytes{};
    num(MenuBack) = RGB(247, 248, 249);
    num(TextColor) = RGB(0, 0, 0);
    num(DisabledText) = RGB(141, 141, 141);
    num(FocusColor) = RGB(194, 238, 255);
    num(Gradient1) = RGB(255, 239, 227);
    num(Gradient2) = RGB(228, 174, 136);
    num(BarFocus1) = RGB(204, 244, 255);
    num(BarFocus2) = RGB(157, 215, 255);
    num(FocusBorder) = RGB(203, 140, 106);
    num(Separator) = RGB(128, 128, 128);
    num(BarBack) = -16777216;
}
void Menu::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 4);
    fields(in, out, {Gradient1, Gradient2, BarFocus1, BarFocus2, MenuBack, FocusColor});
    map_entries(in, out, index_map);
    fields(in, out, {ImageList, ColorScheme, TextColor, FocusBorder, Separator, DisabledText});
    if (version >= 2)
        fields(in, out, {BarBack});
    if (version >= 3)
        reserved(in, out, 60, blob(Font));
    if (version >= 4) {
        if (in)
            reserved(in, out, in->remaining(), band_records);
        else if (band_records.empty())
            *out << std::uint16_t(0);
        else
            out->write_raw(band_records);
    }
}
void Menu::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
}
void Menu::restore_icons() {
    if (blob(ImageIndices).empty()) {
        index_map.clear();
        return;
    }
    edk::archive_reader in(blob(ImageIndices));
    std::vector<std::pair<uint32_t, int>> items;
    map_entries(&in, nullptr, items);
    index_map = std::move(items);
}
void Menu::snapshot(int p) {
    if (p == ImageIndices) {
        edk::bytes b;
        edk::archive_writer out(b);
        map_entries(nullptr, &out, index_map);
        blob(p) = std::move(b);
    }
}
} // namespace ExtMenu