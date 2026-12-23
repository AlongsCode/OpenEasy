#pragma once
#include "native.hpp"

namespace jedi {
constexpr int system_button_face = static_cast<int>(0xff00000fu);

struct CaptionButton final : Unit {
    enum Property { CustomGesture, GridSize, TrailActive, BackColor, Border };
    CaptionButton();
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return SS_NOTIFY | WS_CLIPSIBLINGS | WS_CLIPCHILDREN; }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void apply(int) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    void start(int x, int y);
    void trail(int x, int y);
    void end();

  private:
    std::vector<POINT> path;
    std::string gesture;
};

struct FontComboBox final : Unit {
    enum Property {
        Background = 0,
        TextColor = 1,
        Font = 2,
        Options = 3,
        Preview = 4,
        Ansi = 5,
        TrueType = 6,
        FixedPitch = 7,
        NonOem = 8,
        Oem = 9,
        Reserved10 = 10,
        Reserved11 = 11,
        Reserved12 = 12,
        Reserved13 = 13,
        Name = 14,
        Index = 15,
        Highlight = 16,
        HighlightText = 17
    };
    FontComboBox();
    LPCWSTR window_class() const override { return WC_COMBOBOXW; }
    DWORD style() override {
        return WS_TABSTOP | WS_VSCROLL | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | CBS_HASSTRINGS |
               CBS_OWNERDRAWFIXED | CBS_SORT | CBS_NOINTEGRALHEIGHT;
    }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    void apply(int) override;
    void snapshot(int) override;
    Reply parent(UINT, WPARAM, LPARAM) override;
    bool permits(const LOGFONTW &, DWORD);

  private:
    void refresh_fonts();
    void sync_selection();
};

struct TipOfDay final : Unit {
    enum Property {
        Header,
        HeaderFont,
        HeaderColor,
        Tips,
        TipsFont,
        TipsColor,
        Title,
        ShowOnStartup,
        CheckBoxText,
        HideCheckBox,
        DialogStyle,
        Color,
        CloseText,
        CloseDisabled,
        CloseVisible,
        NextText,
        NextDisabled,
        NextVisible
    };
    TipOfDay();
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return SS_NOTIFY; }
    void archive(edk::archive_reader *, edk::archive_writer *) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    void apply(int) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    bool load(std::string_view);
    bool save(std::string_view);
    bool execute();
    HFONT heading{}, body{};
    size_t current{};
    std::vector<std::wstring> tips;
    ~TipOfDay() override;
};
using TTipOfDay = TipOfDay;

struct AutoComplete;
class ImageState;
struct ButtonEdit : Unit {
    enum class Kind { File, Directory, Combo };
    struct Indices {
        int accept_files, flat_button, button_width, direct_input, disabled_bg, disabled_fg, flat, edit_mask,
            glyph, image_kind, glyph_count, show_button, text, background, font, read_only, border;
    };
    ButtonEdit(Kind, Indices);
    ~ButtonEdit() override;
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_CLIPCHILDREN | WS_CLIPSIBLINGS; }
    DWORD ex_style() override { return WS_EX_CONTROLPARENT; }
    void apply(int) override;
    void snapshot(int) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    void click();
    void set_text(std::wstring_view);
    void file_dialog();
    void directory_dialog();
    const Kind kind;
    const Indices index;
    HWND editor{}, button{};

  private:
    void resize();
    void draw_button(const DRAWITEMSTRUCT &);
    static LRESULT CALLBACK edit_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    std::shared_ptr<ImageState> picture;
    void create_children();
    void apply_completion(int property);
    void update_combo_completion();
    std::shared_ptr<AutoComplete> completion;
    bool writing{}, opening{};
};

struct FilenameEdit final : ButtonEdit {
    enum Property {
        AcceptFiles,
        AddQuotes,
        FileOptions,
        FileSystem,
        FileSysDirs,
        URLHistory,
        URLMRU,
        CompletionOptions,
        Suggest,
        Append,
        Search,
        FilterPrefixes,
        KeyDrops,
        FlatButton,
        ButtonWidth,
        DefaultExt,
        DialogFiles,
        DialogKind,
        DialogOptions,
        FileReadOnly,
        OverwritePrompt,
        HideReadOnly,
        NoChangeDir,
        ShowHelp,
        NoValidate,
        MultiSelect,
        ExtensionDifferent,
        PathMustExist,
        FileMustExist,
        CreatePrompt,
        ShareAware,
        NoReadOnlyReturn,
        NoTestFileCreate,
        NoNetworkButton,
        NoLongNames,
        OldStyle,
        NoDereference,
        EnableSizing,
        DontAddToRecent,
        ForceShowHidden,
        DialogTitle,
        DirectInput,
        DisabledColor,
        DisabledTextColor,
        EditMask,
        FileName,
        Filter,
        FilterIndex,
        Flat,
        Glyph,
        ImageKind,
        InitialDir,
        NumGlyphs,
        ReadOnly,
        ShowButton,
        Text,
        LongName,
        ShortName,
        Color,
        Font,
        BorderStyle
    };
    FilenameEdit();
    void archive(edk::archive_reader *, edk::archive_writer *) override;
};
struct DirectoryEdit final : ButtonEdit {
    enum Property {
        AcceptFiles,
        DialogText,
        FileOptions,
        FileSystem,
        FileSysDirs,
        URLHistory,
        URLMRU,
        CompletionOptions,
        Suggest,
        Append,
        Search,
        FilterPrefixes,
        KeyDrops,
        FlatButton,
        ButtonWidth,
        DialogKind,
        AllowCreate,
        DirectInput,
        DisabledColor,
        DisabledTextColor,
        EditMask,
        Flat,
        Glyph,
        ImageKind,
        InitialDir,
        NumGlyphs,
        ReadOnly,
        ShowButton,
        Text,
        LongName,
        ShortName,
        Color,
        Font,
        BorderStyle
    };
    DirectoryEdit();
    void archive(edk::archive_reader *, edk::archive_writer *) override;
};
struct ComboEdit final : ButtonEdit {
    enum Property {
        Alignment,
        AlwaysEnableButton,
        Items,
        CompletionOptions,
        Suggest,
        Append,
        Search,
        FilterPrefixes,
        KeyDrops,
        BorderStyle,
        FlatButton,
        ButtonWidth,
        DirectInput,
        DisabledColor,
        DisabledTextColor,
        EditMask,
        Flat,
        Glyph,
        ImageKind,
        NumGlyphs,
        ShowButton,
        Text,
        Color,
        Font,
        ReadOnly
    };
    ComboEdit();
    void archive(edk::archive_reader *, edk::archive_writer *) override;
};
COLORREF win_color(int value) noexcept;
std::wstring window_text(HWND);
} // namespace jedi
