#pragma once
#include "native.hpp"
namespace iext2 {
constexpr int default_color = -16777216;
LPCWSTR rich_class();
struct Scene;
struct Avi;
struct SuperBtn final : Unit {
    enum Property {
        BtnStyle,
        CheckBox,
        Checked,
        AlignStyle,
        PressStyle,
        DrawBorder,
        DrawFocus,
        PicOut,
        TransColorOut,
        PicIn,
        TransColorIn,
        PicDisabled,
        TransColorDisabled,
        Font,
        Caption,
        DefaultColor,
        FgColorOut,
        BkColorOut,
        FgColorIn,
        BkColorIn,
        FgColorFocus,
        BkColorFocus,
        StandardSound,
        OverSound,
        ClickSound,
        ToolTip,
        DefaultStyle,
        CornerRadius
    };
    SuperBtn();
    bool enabled(int) override;
    LPCWSTR window_class() const override {
        return L"BUTTON";
    }
    DWORD style() override {
        return WS_TABSTOP | BS_NOTIFY |
               (num(CheckBox) ? BS_AUTOCHECKBOX | BS_PUSHLIKE
                              : (num(DefaultStyle) == 1 ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON));
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    void snapshot(int) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    HWND tip{};
    std::wstring tip_text;
    void update_region();  // [local-patch] 按「圆角半径」重建窗口区域
    void *paint_cache{};   // [local-patch] 圆角绘制的离屏缓存，避免每次 WM_PAINT 重画
    void after_change(int) override;
};

struct SuperAnimateBox final : Unit {
    enum Property { PlayPositon, AVIFileName, Speed, BackColor, TransColor, Play, PlayOnce, CurrentFrame, Frames };
    SuperAnimateBox();
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return WS_CLIPCHILDREN;
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    std::shared_ptr<Avi> clip;
    void snapshot(int) override;
};

struct SplitterBar final : Unit {
    enum Property { BackColor, Orientation };
    SplitterBar();
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY;
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    POINT drag_start{};
};

struct RichEdit final : Unit {
    enum Property {
        ContextType,
        Context,
        Border,
        BackColor,
        AllowMultiLines,
        AutoNextLine,
        ReadOnly,
        HideSel,
        MaxAllowLength,
        SelStart,
        SelLength,
        SelText,
        Modified
    };
    RichEdit();
    bool enabled(int p) override {
        return p != AutoNextLine || num(AllowMultiLines);
    }
    LPCWSTR window_class() const override {
        return rich_class();
    }
    DWORD style() override {
        return WS_TABSTOP | (num(AllowMultiLines) ? ES_MULTILINE | WS_VSCROLL : 0) |
               (num(AutoNextLine) ? 0 : ES_AUTOHSCROLL | WS_HSCROLL) | (num(HideSel) ? 0 : ES_NOHIDESEL);
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    void snapshot(int) override;
};

struct IPEditBox final : Unit {
    enum Property { Font, IPAddress };
    IPEditBox();
    LPCWSTR window_class() const override {
        return WC_IPADDRESSW;
    }
    DWORD style() override {
        return WS_TABSTOP;
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    void snapshot(int) override;
};

struct CartoonBox final : Unit {
    enum Property {
        Border,
        BackColor,
        Pic,
        PicDrawMode,
        PenStyle,
        DrawRop2,
        PenWidth,
        PenColor,
        BrushStyle,
        BrushColor,
        TextColor,
        TextBackColor,
        Font
    };
    CartoonBox();
    bool enabled(int p) override {
        return p != PicDrawMode || !blob(Pic).empty();
    }
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY;
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    std::shared_ptr<Scene> scene;
    void after_change(int) override;
};

struct CartoonObject final : Unit {
    enum Property {
        Text,
        Font,
        TextColor,
        Picture,
        AutoGetTransColor,
        TransparentColor,
        PlayGIF,
        GIFDelay,
        GIFAutoDestroy,
        TrendColor,
        TrendDepth,
        Light,
        Alpha,
        Zoom,
        Layer,
        Angle,
        RotateFollow,
        TurnType,
        ExistTime,
        CreateSound,
        DestroySound,
        CollideAllowed,
        CollidedSound,
        Type
    };
    CartoonObject();
    bool enabled(int) override;
    LPCWSTR window_class() const override {
        return L"STATIC";
    }
    DWORD style() override {
        return SS_NOTIFY;
    }
    void apply(int) override;
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    void after_change(int) override;
};

} // namespace iext2
