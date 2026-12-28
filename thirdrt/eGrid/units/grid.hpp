#pragma once

#include "native.hpp"

#include <map>
#include <string>
#include <vector>

namespace egrid {

enum Property {
    LineColor, BkColor, TextColor, LightColor, LineType, IsResizeHeight, IsResizeWidth,
    RowHeight, ColWidth, RowCount, ColCount, HeadRowCount, HeadColCount, IsEdit,
    IsShowDialog, CanSelection, ShowPrintButton, FixedBkColor, PrintPageNo, PrintDate,
    EnterFunction, ProcessClickFixed, SelectRow, SelectBkColor, SizeToWidth, LineWidth,
    SelectColor, ShowZeroInNumCell, ClientBackColor, Border, LightBorderColor, HeaderData,
    PropertyCount
};
enum Event {
    CursorMoved, BeforeEdit, AfterEdit, HeightChanged, WidthChanged, Clicked,
    ComboSelection, AllowEdit, HeaderClick, HeaderDoubleClick,
    ButtonClicked, HScrollChanged, VScrollChanged, ScrolledToBottom,
};

struct HeaderColumn {
    int width{};
    std::wstring title;
};

enum class CellType : std::int32_t {
    Default, Text, Number, Date, List, Check, Picture, Money, EditList,
};

enum class PictureMode : std::int32_t { Normal = 201, Stretch, Tile, Center, Scale };

struct Position {
    int row{-1};
    int col{-1};
    auto operator<=>(const Position &) const = default;
};

struct Range {
    Position first;
    Position last;
    bool contains(Position p) const;
    bool overlaps(Range area) const;
};

struct Merge {
    Position anchor;
    Range area;
};

class ImageState;
inline constexpr UINT default_format = DT_NOPREFIX | DT_VCENTER | DT_SINGLELINE;
inline constexpr int default_margin = 9;

struct Cell {
    std::wstring text;
    edk::bytes image;
    std::shared_ptr<ImageState> drawable;
    std::optional<LOGFONTW> font;
    int foreground{-1};
    int background{-1};
    UINT format{default_format};
    unsigned line{};
    int margin{default_margin};
    bool checked{};
    bool password{};
    unsigned state{};

    bool read_only() const { return (state & 8u) != 0; }
};

struct Column {
    CellType type{};
    std::vector<std::wstring> choices;
    std::wstring money;
    std::wstring date;
    PictureMode picture{PictureMode::Normal};
    int digits{};
};

enum class Arithmetic : std::int32_t { Add = 501, Subtract, Multiply, Divide };

struct Formula {
    int left;
    int right;
    Arithmetic operation;
    int result;
};

struct Sum {
    int col;
    int first;
    int last;
    int result;
};
static_assert(sizeof(Formula) == 16 && sizeof(Sum) == 16);

struct Grid : Unit {
    Grid();
    LPCWSTR window_class() const override;
    DWORD style() override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int property) override;
    Reply message(UINT message, WPARAM wparam, LPARAM lparam) override;

    int rows() const { return static_cast<int>(heights.size()); }
    int cols() const { return static_cast<int>(widths.size()); }
    int fixed_rows() { return std::clamp(num(HeadRowCount), 0, rows()); }
    int fixed_cols() { return std::clamp(num(HeadColCount), 0, cols()); }
    bool valid(Position p) const;
    bool valid(Range area) const;
    bool fixed(Position p);
    bool editable(Position p);
    Cell &cell(Position p) { return cells[p]; }
    const Cell &read_cell(Position p) const;
    Column &column(int col) { return columns[col]; }
    CellType type(Position p);
    LOGFONTW cell_font(Position p) const;
    int color(Position p, bool background);
    Range merge_range(Position p) const;
    void merge(Range area);
    void unmerge(Position p);
    int extent(Position p, bool horizontal);
    bool set_extent(int index, int value, bool horizontal);
    bool change_band(bool horizontal, bool insert, int index, std::wstring label = {});
    void redraw();
    void resize(int rows, int cols);
    void parse_header();
    void apply_header();
    void clear();
    void set_caret(Position p);
    void select(Range area);
    Range selected() const;
    void ensure_visible(Position p);
    void scrollbar();
    void paint(HDC dc, RECT viewport, bool print = false);
    void begin_edit(wchar_t initial = 0);
    void end_edit(bool save);
    void clipboard(int action);
    bool set_data(Position, CellType, const abi::mdata_inf &);
    void get_data(Position, abi::mdata_inf &);
    bool set_type(int col, CellType type);
    void write_text(Position p, std::wstring value);
    void recalculate();
    bool save_file(std::wstring_view);
    bool load_file(std::wstring_view);
    void print(bool preview, abi::munit printer = {});
    RECT cell_rect(Position p, bool printing = false);
    Position hit(POINT where);

    std::vector<int> heights;
    std::vector<int> widths;
    std::vector<bool> auto_widths;
    std::vector<HeaderColumn> header_columns;
    std::vector<Column> columns;
    std::map<Position, Cell> cells;
    std::vector<Merge> merges;
    std::vector<Formula> formulas;
    std::vector<Sum> sums;
    std::vector<std::wstring> choices;
    Position caret;
    Range selection;
    Position first_visible{0, 0};
    Position editing;
    HWND editor{};
    bool updating_scrollbar{};
    bool vscroll_visible{};
    int vscroll_max_origin{};
    bool hscroll_visible{};
    int hscroll_max_origin{};
    bool resizing{};
    bool resize_horizontal{};
    int resize_index{};
    int resize_initial{};
    int resize_start{};
    LOGFONTW default_font{};
    std::optional<LOGFONTW> edit_font;
    COLORREF edit_fg{GetSysColor(COLOR_WINDOWTEXT)};
    COLORREF edit_bg{GetSysColor(COLOR_WINDOW)};
    HBRUSH edit_brush{};
    HFONT edit_hfont{};
    int stripes{};
    int stripe_first{0xffffff};
    int stripe_second{0xffffff};
    std::wstring print_title;
    std::wstring print_font;
    std::array<int, 3> print_params{20, 1, 2};
    std::array<int, 7> margins{};
    std::uint64_t caret_api_seq{};
    std::uint64_t keydown_start_caret_seq{};
    int keydown_depth{};
    ~Grid() override;
};

void install_keydown_tracker(HWND window);
std::wstring window_text(HWND window);
void set_image(Cell &cell, edk::bytes image);
LOGFONTA legacy_font(const LOGFONTW &font);
LOGFONTW unicode_font(const LOGFONTA &font);

} // namespace egrid
