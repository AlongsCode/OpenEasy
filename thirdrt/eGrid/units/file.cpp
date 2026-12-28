#include "grid.hpp"

#include <filesystem>
#include <fstream>

namespace egrid {
namespace {

constexpr std::uint32_t signature = 0x44524745u; // EGRD
constexpr std::uint32_t file_version = 6;
constexpr int record_types = 7;

struct Header {
    std::uint32_t signature;
    std::uint32_t version;
    std::uint16_t reserved[2];
};
struct FileInfo {
    int rows, columns, fixed_rows, fixed_columns;
    int default_height, default_width;
    int grid_color, cell_background, cell_text, line_color, grid_lines;
    int row_resize, column_resize, edit_mode, show_dialog, select_cells, show_print_button;
    int striped, stripe_rows, stripe_first, stripe_second;
    int column_count, merge_count, data_count, font_count;
    std::array<int, record_types> property_counts;
    int formula_count, sum_count;
    char print_title[256], print_font[32];
    std::array<int, 3> print_params;
    std::array<int, 7> margins;
};
struct ColumnRecord {
    int column, type;
    char money[8], date[12];
    PictureMode picture;
    int digits, choices;
};
struct CellValue {
    Position position;
    int value;
};
struct CellFont {
    Position position;
    LOGFONTA font;
};
static_assert(sizeof(Header) == 12 && sizeof(FileInfo) == 464);
static_assert(sizeof(ColumnRecord) == 40 && sizeof(Merge) == 24);
static_assert(sizeof(Position) == 8 && sizeof(CellValue) == 12 && sizeof(CellFont) == 68);

template<class T>
void write_record(edk::archive_writer &out, const T &value) {
    const auto *address = reinterpret_cast<const abi::byte_t *>(&value);
    out.write_raw(edk::bytes_view(address, sizeof(T)));
}

template<class T>
bool read_record(edk::archive_reader &in, T &value, std::size_t length = sizeof(T)) {
    if (length > in.remaining())
        return false;
    const auto block = in.read_raw(length);
    std::memcpy(&value, block.data(), length);
    return true;
}

template<class T>
void write_records(edk::archive_writer &out, const std::vector<T> &values) {
    if (!values.empty()) {
        auto *address = reinterpret_cast<const abi::byte_t *>(values.data());
        out.write_raw(edk::bytes_view(address, values.size() * sizeof(T)));
    }
}

template<class T>
bool read_records(edk::archive_reader &in, std::vector<T> &values, int count) {
    if (count < 0 || static_cast<std::size_t>(count) > in.remaining() / sizeof(T))
        return false;
    values.resize(count);
    if (!values.empty()) {
        const auto block = in.read_raw(values.size() * sizeof(T));
        std::memcpy(values.data(), block.data(), block.size());
    }
    return true;
}

template<std::size_t N>
void store(char (&field)[N], std::wstring_view value) {
    const auto bytes = edk::os::from_wide(value);
    std::copy_n(bytes.data(), std::min(N, bytes.size()), field);
}

std::wstring decoded(std::string_view bytes) {
    auto length = bytes.find('\0');
    return edk::os::to_wide(bytes.substr(0, length));
}

void read_property(Cell &cell, int index, int value) {
    switch (index) {
    case 0: cell.background = value; break;
    case 1: cell.foreground = value; break;
    case 2: cell.format = static_cast<UINT>(value); break;
    case 3: cell.line = static_cast<unsigned>(value); break;
    case 4: cell.margin = value; break;
    case 5: cell.password = value != 0; break;
    case 6: cell.state = static_cast<unsigned>(value); break;
    }
}

bool is_column_record(const Column &column) { return column.type != CellType::Default; }

} // namespace

bool Grid::save_file(std::wstring_view path) {
    selection = {};
    if (path.empty())
        return false;

    FileInfo info{};
    info.rows = rows();
    info.columns = cols();
    info.fixed_rows = fixed_rows();
    info.fixed_columns = fixed_cols();
    info.default_height = num(RowHeight);
    info.default_width = num(ColWidth);
    info.grid_color = num(LineColor);
    info.cell_background = num(BkColor);
    info.cell_text = num(TextColor);
    info.line_color = num(LightColor);
    info.grid_lines = num(LineType);
    info.row_resize = num(IsResizeHeight);
    info.column_resize = num(IsResizeWidth);
    info.edit_mode = num(IsEdit);
    info.show_dialog = num(IsShowDialog);
    info.select_cells = num(CanSelection);
    info.show_print_button = num(ShowPrintButton);
    info.striped = stripes != 0;
    info.stripe_rows = stripes;
    info.stripe_first = stripe_first;
    info.stripe_second = stripe_second;
    info.column_count = static_cast<int>(std::ranges::count_if(columns, is_column_record));
    info.merge_count = static_cast<int>(merges.size());
    info.formula_count = static_cast<int>(formulas.size());
    info.sum_count = static_cast<int>(sums.size());
    store(info.print_title, print_title);
    store(info.print_font, print_font);
    info.print_params = print_params;
    info.margins = margins;

    std::vector<Position> values;
    std::vector<CellFont> fonts;
    std::array<std::vector<CellValue>, record_types> properties;
    for (const auto &[p, cell] : cells) {
        if (!cell.text.empty() || cell.checked || !cell.image.empty())
            values.push_back(p);
        if (cell.font)
            fonts.push_back({p, legacy_font(*cell.font)});
        const std::array fields{cell.background, cell.foreground, static_cast<int>(cell.format),
                                static_cast<int>(cell.line), cell.margin, static_cast<int>(cell.password),
                                static_cast<int>(cell.state)};
        const std::array defaults{-1, -1, static_cast<int>(default_format), 0, default_margin, 0, 0};
        for (int index = 0; index < record_types; ++index)
            if (fields[index] != defaults[index])
                properties[index].push_back({p, fields[index]});
    }
    info.data_count = static_cast<int>(values.size());
    info.font_count = static_cast<int>(fonts.size());
    for (int index = 0; index < record_types; ++index)
        info.property_counts[index] = static_cast<int>(properties[index].size());

    edk::bytes data;
    edk::archive_writer out(data);
    write_record(out, Header{signature, file_version, {0, 0}});
    write_record(out, info);
    write_records(out, heights);
    write_records(out, widths);
    for (int index = 0; index < cols(); ++index) {
        const auto &column = columns[index];
        if (!is_column_record(column))
            continue;
        ColumnRecord record{index, 100 + static_cast<int>(column.type), {}, {}, column.picture,
                            column.digits, static_cast<int>(column.choices.size())};
        store(record.money, column.money);
        store(record.date, column.date);
        write_record(out, record);
        for (const auto &choice : column.choices) {
            char buffer[100]{};
            store(buffer, choice);
            write_record(out, buffer);
        }
    }
    write_records(out, merges);
    for (const auto p : values) {
        const auto &item = read_cell(p);
        const auto text = edk::os::from_wide(item.text);
        if (text.size() >= INT_MAX || item.image.size() > INT_MAX)
            return false;
        write_record(out, p);
        out << static_cast<int>(text.size() + 1);
        const auto *chars = reinterpret_cast<const abi::byte_t *>(text.c_str());
        out.write_raw(edk::bytes_view(chars, text.size() + 1));
        out << static_cast<int>(item.checked) << static_cast<int>(item.image.size());
        if (!item.image.empty())
            out.write_raw(item.image);
    }
    write_records(out, fonts);
    for (const auto &list : properties)
        write_records(out, list);
    write_records(out, formulas);
    write_records(out, sums);

    std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    return static_cast<bool>(file.write(reinterpret_cast<const char *>(data.data()), data.size()));
}

bool Grid::load_file(std::wstring_view path) {
    if (path.empty())
        return false;
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file)
        return false;
    std::vector<abi::byte_t> data(std::istreambuf_iterator<char>(file), {});
    edk::archive_reader in(edk::bytes_view(data.data(), data.size()));
    Header header{};
    if (!read_record(in, header) || header.signature != signature || header.version == 0 || header.version > file_version)
        return false;
    FileInfo info{};
    // v1 至 v4 的头随属性记录数量递增；v5 增加了打印参数。
    const auto info_size = header.version < 5 ? 120 + header.version * sizeof(int) : sizeof(FileInfo);
    if (!read_record(in, info, info_size) || info.rows < 0 || info.columns < 0 ||
        info.rows > 0xffff || info.columns > 0xffff || info.fixed_rows < 0 || info.fixed_rows > info.rows ||
        info.fixed_columns < 0 || info.fixed_columns > info.columns)
        return false;
    std::vector<int> row_sizes, col_sizes;
    if (!read_records(in, row_sizes, info.rows) || !read_records(in, col_sizes, info.columns))
        return false;
    for (auto &size : row_sizes)
        size = std::clamp(size, 0, 0xfffe);
    for (auto &size : col_sizes)
        size = std::clamp(size, 0, 0xfffe);

