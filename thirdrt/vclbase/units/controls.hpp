#pragma once
#include "native.hpp"
#include "edit_mask.hpp"
#include <map>
#include <commdlg.h>

namespace vclbase {

enum class Kind {
    Form=1, Panel, Grid, Combo, ColorDialog, FindDialog, LabeledEdit, MaskEdit, BitButton, RadioGroup,
    ValueList, HotKey=13, PictureDialog, ScrollBox, RbSplitter, Splitter, SingleInstance, GifButton
};

std::vector<std::string> split_lines(std::string_view);
std::string join_lines(const std::vector<std::string>&);

COLORREF property_color(int value, COLORREF fallback = GetSysColor(COLOR_BTNFACE));
class ImageState;
class LegacyArchive {
    edk::archive_reader* input;
    edk::archive_writer* output;
public:
    LegacyArchive(edk::archive_reader* in, edk::archive_writer* out) : input(in), output(out) {}
    bool reading() const { return input != nullptr; }
    size_t remaining() const { return input ? input->remaining() : 0; }
    template<class T> void field(T& value) {
        if (input) *input >> value;
        else *output << value;
    }
    void dword_flags(int& stored, std::initializer_list<int*> flags);
    void fixed(edk::bytes& bytes, size_t length);
    void finish(edk::bytes& data);
};

struct Control : Unit {
    explicit Control(Kind kind);
    ~Control() override;
    const Kind kind;
    edk::bytes legacyTail;

    std::map<int,std::vector<std::string>> stringLists;
    std::shared_ptr<ImageState> image, hoverImage;
    unsigned imageFrame{};
    void load_images(int property);
    void paint_surface(HDC dc);
    std::map<int,int> spare;
    void set_hint(std::string_view hint);
    void convert(abi::pfn_cnv_t callback, intptr_t argument) override;
    void archive(edk::archive_reader* in, edk::archive_writer* out) override;
    LPCWSTR window_class() const override;
    DWORD style() override;
    DWORD ex_style() override;
    void apply(int property) override;
    void snapshot(int property) override;
    Reply message(UINT message, WPARAM wp, LPARAM lp) override;
    Reply parent(UINT message, WPARAM wp, LPARAM lp) override;
    void relayout();
    void ensure_layout();
    bool glyph_message(UINT msg, WPARAM wp);
    std::string window_text(HWND source) const;
    void dock_children();
    void dock_owned();
    Reply scroll_box(UINT message, WPARAM wp);
    Reply splitter(UINT message, WPARAM wp, LPARAM lp);
    Reply mask_input(WPARAM wp);
    void validate_mask();
    unsigned alignment() const;
    bool nonvisual() const;
    bool emit(int event, std::initializer_list<abi::mdata_inf> values);
    static abi::mdata_inf event_int(int v);
    static abi::mdata_inf event_text(const char* v);
    HWND edit{}, label{}, tooltip{}, neighbor{};
    HFONT labelFont{};
    HBRUSH background{}, captionBackground{};
    HANDLE instance{};
    std::wstring hintWide, captionHintWide;
    std::vector<HWND> radioButtons;
    POINT dragStart{};
    RECT dragStartSplitter{}, dragStartNeighbor{};
    int splitCurrent{}, scrollX{}, scrollY{};
    bool dragging{}, hot{}, updating{}, scrolling{}, docking{};
};

struct Grid : Control {
    Grid() : Control(Kind::Grid) {}
    std::map<std::pair<int,int>,std::string> cells;
    std::map<std::pair<int,int>,int> cellData;
    bool contains(int col,int row);
    void redraw();
    void apply(int property) override;
    void snapshot(int property) override;
    Reply message(UINT message, WPARAM wp, LPARAM lp) override;
    Reply parent(UINT message, WPARAM wp, LPARAM lp) override;
    void paint(HDC dc);
    void select(int col, int row);
    void begin_edit();
    void end_edit();
    std::pair<int,int> editCell{-1,-1};
};

struct ComboItem {
    std::string text;
    int image{-1}, selectedImage{-1}, overlayImage{-1}, indent{}, data{};
};

struct Combo : Control {
    Combo() : Control(Kind::Combo) {}
    ~Combo() override;
    std::vector<ComboItem> items;
    bool add(ComboItem item);
    bool update(int index);
    void apply(int property) override;
    void snapshot(int property) override;
    Reply parent(UINT message, WPARAM wp, LPARAM lp) override;
    HIMAGELIST images{};
};

struct ValueListItem {
    std::string key,value;
    int editStyle{};
    std::string pickList;
    bool readOnly{};
    std::string editMask,keyDesc;
    int maxLength{};
};

struct ValueList : Control {
    ValueList() : Control(Kind::ValueList) {}
    std::vector<ValueListItem> rows;
    int selLeft{},selTop{},selRight{},selBottom{};
    ValueListItem* find_row(std::string_view key);
    void redraw();
    void apply(int property) override;
    void snapshot(int property) override;
    Reply message(UINT message, WPARAM wp, LPARAM lp) override;
    Reply parent(UINT message, WPARAM wp, LPARAM lp) override;
    void paint(HDC dc);
    void begin_edit();
    void end_edit();
    int editRow{-1},editCol{-1};
};

struct ColorDialog : Control {
    ColorDialog() : Control(Kind::ColorDialog) {}
    bool open();
    std::array<COLORREF,16> customColors{};
};

struct FindDialog : Control {
    FindDialog() : Control(Kind::FindDialog) {}
    ~FindDialog() override;
    bool open();
    void close();
    void apply(int property) override;
    static LRESULT CALLBACK route(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    void notify(const FINDREPLACEW& state);
    HWND dialog{};
    FINDREPLACEW request{};
    std::array<wchar_t,4096> buffer{};
};

struct PictureDialog : Control {
    PictureDialog() : Control(Kind::PictureDialog) {}
    bool open();
};

} // namespace vclbase







