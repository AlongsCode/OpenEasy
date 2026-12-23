#pragma once
#include "native.hpp"
#include "icons.hpp"
namespace iext6 {
struct Bar final : Unit {
    enum Property {
        Kind,
        Direction,
        Style,
        PageChange = 5,
        LineChange,
        MinValue,
        MaxValue,
        Value,
        ShowPercentText,
        TextColor,
        Font,
        AllowUserAdjust,
        AllowTracking,
        AutoBackHeight,
        ShowEnds = 26,
        EndsImageList,
        ShowBackground = 31,
        BackgroundImages,
        BackgroundDrawing,
        ShowBackgroundEnds,
        ShowBackgroundCenter = 36,
        IndentBackgroundEnds,
        ShowForeground = 41,
        ForegroundImages,
        ForegroundDrawing,
        ShowForegroundEnds,
        ShowForegroundCenter = 46,
        ShowThumb = 51,
        ThumbImages,
        ThumbDrawing,
        ShowThumbEnds,
        ShowThumbCenter = 56,
        StretchThumb
    };
    Bar();
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY | WS_TABSTOP;
    }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void apply(int) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    bool enabled(int) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    struct Layout {
        RECT first, last, track, fill, thumb;
    };
    Layout layout();
    void draw(HDC);
    void change_value(int);
    int pixel_to_value(POINT);
    Icons ends, background, foreground, thumb;
    int pressed{}, preview{}, drag_offset{};
    std::array<int, 11> legacy{};
    edk::bytes tail;
};
} // namespace iext6