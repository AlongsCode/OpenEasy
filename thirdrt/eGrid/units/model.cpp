#include "grid.hpp"
#include "image_state.hpp"

#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <format>
#include <numeric>

namespace egrid {
namespace {
constexpr std::array saved_order{
    LineColor, BkColor, TextColor, LightColor, LineType, IsResizeHeight, IsResizeWidth,
    RowHeight, ColWidth, RowCount, ColCount, IsEdit, HeadRowCount, HeadColCount,
    IsShowDialog, CanSelection, ShowPrintButton, FixedBkColor, PrintPageNo, PrintDate,
    EnterFunction, ProcessClickFixed, SelectRow, SelectBkColor, SizeToWidth, LineWidth,
    SelectColor, ShowZeroInNumCell, ClientBackColor, Border,
};
constexpr std::array saved_counts{14, 14, 15, 16, 17, 18, 20, 21, 24, 25, 26, 27, 28};
constexpr unsigned latest_archive = 12;
constexpr std::uint32_t extension_flag = 0x80000000u;

std::wstring number_text(double value, const Column &column, bool show_zero) {
    if (value == 0 && !show_zero)
        return {};
    return std::format(L"{:.{}f}", value, std::clamp(column.digits, 0, 9));
}

double numeric_value(std::wstring_view value) {
    return value.empty() ? 0.0 : wcstod(value.data(), nullptr);
}
}

Grid::Grid() : Unit({
    0xc0c0c0, 0xffffff, 0, 0, 3, 1, 1, 24, 60, 5, 5, 1, 1, 1, 1,
    0, 1, static_cast<int>(0xff000000u), 0, 0, 0, 1, 0, static_cast<int>(GetSysColor(COLOR_HIGHLIGHT)),
    1, 0, 0, 1, 0xffffff, 1, 0, edk::bytes{},
}) {
    version = latest_archive;
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(default_font), &default_font);
}
Grid::~Grid() {
    if (edit_hfont)
        DeleteObject(edit_hfont);
    if (edit_brush)
        DeleteObject(edit_brush);
}

void Grid::parse_header() {
    header_columns.clear();
    header_rows.clear();
    const auto &raw = blob(HeaderData);
    if (raw.size() < 8)
        return;
    edk::archive_reader in(raw);
    int header_version{};
    int count{};
    in >> header_version >> count;
    if (header_version != 1 || count < 0 || count > 0xffff)
        return;
    auto read_text = [](edk::archive_reader &reader, int size) {
        std::wstring text;
        if (size <= 0)
            return text;
        const auto bytes = reader.read_raw(static_cast<std::size_t>(size));
        if (size >= 2 && (size % 2) == 0) {
            text.resize(static_cast<std::size_t>(size) / 2);
            std::memcpy(text.data(), bytes.data(), static_cast<std::size_t>(size));
        } else {
            text = edk::os::to_wide(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
        }
        while (!text.empty() && text.back() == L'\0')
            text.pop_back();
        return text;
    };
    std::vector<HeaderColumn> parsed;
    parsed.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        if (in.remaining() < 5 * sizeof(int))
            return;
        int f0{}, f1{}, width{}, f3{}, text_bytes{};
        in >> f0 >> f1 >> width >> f3 >> text_bytes;
        if (text_bytes < 0 || static_cast<std::size_t>(text_bytes) > in.remaining())
            return;
        parsed.push_back({width, read_text(in, text_bytes), f0, f1, f3});
    }
    header_columns = std::move(parsed);
    // 行标题段为本实现扩展，原版存档无此段，读取时缺失即忽略。
    std::vector<std::wstring> titles;
    if (in.remaining() >= 2 * sizeof(int)) {
        int section{}, row_count{};
        in >> section >> row_count;
        if (section == 2 && row_count >= 0 && row_count <= 0xffff) {
            titles.reserve(static_cast<std::size_t>(row_count));
            for (int i = 0; i < row_count; ++i) {
                if (in.remaining() < sizeof(int))
                    break;
                int text_bytes{};
                in >> text_bytes;
                if (text_bytes < 0 || static_cast<std::size_t>(text_bytes) > in.remaining())
                    break;
                titles.push_back(read_text(in, text_bytes));
            }
        }
    }
    header_rows = std::move(titles);
}