    std::vector<Column> disk_columns(info.columns);
    if (info.column_count < 0 || info.column_count > info.columns)
        return false;
    for (int i = 0; i < info.column_count; ++i) {
        ColumnRecord record{};
        if (!read_record(in, record) || record.column < 0 || record.column >= info.columns ||
            record.choices < 0 || static_cast<std::size_t>(record.choices) > in.remaining() / 100)
            return false;
        auto &column = disk_columns[record.column];
        if (record.type >= 101 && record.type <= 108)
            column.type = static_cast<CellType>(record.type - 100);
        column.picture = record.picture;
        column.digits = record.digits;
        column.money = decoded(std::string_view(record.money, sizeof(record.money)));
        column.date = decoded(std::string_view(record.date, sizeof(record.date)));
        for (int j = 0; j < record.choices; ++j) {
            auto raw = in.read_raw(100);
            column.choices.push_back(decoded({reinterpret_cast<const char *>(raw.data()), raw.size()}));
        }
    }

    auto valid_position = [&](Position p) {
        return p.row >= 0 && p.row < info.rows && p.col >= 0 && p.col < info.columns;
    };
    std::vector<Merge> disk_merges;
    if (!read_records(in, disk_merges, info.merge_count))
        return false;
    std::erase_if(disk_merges, [&](const Merge &merge) {
        return !valid_position(merge.anchor) || !valid_position(merge.area.first) ||
               !valid_position(merge.area.last) || !merge.area.contains(merge.anchor);
    });
    std::map<Position, Cell> disk_cells;
    if (info.data_count < 0 || static_cast<std::size_t>(info.data_count) > in.remaining() / 16)
        return false;
    for (int i = 0; i < info.data_count; ++i) {
        Position p{};
        int text_size = 256;
        if (!read_record(in, p) || (header.version >= 6 && !read_record(in, text_size)) || text_size < 0 ||
            static_cast<std::size_t>(text_size) > in.remaining())
            return false;
        const auto text = in.read_raw(text_size);
        int check{}, image_size{};
        if (!read_record(in, check) || !read_record(in, image_size) || image_size < 0 ||
            static_cast<std::size_t>(image_size) > in.remaining())
            return false;
        const auto image = in.read_raw(image_size);
        if (valid_position(p)) {
            auto &cell = disk_cells[p];
            if (!text.empty())
                cell.text = decoded({reinterpret_cast<const char *>(text.data()), text.size()});
            cell.checked = check != 0;
            if (!image.empty())
                set_image(cell, edk::bytes(image.data(), image.data() + image.size()));
        }
    }
    std::vector<CellFont> fonts;
    if (!read_records(in, fonts, info.font_count))
        return false;
    for (const auto &entry : fonts)
        if (valid_position(entry.position))
            disk_cells[entry.position].font = unicode_font(entry.font);

