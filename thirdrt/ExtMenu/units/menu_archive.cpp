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
    num(ColorScheme) = 1;
    num(MenuBack) = 0x00F7F8F9;
    num(TextColor) = 0x00000000;
    num(DisabledText) = 0x008D8D8D;
    num(FocusColor) = 0x00C2EEFF;
    num(Gradient1) = 0x00FFEFE3;
    num(Gradient2) = 0x00E4AE88;
    num(BarFocus1) = 0x00CCF4FF;
    num(BarFocus2) = 0x009DD7FF;
    num(FocusBorder) = 0x00800000;
    num(Separator) = 0x00CB8C6A;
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