void Grid::apply_header() {
    const int limit = std::min(cols(), static_cast<int>(header_columns.size()));
    if (limit > 0) {
        auto_widths.assign(cols(), false);
        for (int col = 0; col < limit; ++col) {
            const auto &hc = header_columns[col];
            if (rows() > 0)
                cell({0, col}).text = hc.title;
            if (hc.width < 0)
                auto_widths[col] = true;
            else
                widths[col] = std::min(hc.width, 0xffff);
        }
    }
    const int rows_limit = std::min(rows(), static_cast<int>(header_rows.size()));
    if (cols() > 0) {
        for (int row = 0; row < rows_limit; ++row) {
            if (row == 0 && header_rows[row].empty())
                continue;
            cell({row, 0}).text = header_rows[row];
        }
    }
}

void Grid::write_header() {
    std::vector<HeaderColumn> columns(static_cast<std::size_t>(cols()));
    for (int col = 0; col < cols(); ++col) {
        auto &target = columns[static_cast<std::size_t>(col)];
        if (col < static_cast<int>(header_columns.size()))
            target = header_columns[static_cast<std::size_t>(col)];
        else
            target.title = read_cell({0, col}).text;
        if (col < static_cast<int>(auto_widths.size()) && auto_widths[static_cast<std::size_t>(col)])
            target.width = -1;
        else if (col < static_cast<int>(widths.size()))
            target.width = widths[static_cast<std::size_t>(col)];
    }
    std::vector<std::wstring> titles = header_rows;
    titles.resize(static_cast<std::size_t>(rows()));
    const bool has_titles = std::ranges::any_of(titles, [](const std::wstring &text) { return !text.empty(); });

    edk::bytes data;
    edk::archive_writer out(data);
    out << 1 << cols();
    for (const auto &column : columns) {
        out << column.reserved0 << column.reserved1 << column.width << column.reserved2
            << static_cast<int>(column.title.size() * sizeof(wchar_t));
        if (!column.title.empty())
            out.write_raw(edk::bytes_view(reinterpret_cast<const abi::byte_t *>(column.title.data()),
                                          column.title.size() * sizeof(wchar_t)));
    }
    if (has_titles) {
        out << 2 << static_cast<int>(titles.size());
        for (const auto &title : titles) {
            out << static_cast<int>(title.size() * sizeof(wchar_t));
            if (!title.empty())
                out.write_raw(edk::bytes_view(reinterpret_cast<const abi::byte_t *>(title.data()),
                                              title.size() * sizeof(wchar_t)));
        }
    }
    blob(HeaderData) = std::move(data);
}

void Grid::archive(edk::archive_reader *reader, edk::archive_writer *writer) {
    if (reader) {
        *reader >> version;
        if (version > latest_archive)
            throw edk::archive_error("高级表格的属性版本无效");
        for (const auto property : std::span(saved_order).first(saved_counts[version]))
            *reader >> num(property);
        num(LightBorderColor) = num(LightColor);
        blob(HeaderData).clear();
        header_columns.clear();
        if (version == latest_archive && num(SelectBkColor) < 0) {
            num(SelectBkColor) &= 0xffffff;
            if (reader->remaining() >= sizeof(int)) {
                int revision{};
                *reader >> revision;
                if (revision >= 0 && reader->remaining() >= 2 * sizeof(int)) {
                    *reader >> num(ClientBackColor) >> num(Border);
                    if (revision >= 2 && reader->remaining() >= sizeof(int))
                        *reader >> num(LightBorderColor);
                    if (revision >= 3 && reader->remaining() >= sizeof(int)) {
                        int header_size{};
                        *reader >> header_size;
                        if (header_size > 0 && static_cast<std::size_t>(header_size) <= reader->remaining()) {
                            const auto raw = reader->read_raw(static_cast<std::size_t>(header_size));
                            blob(HeaderData).assign(raw.data(), raw.size());
                            parse_header();
                        }
                    }
                }
            }
        }
        return;
    }

    // 与原版保存行为一致，写最新 12 版及客户区颜色、边框、点燃边框色、表头扩展。
    *writer << latest_archive;
    for (const auto property : std::span(saved_order).first(saved_counts[latest_archive])) {
        int value = num(property);
        if (property == SelectBkColor)
            value = static_cast<int>(static_cast<unsigned>(value) | extension_flag);
        *writer << value;
    }
    const auto &header_blob = blob(HeaderData);
    if (!header_blob.empty()) {
        *writer << 3 << num(ClientBackColor) << num(Border) << num(LightBorderColor)
                << static_cast<int>(header_blob.size());
        writer->write_raw(header_blob);
    } else if (num(LightBorderColor) != num(LightColor)) {
        *writer << 2 << num(ClientBackColor) << num(Border) << num(LightBorderColor);
    } else {
        *writer << 1 << num(ClientBackColor) << num(Border);
    }
}

