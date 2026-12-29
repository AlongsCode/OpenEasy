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
    int reserved0{};
    int reserved1{};
    int reserved2{};
};

enum class CellType : std::int32_t {
    Default, Text, Number, Date, List, Check, Picture, Money, EditList, Control, WideText,
};

// 可放入单元格的组件，与「表格按钮」等数据类型的成员一一对应。
enum class ControlKind : std::int32_t {
    Button, Check, Radio, Switch, Progress,
};

struct Control {
    ControlKind kind{ControlKind::Button};
    std::wstring text;         // 标题，开关按钮为默认标题
    std::wstring checked_text; // 开关按钮的选中标题
    int id{};                  // 按钮ID
    int width{};               // 0 表示自动计算
    int height{};              // 0 表示自动计算
    int text_color{-16777216};
    int back_color{-1};
    int border_color{-16777216};
    int icon_color{-16777216};
    int icon_color2{-16777216};
    bool checked{};
    int position{};            // 进度条现行位置
    int minimum{};
    int maximum{100};
    int foreground{-16777216}; // 进度颜色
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
    std::vector<Control> controls;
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
    void write_header();
    void clear(bool keep_header = false);
    void set_caret(Position p);
    void select(Range area);
    Range selected() const;
    void ensure_visible(Position p);
    void scrollbar(bool keep_position = false);
    void set_hot_control(Position p, int index);
    void set_pressed_control(Position p, int index);
    void start_flash(Position p, int index);
    void stop_flash();
    unsigned control_decor(Position p, int index) const;
    void scroll_from_point(bool horizontal, int coordinate);
    // 自绘滚动条（宿主窗口过程不转发非客户区消息，系统滚动条无法拖动/点击）。
    int scroll_bar_thickness{};
    int content_width{};
    int content_height{};
    int hscroll_page_visible{};
    int vscroll_page_visible{};
    int hscroll_total{};
    int vscroll_total{};
    bool scroll_drag_thumb{};
    struct ScrollGeom {
        RECT begin{};
        RECT end{};
        RECT track{};
        RECT thumb{};
        int total{};
        int page{};
        int first{};
        int pos{};
        bool ok{};
    };
    ScrollGeom scroll_geometry(bool horizontal);
    int scroll_part_at(POINT point, bool &horizontal);
    void paint_scrollbars(HDC dc, RECT client);
    void paint(HDC dc, RECT viewport, bool print = false);
    void paint_controls(HDC dc, Position p, RECT box);
    std::vector<RECT> control_rects(Position p, HDC dc = nullptr);
    int control_hit(Position p, POINT where);
    bool set_control(Position p, const abi::mdata_inf &source);
    bool set_control_checked(Position p, int index, bool checked);
    bool control_checked(Position p, int index) const;
    bool set_progress(Position p, int value);
    int progress(Position p) const;
    void autosize_row(int row);
    void autosize_col(int col, bool ignore_header);
    void adjust_header_widths();
    void divide_width(int col);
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
    bool save_binary(edk::bytes &data);
    bool load_binary(edk::bytes_view data);
    void print(bool preview, abi::munit printer = {});
    RECT cell_rect(Position p, bool printing = false);
    Position hit(POINT where);

    std::vector<int> heights;
    std::vector<int> widths;
    std::vector<bool> auto_widths;
    std::vector<HeaderColumn> header_columns;
    std::vector<std::wstring> header_rows;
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
    // 单元格内组件的鼠标反馈（不参与存档）：热区、按下、点击后的短暂高亮动画。
    Position hot_control{-1, -1};
    int hot_control_index{-1};
    Position pressed_control{-1, -1};
    int pressed_control_index{-1};
    Position flash_control{-1, -1};
    int flash_control_index{-1};
    int flash_phase{};
    bool flash_running{};
    // 自行实现的滚动条滑块拖动（宿主窗口过程不转发非客户区滚动条消息）。
    bool scroll_drag_active{};
    bool scroll_drag_horizontal{};
    int scroll_drag_offset{};
    ~Grid() override;
};

void install_keydown_tracker(HWND window);
std::wstring format_time(std::wstring_view pattern, const SYSTEMTIME &value);
SYSTEMTIME ole_date(double value);
abi::bool_t EDK_WINAPI customize(abi::hunit_t handle, int property, abi::bool_t *changed, void *extra);
std::wstring window_text(HWND window);
void set_image(Cell &cell, edk::bytes image);
LOGFONTA legacy_font(const LOGFONTW &font);
LOGFONTW unicode_font(const LOGFONTA &font);

} // namespace egrid