    for (int i = 0; i < (header.version == 1 ? 6 : record_types); ++i) {
        std::vector<CellValue> list;
        if (!read_records(in, list, info.property_counts[i]))
            return false;
        for (const auto &entry : list)
            if (valid_position(entry.position))
                read_property(disk_cells[entry.position], i, entry.value);
    }
    std::vector<Formula> disk_formulas;
    std::vector<Sum> disk_sums;
    if ((header.version >= 3 && !read_records(in, disk_formulas, info.formula_count)) ||
        (header.version >= 4 && !read_records(in, disk_sums, info.sum_count)))
        return false;
    std::erase_if(disk_formulas, [&](const Formula &rule) {
        const auto within = [&](int col) { return col >= 0 && col < info.columns; };
        return !within(rule.left) || !within(rule.right) || !within(rule.result);
    });

    end_edit(false);
    heights = std::move(row_sizes);
    widths = std::move(col_sizes);
    auto_widths.assign(widths.size(), false);
    columns = std::move(disk_columns);
    merges = std::move(disk_merges);
    cells = std::move(disk_cells);
    formulas = std::move(disk_formulas);
    sums = std::move(disk_sums);
    caret = {};
    selection = {};
    num(RowCount) = info.rows;
    num(ColCount) = info.columns;
    num(HeadRowCount) = info.fixed_rows;
    num(HeadColCount) = info.fixed_columns;
    num(RowHeight) = info.default_height;
    num(ColWidth) = info.default_width;
    num(LineColor) = info.grid_color;
    num(BkColor) = info.cell_background;
    num(TextColor) = info.cell_text;
    num(LightColor) = info.line_color;
    num(LineType) = info.grid_lines;
    num(IsResizeHeight) = info.row_resize;
    num(IsResizeWidth) = info.column_resize;
    num(IsEdit) = info.edit_mode;
    num(IsShowDialog) = info.show_dialog;
    num(CanSelection) = info.select_cells;
    num(ShowPrintButton) = info.show_print_button;
    stripes = info.striped ? info.stripe_rows : 0;
    stripe_first = info.stripe_first;
    stripe_second = info.stripe_second;
    if (header.version >= 5) {
        print_title = decoded(std::string_view(info.print_title, sizeof(info.print_title)));
        print_font = decoded(std::string_view(info.print_font, sizeof(info.print_font)));
        print_params = info.print_params;
        margins = info.margins;
    }
    scrollbar();
    redraw();
    return true;
}

} // namespace egrid