LPCWSTR Grid::window_class() const { return L"STATIC"; }
DWORD Grid::style() { return WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP | SS_NOTIFY; }
void Grid::apply(int property) {
    if (property == -1 || property == Border)
        set_border(window, num(Border));
    if (property == -1 || property == RowCount || property == ColCount)
        resize(num(RowCount), num(ColCount));
    if (property == -1)
        apply_header();
    if (property == HeaderData) {
        parse_header();
        apply_header();
    }
    if (property == RowHeight)
        std::ranges::fill(heights, std::max(0, num(RowHeight)));
    if (property == ColWidth) {
        std::ranges::fill(widths, std::max(0, num(ColWidth)));
        std::ranges::fill(auto_widths, false);
    }
    if (property == SelectRow && num(SelectRow))
        num(CanSelection) = 1;
    if (property >= 0)
        version = latest_archive;
    scrollbar();
    redraw();
}

bool Range::contains(Position p) const {
    return p.row >= first.row && p.row <= last.row && p.col >= first.col && p.col <= last.col;
}
bool Range::overlaps(Range other) const {
    return first.row <= other.last.row && last.row >= other.first.row &&
           first.col <= other.last.col && last.col >= other.first.col;
}
bool Grid::valid(Position p) const { return p.row >= 0 && p.row < rows() && p.col >= 0 && p.col < cols(); }
bool Grid::valid(Range area) const {
    return valid(area.first) && valid(area.last) && area.first.row <= area.last.row && area.first.col <= area.last.col;
}
bool Grid::fixed(Position p) { return p.row < fixed_rows() || p.col < fixed_cols(); }
bool Grid::editable(Position p) {
    const auto kind = valid(p) ? type(p) : CellType::Default;
    return valid(p) && num(IsEdit) && !fixed(p) && !read_cell(p).read_only() &&
           kind != CellType::Picture && kind != CellType::Control;
}
const Cell &Grid::read_cell(Position p) const {
    static const Cell empty{};
    if (const auto entry = cells.find(p); entry != cells.end())
        return entry->second;
    return empty;
}

