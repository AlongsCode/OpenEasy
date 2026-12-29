#pragma once
#include "native.hpp"
#include "icons.hpp"
#include <cstdint>
#include <map>
#include <optional>
namespace ExtMenu {
constexpr abi::data_type_t menu_type = 0x00010003u;
constexpr unsigned menu_command_base = 20000;
struct MenuEntry {
    UINT command;
    abi::munit unit;
    unsigned level;
    bool visible;
};
struct BandPicture {
    edk::bytes bytes;
    bool stretch{};
    HBITMAP bitmap{};
    int width{};
    int height{};
    HBITMAP scaled{};
    int scaled_height{};

    BandPicture() = default;
    BandPicture(const BandPicture &) = delete;
    BandPicture &operator=(const BandPicture &) = delete;
    BandPicture(BandPicture &&other) noexcept;
    BandPicture &operator=(BandPicture &&other) noexcept;
    ~BandPicture();

    void release_bitmaps() noexcept;
    bool decode(COLORREF fallback_bg);
    HBITMAP ensure_scaled(HDC ref_dc, int target_height);
};
struct Menu final : Unit {
    enum Property {
        ColorScheme,
        MenuBack,
        TextColor,
        DisabledText,
        FocusColor,
        Gradient1,
        Gradient2,
        BarFocus1,
        BarFocus2,
        FocusBorder,
        Separator,
        ImageList,
        ImageIndices,
        BarBack,
        BarPicture,
        Font
    };
    Menu();
    ~Menu() override;
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY;
    }
    void after_change(int) override;
    void apply(int) override;
    void snapshot(int) override;
    void restore_icons();
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    void set_icon(abi::munit, int);
    void set_band(abi::munit, edk::bytes_view, bool);
    std::vector<MenuEntry> entries() const;
    std::vector<abi::munit> children(std::optional<abi::munit>) const;
    Reply form_message(UINT, WPARAM, LPARAM);
    struct Drawing {
        HMENU menu;
        UINT id;
        uint32_t unit_id;
        std::wstring title;
        UINT original_type;
        ULONG_PTR original_data;
        UINT measured_height{};
    };
    void apply_color_scheme(int scheme);
    void rebuild_font();
    HFONT effective_font();
    void invalidate_layout();
    void sync_bar_back();
    void prune_dead_menus();
    std::optional<uint32_t> resolve_popup_unit(HMENU popup, const std::vector<MenuEntry> &items, int depth = 0) const;
    BandPicture *find_band(HMENU popup);
    const BandPicture *find_band(HMENU popup) const;
    int popup_total_height(HMENU popup, HDC dc, const RECT &item_rect) const;
    void attach_popup(HMENU);
    void restore();
    void draw(DRAWITEMSTRUCT &, const Drawing &);
    void measure(MEASUREITEMSTRUCT &, Drawing &);
    HWND form{};
    Icons icons;
    HFONT default_menu_font{};
    uint64_t layout_gen{1};
    HMENU last_main_menu{};
    std::vector<std::pair<uint32_t, int>> index_map;
    std::map<uint32_t, BandPicture> bands;
    std::map<ULONG_PTR, std::unique_ptr<Drawing>> drawing_items;
    std::map<HMENU, HBRUSH> menu_brushes;
    std::map<HMENU, std::uint32_t> band_units;
    std::map<HMENU, uint64_t> popup_gens;
    edk::bytes band_records;
};
} // namespace ExtMenu
