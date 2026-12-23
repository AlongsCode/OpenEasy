#pragma once
#include "native.hpp"
#include "icons.hpp"
#include <map>
#include <unordered_map>
namespace iext5 {
constexpr int default_color = -16777216;
struct TextStyle {
    int height{16};
    COLORREF color{RGB(0, 0, 0)};
    bool bold{}, italic{}, underline{}, strike{};
};
struct Part {
    TextStyle style;
    std::wstring text;
    std::string event, url;
    std::wstring image_path;
    int image{-1};
    bool icon{}, line_break{};
    std::vector<RECT> bounds;
};
struct Document {
    std::vector<Part> parts;
    void parse(std::string_view html, std::string_view css);
    SIZE render(HDC dc, RECT area, Icons &icons, Icons &pictures, std::wstring_view root, bool paint);
    const Part *link_at(POINT p) const;
};
void paint_background(HDC, RECT, int, int, int, int);
std::string_view bytes_text(const edk::bytes &);
bool fire_event(Unit &, int, std::span<abi::event_arg_value>);
void open_link(Unit &, const Part &);
struct Html final : Unit {
    enum Property {
        Border = 2,
        HTML = 6,
        CSS,
        RootPath,
        BackColor = 11,
        BackColor2,
        BackColor3,
        Effect,
        Transparency,
        Granularity,
        LegacyFontColor,
        IconImages,
        PicImages,
        LegacyFlag1,
        LegacyFlag2,
        MarginX,
        MarginY
    };
    Html();
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY | WS_TABSTOP;
    }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void apply(int) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    Document document;
    Icons icons, pictures;
    edk::bytes header;
    int reserved_background{};
};
struct Tip final : Unit {
    enum Property {
        Properties,
        Font,
        Background = 3,
        BackColor,
        BackColor1,
        BackColor2,
        BackColor3,
        Effect,
        Granularity,
        Direction,
        Transparency,
        IconImages = 14,
        PicImages,
        CSS = 18,
        Anchor = 22,
        Shadow,
        Round,
        TextVCenter,
        TextBottom,
        IconVCenter,
        IconBottom,
        ShowInactive,
        ShowDisable,
        AllowMultiple = 34,
        MouseTracking,
        HideWhenLeave,
        HideWhenHover,
        DisableAutoShow,
        RoundX = 42,
        RoundY,
        MarginX,
        MarginY,
        AnchorX,
        AnchorY,
        AnchorMargin,
        AnchorOffsetX,
        AnchorOffsetY,
        BeforeShow = 52,
        Stay,
        FadeIn,
        FadeOut,
        BorderColor = 58,
        BorderX,
        BorderY,
        ShadowGradient = 62,
        ShadowDarken,
        ShadowX,
        ShadowY,
        ShadowDepthX,
        ShadowDepthY
    };
    struct Binding {
        std::string text;
        int icon{-1};
        std::optional<RECT> rect;
        bool toolbar{}, ask_for_text{};
    };
    Tip();
    ~Tip() override;
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY;
    }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void apply(int) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    bool bind(HWND, Binding);
    bool show(HWND, POINT, std::string, int, bool);
    void hide();
    void on_mouse(HWND, POINT);
    void draw(HDC);
    RECT text_area(RECT) const;
    std::unordered_map<HWND, std::vector<Binding>> bindings;
    struct Pending {
        HWND target{};
        POINT point{};
        std::string text;
        int icon{-1};
        bool active{};
    };
    Pending pending, shown;
    HWND popup{};
    bool manual{};
    Document document;
    Icons icons, pictures;
    int shown_icon{-1};
    edk::bytes header, background_reserved;
};
} // namespace iext5