CellType Grid::type(Position p) {
    return valid(p) && !fixed(p) ? columns[p.col].type : CellType::Default;
}
LOGFONTW Grid::cell_font(Position p) const { return read_cell(p).font.value_or(default_font); }
int Grid::color(Position p, bool background) {
    const auto &value = read_cell(p);
    auto color = background ? value.background : value.foreground;
    if (color >= 0)
        return color;
    return num(background ? BkColor : TextColor);
}
Range Grid::merge_range(Position p) const {
    for (const auto &entry : merges) {
        if (entry.area.contains(p))
            return entry.area;
    }
    return {p, p};
}
void Grid::merge(Range area) {
    if (!valid(area) || area.first == area.last)
        return;
    std::erase_if(merges, [area](const Merge &merge) { return merge.area.overlaps(area); });
    merges.push_back({area.first, area});
    redraw();
}
void Grid::unmerge(Position p) {
    std::erase_if(merges, [p](const Merge &merge) { return merge.area.contains(p); });
    redraw();
}
int Grid::extent(Position p, bool horizontal) {
    if (!valid(p))
        return -1;
    auto [first, last] = merge_range(p);
    const auto &axis = horizontal ? widths : heights;
    int begin = horizontal ? first.col : first.row;
    int end = horizontal ? last.col : last.row;
    return std::accumulate(axis.begin() + begin, axis.begin() + end + 1, 0);
}
bool Grid::set_extent(int index, int value, bool horizontal) {
    auto &axis = horizontal ? widths : heights;
    if (index < 0 || index >= static_cast<int>(axis.size()) || value < 0)
        return false;
    if (horizontal && index < static_cast<int>(auto_widths.size()))
        auto_widths[index] = false;
    axis[index] = std::min(value, 0xffff);
    scrollbar();
    redraw();
    return true;
}
void Grid::resize(int new_rows, int new_cols) {
    heights.resize(std::clamp(new_rows, 0, 0xffff), std::max(0, num(RowHeight)));
    widths.resize(std::clamp(new_cols, 0, 0xffff), std::max(0, num(ColWidth)));
    auto_widths.resize(cols(), false);
    columns.resize(cols());
    header_rows.resize(static_cast<std::size_t>(rows()));
    num(RowCount) = rows();
    num(ColCount) = cols();
    std::erase_if(cells, [&](const auto &item) { return !valid(item.first); });
    std::erase_if(merges, [&](const auto &item) { return !valid(item.area); });
    if (!valid(caret))
        caret = {};
    if (!valid(selection))
        selection = {};
}
bool Grid::change_band(bool horizontal, bool insert, int index, std::wstring label) {
    auto &axis = horizontal ? widths : heights;
    const int count = static_cast<int>(axis.size());
    const int fixed_count = horizontal ? fixed_cols() : fixed_rows();
    if (insert && (index < fixed_count || index >= count))
        index = count;
    if (!insert && (index < 0 || index >= count))
        return false;
    if (!insert && index < fixed_count)
        --num(horizontal ? HeadColCount : HeadRowCount);
    auto move_index = [=](int &old) {
        if (!insert && old == index)
            return false;
        if (old >= index)
            old += insert ? 1 : -1;
        return true;
    };
    auto shift = [&](Position &p) { return move_index(horizontal ? p.col : p.row); };
    end_edit(false);
    std::map<Position, Cell> next;
    for (auto &[key, value] : cells) {
        auto p = key;
        if (shift(p))
            next.emplace(p, std::move(value));
    }
    cells.swap(next);
    std::erase_if(merges, [&](Merge &m) {
        const bool anchor = shift(m.anchor);
        const bool first = shift(m.area.first);
        const bool last = shift(m.area.last);
        return !anchor || !first || !last;
    });
    if (horizontal)
        std::erase_if(formulas, [&](Formula &f) {
            const bool left = move_index(f.left), right = move_index(f.right), result = move_index(f.result);
            return !(left && right && result);
        });
    std::erase_if(sums, [&](Sum &s) {
        if (horizontal)
            return !move_index(s.col);
        const bool first = move_index(s.first), last = move_index(s.last), result = move_index(s.result);
        return !(first && last && result);
    });
    if (insert) {
        axis.insert(axis.begin() + index, std::max(0, num(horizontal ? ColWidth : RowHeight)));
        if (horizontal) {
            if (static_cast<int>(auto_widths.size()) < count)
                auto_widths.resize(count, false);
            auto_widths.insert(auto_widths.begin() + index, false);
            columns.insert(columns.begin() + index, Column{});
        }
        const Position p = horizontal ? Position{0, index} : Position{index, 0};
        if (valid(p) && !label.empty())
            cell(p).text = label;
    } else {
        axis.erase(axis.begin() + index);
        if (horizontal) {
            if (index < static_cast<int>(auto_widths.size()))
                auto_widths.erase(auto_widths.begin() + index);
            columns.erase(columns.begin() + index);
        }
    }
    // 表头标题与行标题随行列同步，避免设计期表头与数据错位。
    if (horizontal) {
        if (static_cast<int>(header_columns.size()) == count) {
            if (insert)
                header_columns.insert(header_columns.begin() + index,
                                      HeaderColumn{index < cols() ? widths[index] : 0, label, 0, 0, 0});
            else
                header_columns.erase(header_columns.begin() + index);
        }
    } else if (static_cast<int>(header_rows.size()) == count) {
        if (insert)
            header_rows.insert(header_rows.begin() + index, label);
        else
            header_rows.erase(header_rows.begin() + index);
    }
    num(RowCount) = rows();
    num(ColCount) = cols();
    selection = {};
    if (!valid(caret))
        caret = {};
    scrollbar();
    redraw();
    return true;
}
void Grid::clear(bool keep_header) {
    end_edit(false);
    stop_flash();
    hot_control = {-1, -1};
    hot_control_index = -1;
    pressed_control = {-1, -1};
    pressed_control_index = -1;
    if (keep_header) {
        std::erase_if(cells, [this](const auto &item) { return !fixed(item.first); });
    } else {
        cells.clear();
    }
    merges.clear();
    formulas.clear();
    sums.clear();
    columns.assign(cols(), Column{});
    selection = {};
    redraw();
}
Range Grid::selected() const {
    if (std::get<int>(props[CanSelection]))
        return selection;
    return {caret, caret};
}
void Grid::select(Range area) {
    if (!valid(area) || !num(CanSelection))
        return;
    selection = area;
    redraw();
}
void Grid::set_caret(Position p) {
    selection = {};
    if (!valid(p)) {
        caret = {};
        redraw();
        return;
    }
    p = merge_range(p).first;
    const auto previous = std::exchange(caret, p);
    if (num(SelectRow))
        selection = {{p.row, 0}, {p.row, cols() - 1}};
    ensure_visible(p);
    redraw();
    if (previous != p)
        fire(CursorMoved);
}

