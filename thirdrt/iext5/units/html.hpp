#pragma once
#include "native.hpp"
#include "icons.hpp"
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace iext5 {
constexpr int default_color = -16777216;

enum class HAlign { Left, Center, Right };
enum class VAlign { Baseline, Top, Middle, Bottom, Sub, Sup };

struct TextStyle {
    int height{14};
    int weight{FW_NORMAL};
    std::wstring face{L"Verdana"};
    COLORREF color{RGB(0, 0, 0)};
    COLORREF bg_color{CLR_NONE};
    bool italic{}, underline{}, strike{}, overline{};
    HAlign align{HAlign::Left};
    VAlign valign{VAlign::Baseline};
    int transform{}; // 0=none, 1=upper, 2=lower, 3=capitalize
};

struct ImageEffects {
    bool darken{}, lighten{}, grayscale{}, shadow{};
    bool any() const {
        return darken || lighten || grayscale || shadow;
    }
};

struct LinkInfo {
    int id{};
    std::string event, url;
    bool interactive{};
};

struct HitRegion {
    int link_id{};
    RECT rect{};
};

struct Table;

struct Part {
    enum class Kind { Text, Image, Hr, LineBreak, Tab, Table };
    Kind kind{Kind::Text};
    TextStyle style;
    TextStyle hover_style;
    bool has_hover_style{};
    int link_id{};

    // Text / Tab / LineBreak
    std::wstring text;
    int repeat{1};

    // Image / Icon
    std::wstring image_path;
    int image{-1};
    bool icon{};
    int width{}, height{}; // 0 = natural; negative = percentage (-200 => 200%)
    COLORREF mask_color{CLR_NONE};
    ImageEffects effects;
    ImageEffects hot_effects;
    bool has_hot_effects{};

    // Hr
    COLORREF hr_color{RGB(0, 0, 0)};
    int hr_size{1};
    int hr_width{-100}; // negative = percentage (-100 => 100%), positive = pixels

    // Table
    std::shared_ptr<Table> table;
};

struct Document {
    std::vector<Part> parts;
    std::vector<LinkInfo> links;
    std::vector<HitRegion> hit_regions;
    int default_line_height{14};

    void parse(std::string_view html, std::string_view css);
    SIZE render(HDC dc, RECT area, Icons &icons, Icons &pictures, std::wstring_view root, bool paint,
                int hover_link = 0);
    const LinkInfo *link_at(POINT p) const;
    int hit_link_id(POINT p) const;
    const LinkInfo *link_by_id(int id) const;
    bool has_links() const {
        return !links.empty();
    }
};

struct TableCell {
    Document content;
    int colspan{1};
    int rowspan{1};
    std::optional<HAlign> align;
    std::optional<VAlign> valign;
    COLORREF bg_color{CLR_NONE};
    int border{-1}; // -1 = inherit table border
    COLORREF border_color{CLR_NONE};
    int padding{-1}; // -1 = inherit table cellpadding
    int width{};     // 0 = auto, >0 = px, <0 = %
    int height{};
};

struct TableRow {
    std::vector<TableCell> cells;
    std::optional<HAlign> align;
    std::optional<VAlign> valign;
    COLORREF bg_color{CLR_NONE};
    COLORREF border_color{CLR_NONE};
};

struct Table {
    std::vector<TableRow> rows;
    int border{0};
    COLORREF border_color{RGB(128, 128, 128)};
    COLORREF bg_color{CLR_NONE};
    int cellpadding{2};
    int cellspacing{0};
    HAlign align{HAlign::Left};
    VAlign valign{VAlign::Middle};
    int width{}; // 0 = auto, >0 = px, <0 = %
};

void paint_background(HDC dc, RECT r, int mode, int a, int b, int c, int granularity = 5);
std::string_view bytes_text(const edk::bytes &);
bool fire_event(Unit &, int, std::span<abi::event_arg_value>);
void open_link(Unit &, const LinkInfo &);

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
    int hover_link{};
    bool tracking_mouse{};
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
    struct BalloonLayout {
        int win_w{};
        int win_h{};
        RECT body{};
        POINT tip{};
        POINT tail[3]{};
        bool has_tail{};
        bool has_round{};
        int round_x{};
        int round_y{};
        int direction{9};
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
    void cancel_pending();
    void on_mouse(HWND, POINT);
    void on_mouse_leave(HWND);
    void on_popup_mouse(POINT);
    void on_popup_leave();
    void draw(HDC);
    BalloonLayout compute_layout(int body_w, int body_h, int direction) const;
    HRGN create_region(const BalloonLayout &layout) const;
    RECT text_area(const BalloonLayout &layout, SIZE content_sz) const;
    POINT icon_origin(const BalloonLayout &layout, SIZE content_sz) const;

    std::unordered_map<HWND, std::vector<Binding>> bindings;
    struct Pending {
        HWND target{};
        POINT point{};
        std::string text;
        int icon{-1};
        std::optional<RECT> rect;
        bool active{};
    };
    Pending pending, shown;
    HWND popup{};
    HWND root_window{};
    bool popup_has_shadow{};
    bool manual{};
    bool hook_registered{};
    HWND last_shown_target{};
    std::string last_shown_text;
    Document document;
    Icons icons, pictures;
    int shown_icon{-1};
    SIZE shown_content_size{};
    BalloonLayout shown_layout{};
    int hover_link{};
    bool popup_tracking{};
    edk::bytes header, background_reserved;
};
} // namespace iext5
