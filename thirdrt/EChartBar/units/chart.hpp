#pragma once
#include "native.hpp"

namespace EChartBar {

enum class Kind { Bar, Pie, Line };

// 属性名称共用，三个组件各自保留原有序号。
enum class Property {
    Border,
    BorderColor,
    Background,
    BackgroundPicture,
    Stretch,
    ThreeD,
    PieOutline,
    ShowTitle,
    Title,
    TitleFont,
    TitleColor,
    XUnit,
    YUnit,
    AxisFont,
    AxisColor,
    MaxY,
    YTicks,
    PieThickness,
    PieRatio,
    ShowLegend,
    LegendFont,
    LegendColor,
    LegendCount,
    ActiveLegend,
    LegendLabel,
    ActiveLegendColor,
    CategoryCount,
    ActiveCategory,
    CategoryLabel,
    Value,
    Digits,
    ShowValues,
    Tooltip
};

struct Chart : Unit {
    explicit Chart(Kind kind);
    ~Chart() override;
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return SS_NOTIFY; }
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    void apply(int property) override;
    void snapshot(int property) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    void render(HDC, RECT, bool interactive, bool printing = false);
    void print(abi::munit printer, int x, int y, int width, int height);
    int slot(Property) const noexcept;
    double value(int category, int legend) const;
    int integer(Property) const;
    std::string& label(Property);
    const edk::bytes& font_blob(Property) const;

  private:
    struct Legend {
        std::string title;
        std::uint32_t color{};
    };
    struct Hit {
        RECT rect;
        double value;
    };
    void archive_fields(edk::archive_reader*, edk::archive_writer*, std::initializer_list<Property>);
    void resize(int categories, int series);
    size_t data_index(int category, int legend) const;
    void set_background();
    LONG draw_title(HDC, LONG width);
    LONG draw_axis_legend(HDC, LONG width, LONG title_bottom);
    LONG draw_pie_legend(HDC, LONG width, LONG title_bottom, double total);
    void draw_axes(HDC, LONG width, LONG height, LONG title_bottom, LONG legend_left, bool interactive);
    void draw_pie(HDC, LONG width, LONG height, LONG title_bottom, LONG legend_left, double total);
    void update_tip(POINT);

    Kind kind;
    std::vector<Legend> legends;
    std::vector<std::string> categories;
    std::vector<double> values;
    std::vector<Hit> hit_areas;
    int physical_width{}, physical_height{};
    std::wstring tip;
    HWND tooltip{};
    HBITMAP background{};
    HFONT axis_font{}, legend_font{};
    edk::bytes legacy_tail;
};

template <Kind K> struct ChartUnit final : Chart {
    ChartUnit() : Chart(K) {}
};
} // namespace EChartBar