bool Grid::set_type(int col, CellType value) {
    if (col < 0 || col >= cols())
        return false;
    if (editor && editing.col == col)
        end_edit(false);
    auto &column = columns[col];
    if (column.type != value) {
        column = Column{};
        column.type = value;
    }
    if (value == CellType::List || value == CellType::EditList)
        column.choices = choices;
    redraw();
    return true;
}
void Grid::write_text(Position p, std::wstring value) {
    if (!valid(p))
        return;
    switch (type(p)) {
    case CellType::Number:
    case CellType::Money:
        if (!value.empty())
            value = number_text(numeric_value(value), columns[p.col], num(ShowZeroInNumCell));
        break;
    default:
        break;
    }
    cell(p).text = std::move(value);
    recalculate();
    redraw();
}
void set_image(Cell &cell, edk::bytes image) {
    cell.image = std::move(image);
    cell.drawable = cell.image.empty() ? nullptr : std::make_shared<ImageState>(cell.image);
}
bool Grid::set_data(Position p, CellType destination, const abi::mdata_inf &source, abi::data_type_t receiver_type) {
    if (!valid(p))
        return false;
    auto target = type(p);
    if (destination == CellType::Control && source.m_dtDataType != abi::sdt_null) {
        // 「置数据」以组件型赋值时先校验并解析成功，再替换单元格内的组件；「置组件」则追加。
        return set_control(p, source, receiver_type, true);
    }
    if (destination == CellType::Check && target == CellType::Check && source.m_dtDataType == abi::sdt_bool) {
        cell(p).checked = !!source.m_bool;
        redraw();
        return true;
    }
    if ((target == CellType::WideText || destination == CellType::WideText) && source.m_dtDataType == abi::sdt_bin) {
        const auto payload = edk::bin_to_span(source.m_pBin);
        std::wstring text(payload.size() / sizeof(wchar_t), L'\0');
        if (!text.empty())
            std::memcpy(text.data(), payload.data(), text.size() * sizeof(wchar_t));
        while (!text.empty() && text.back() == L'\0')
            text.pop_back();
        write_text(p, std::move(text));
        return true;
    }
    if (destination == CellType::Date && target == CellType::Date && source.m_dtDataType == abi::sdt_date_time) {
        auto pattern = columns[p.col].date;
        write_text(p, format_time(pattern.empty() ? L"%Y-%m-%d" : pattern, ole_date(source.m_date)));
        return true;
    }
    if (destination == CellType::Picture && target == CellType::Picture) {
        edk::bytes image;
        if (source.m_dtDataType == abi::sdt_bin) {
            auto payload = edk::bin_to_span(source.m_pBin);
            if (!payload.empty())
                image = edk::bytes(payload.data(), payload.data() + payload.size());
        } else if (source.m_dtDataType == abi::sdt_text && source.m_pText) {
            std::ifstream in(std::filesystem::path(edk::os::to_wide(source.m_pText)), std::ios::binary);
            if (!in)
                return false;
            std::vector<std::uint8_t> data(std::istreambuf_iterator<char>(in), {});
            if (!data.empty())
                image = edk::bytes(data.data(), data.data() + data.size());
        } else
            return false;
        if (image.empty())
            return false;
        auto drawable = std::make_shared<ImageState>(image);
        if (!drawable->valid())
            return false;
        auto &cell = this->cell(p);
        cell.image = std::move(image);
        cell.drawable = std::move(drawable);
        redraw();
        return true;
    }
    const bool text_like =
        destination == CellType::Text || destination == CellType::Number ||
        destination == CellType::Date || destination == CellType::List ||
        destination == CellType::Money || destination == CellType::EditList ||
        destination == CellType::WideText;
    if (!text_like || target == CellType::Picture || target == CellType::Check)
        return false;
    std::wstring text;
    switch (source.m_dtDataType) {
    case abi::sdt_text: {
        text = edk::os::to_wide(source.m_pText ? source.m_pText : "");
        if ((target == CellType::Number || destination == CellType::Number) &&
            text.find_first_not_of(L" \t") != text.npos) {
            const wchar_t *begin = text.c_str() + text.find_first_not_of(L" \t");
            wchar_t *end = nullptr;
            wcstod(begin, &end);
            if (end == begin)
                return false;
        }
        break;
    }
    case abi::sdt_byte: text = std::to_wstring(source.m_byte); break;
    case abi::sdt_short: text = std::to_wstring(source.m_short); break;
    case abi::sdt_int: text = std::to_wstring(source.m_int); break;
    case abi::sdt_int64: text = std::to_wstring(source.m_int64); break;
    case abi::sdt_float: text = std::format(L"{:.6g}", source.m_float); break;
    case abi::sdt_double: text = std::format(L"{:.13g}", source.m_double); break;
    default: return false;
    }
    write_text(p, std::move(text));
    return true;
}
void Grid::get_data(Position p, abi::mdata_inf &result) {
    const auto &cell = read_cell(p);
    if (!valid(p)) {
        result.m_dtDataType = p.col >= 0 && p.col < cols() && column(p.col).type == CellType::Picture ? abi::sdt_bin : abi::sdt_bool;
        result.m_int64 = 0;
    } else if (type(p) == CellType::Check) {
        result.m_dtDataType = abi::sdt_bool;
        result.m_bool = cell.checked;
    } else if (type(p) == CellType::Picture) {
        result.m_dtDataType = abi::sdt_bin;
        result.m_pBin = edk::host::clone_bin(cell.image);
    } else {
        result.m_dtDataType = abi::sdt_text;
        result.m_pText = edk::host::clone_text(edk::os::from_wide(cell.text));
    }
}
void Grid::recalculate() {
    auto store = [&](Position result, double numeric) {
        if (valid(result))
            cell(result).text = number_text(numeric, columns[result.col], num(ShowZeroInNumCell));
    };
    for (const auto &rule : formulas) {
        for (int row = fixed_rows(); row < rows(); ++row) {
            const auto lhs = numeric_value(read_cell({row, rule.left}).text);
            const auto rhs = numeric_value(read_cell({row, rule.right}).text);
            switch (rule.operation) {
            case Arithmetic::Add: store({row, rule.result}, lhs + rhs); break;
            case Arithmetic::Subtract: store({row, rule.result}, lhs - rhs); break;
            case Arithmetic::Multiply: store({row, rule.result}, lhs * rhs); break;
            case Arithmetic::Divide: store({row, rule.result}, rhs == 0 ? 0 : lhs / rhs); break;
            }
        }
    }
    for (const auto &rule : sums) {
        double total{};
        for (int row = std::max(rule.first, 0); row <= rule.last && row < rows(); ++row)
            total += numeric_value(read_cell({row, rule.col}).text);
        store({rule.result, rule.col}, total);
    }
}

