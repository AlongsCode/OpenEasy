#pragma once
#include "native.hpp"
#include "icons.hpp"
#include "tooltip.hpp"
#include <array>

namespace iext3 {
template <class T> T *at(std::vector<T> &values, int index) {
    return static_cast<size_t>(index) < values.size() ? &values[index] : nullptr;
}
struct Item {
    std::string text, tip;
    int icon{-1}, data{};
    bool disabled{}, hidden{};
};
struct Folder : Item {
    std::array<int, 4> background{-1, -1, -1, -1};
    int reserved{};
    HWND child{};
    std::vector<Item> items;
};
struct Page {
    std::string text, tip;
    std::array<int, 4> icons{-1, -1, -1, -1}, data{0, 0, 0, -1}, images{-1, -1, -1, -1},
        colors{-1, -1, -1, 0};
    int visible{1}, enabled{1}, reserved[2]{}, page_id{};
    std::vector<std::array<int, 4>> old_children;
};
struct Row {
    RECT rect;
    int folder, item;
};
struct Outlook final : Unit {
    enum Property {
        Items,
        BigImageList,
        SmallImageList,
        BackColor,
        FrontColor,
        RangeStyle,
        FolderIndex,
        ItemIndex,
        FolderBgColor,
        FolderBgDownColor,
        FolderBgHoverColor,
        FolderSelBgColor,
        FolderTextColor,
        FolderTextDownColor,
        FolderTextHoverColor,
        FolderSelTextColor,
        ItemTextColor,
        ItemTextHoverColor,
        ItemSelTextColor,
        HilightBorder,
        DarkBorder,
        LegacyColor,
        FolderFont,
        ItemFont,
        FolderHeight,
        FolderScrollSpeed,
        FlatStyle,
        XPStyle,
        IsFlashItem,
        FolderIcon,
        FolderBackImage,
        ShowTextOnImage,
        ShowIconOnImage
    };
    std::vector<Folder> folders;
    Icons folders_icons, large_icons, small_icons, background;
    HFONT item_font{};
    HDC backbuf_dc{};
    HBITMAP backbuf_bmp{};
    HGDIOBJ backbuf_old{};
    int backbuf_w{}, backbuf_h{};
    ~Outlook() {
        reset_backbuffer();
        if (item_font)
            DeleteObject(item_font);
    }
    void reset_backbuffer();
    void paint_content(HDC dc, const RECT &client, const RECT &clip);
    void paint_buffered(HDC target, const RECT &paint_rect, bool use_cache);
    Tooltip tooltip;
    HWND editor{};
    int edit_folder{-1}, edit_item{-1}, drag_folder{-1}, drag_item{-1};
    POINT drag_origin{};
    void edit_name();
    void finish_edit(bool);
    bool enabled(int) override;
    Outlook();
    void after_change(int) override;
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP;
    }
    void apply(int) override;
    void snapshot(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    void unpack();
    void pack();
    void refresh();
    void select(int folder, int item);
    std::vector<Row> rows();
    int hover_folder{-1}, hover_item{-1}, scroll_offset{};
    int inner_marker{-1};
    bool dirty{}, tracking_mouse{};
};
struct PagePicture;
struct Tabs final : Unit {
    enum Property {
        TabDirection,
        AllowMultiLines,
        Font,
        Items,
        PageIndex,
        HideTabs,
        HideMe,
        TabHeight = 10,
        UIStyle,
        TabStyle,
        CaptionAlign,
        IconImageList,
        TabBackImageList,
        ScrollButtonsImageList,
        PageBackImage,
        GradientTabBackColor = 20,
        NormalTabBackColor,
        HoverTabBackColor,
        SelTabBackColor,
        ReservedTabColor,
        PageBackColor = 26,
        BorderLineColor,
        NormalCaptionColor = 30,
        HoverCaptionColor,
        SelCaptionColor,
        ReservedCaptionColor,
        BackColor = 36,
        ReservedBackColor,
        VerticalCaption = 39,
        ShowHiddenPage,
        EnableDisabledPage,
        ReservedFlag1,
        ReservedFlag2,
        ReservedFlag3,
        UseUserGradientColors = 45,
        NormalGradientColor,
        HoverGradientColor,
        SelGradientColor,
        PageLeft = 50,
        PageTop,
        PageWidth,
        PageHeight,
        NotHoverSelTab
    };
    Tooltip tooltip;
    Icons icons, tab_backgrounds;
    std::shared_ptr<PagePicture> picture;
    void load_picture();
    void paint_control(HDC dc, const RECT &client);
    void paint_buffered(HDC target, const RECT &paint_rect);
    void paint_page(HDC);
    void draw_tab(DRAWITEMSTRUCT &);
    std::vector<Page> pages;
    std::vector<int> visible;
    bool dirty{}, tracking_mouse{};
    int page_format{3}, use_default_font{}, hover{-1};
    bool enabled(int) override;
    Tabs();
    void after_change(int) override;
    int resolve(int index) {
        return index == -1 ? num(PageIndex) : index;
    }
    LPCWSTR window_class() const override {
        return WC_TABCONTROLW;
    }
    DWORD style() override;
    void apply(int) override;
    void snapshot(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    void unpack();
    void pack();
    void refresh();
    bool select(int page, bool notify = true);
    RECT tab_rect(int);
    RECT page_rect();
    int hit(POINT);
};
} // namespace iext3