std::wstring format_time(std::wstring_view pattern, const SYSTEMTIME &value) {
    if (value.wYear < 1601 || value.wYear > 9999 || value.wMonth < 1 || value.wMonth > 12 ||
        value.wDay < 1 || value.wDay > 31 || value.wHour > 23 || value.wMinute > 59 || value.wSecond > 59)
        return {};
    static constexpr const wchar_t *kFullMonths[12] = {
        L"January", L"February", L"March", L"April", L"May", L"June",
        L"July", L"August", L"September", L"October", L"November", L"December",
    };
    static constexpr const wchar_t *kShortMonths[12] = {
        L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
        L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec",
    };
    const std::wstring_view fmt = pattern.empty() ? std::wstring_view(L"%Y-%m-%d") : pattern;
    std::wstring out;
    out.reserve(fmt.size() + 16);
    for (std::size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != L'%' || i + 1 >= fmt.size()) {
            out.push_back(fmt[i]);
            continue;
        }
        switch (fmt[++i]) {
        case L'%': out.push_back(L'%'); break;
        case L'Y': out += std::format(L"{:04}", value.wYear); break;
        case L'y': out += std::format(L"{:02}", value.wYear % 100); break;
        case L'm': out += std::format(L"{:02}", value.wMonth); break;
        case L'd': out += std::format(L"{:02}", value.wDay); break;
        case L'H': out += std::format(L"{:02}", value.wHour); break;
        case L'M': out += std::format(L"{:02}", value.wMinute); break;
        case L'S': out += std::format(L"{:02}", value.wSecond); break;
        case L'B': out += kFullMonths[value.wMonth - 1]; break;
        case L'b': out += kShortMonths[value.wMonth - 1]; break;
        default:
            out.push_back(L'%');
            out.push_back(fmt[i]);
            break;
        }
    }
    return out;
}

SYSTEMTIME ole_date(double value) {
    // OLE 自动化日期以 1899-12-30 为零点；负日期的小数部分仍表示当天正向时间，先折算为 1601-01-01 起的 FILETIME。
    SYSTEMTIME result{};
    if (!std::isfinite(value) || value < -657434.0 || value > 2958465.0)
        return result;
    const double whole = std::trunc(value);
    const double frac = std::abs(value - whole);
    const double shifted = whole + frac + 109205.0;
    if (shifted < 0.0)
        return result;
    ULARGE_INTEGER stamp{};
    stamp.QuadPart = static_cast<ULONGLONG>(std::llround(shifted * 864000000000.0));
    const FILETIME file{stamp.LowPart, stamp.HighPart};
    if (!FileTimeToSystemTime(&file, &result))
        return SYSTEMTIME{};
    return result;
}

LOGFONTA legacy_font(const LOGFONTW &font) {
    LOGFONTA out{};
    static_assert(offsetof(LOGFONTA, lfFaceName) == offsetof(LOGFONTW, lfFaceName));
    std::memcpy(&out, &font, offsetof(LOGFONTA, lfFaceName));
    auto face = edk::os::from_wide(font.lfFaceName);
    std::copy_n(face.begin(), std::min(face.size(), static_cast<std::size_t>(LF_FACESIZE - 1)), out.lfFaceName);
    return out;
}
LOGFONTW unicode_font(const LOGFONTA &font) {
    LOGFONTW out{};
    std::memcpy(&out, &font, offsetof(LOGFONTA, lfFaceName));
    auto face = edk::os::to_wide(std::string_view(font.lfFaceName, strnlen(font.lfFaceName, LF_FACESIZE)));
    std::copy_n(face.begin(), std::min(face.size(), static_cast<std::size_t>(LF_FACESIZE - 1)), out.lfFaceName);
    return out;
}

} // namespace egrid
