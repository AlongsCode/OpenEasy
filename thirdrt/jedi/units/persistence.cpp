#include "units.hpp"
#include <array>

namespace jedi {
namespace {
struct PropertyArchive {
    Unit &unit;
    edk::archive_reader *in;
    edk::archive_writer *out;

    void fields(std::initializer_list<int> order) { unit.fields(in, out, order); }
    void range(int first, int last) {
        for (int property = first; property <= last; ++property)
            fields({property});
    }
    void font(int property) { unit.reserved(in, out, sizeof(LOGFONTA), unit.blob(property)); }
    void integer(int &value) {
        if (in)
            *in >> value;
        else
            *out << value;
    }
    void text(std::string &value) {
        if (in) {
            edk::bytes bytes;
            *in >> bytes;
            if (bytes.empty())
                value.clear();
            else
                value.assign(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        } else {
            *out << edk::bytes_view(reinterpret_cast<const abi::byte_t *>(value.data()), value.size());
        }
    }
    // Delphi TStrings 写入 32 位项目数，随后逐项写入长度和原编码字节。
    void lines(std::string &value) {
        if (in) {
            std::int32_t count{};
            *in >> count;
            if (count < 0 || static_cast<size_t>(count) > in->remaining() / sizeof(std::int32_t))
                throw edk::archive_error("无效的 JEDI 文本列表长度");
            value.clear();
            for (int i = 0; i < count; ++i) {
                std::string line;
                text(line);
                value += line;
                value += "\r\n";
            }
        } else {
            std::vector<std::string> lines;
            for (std::string_view remaining = value; !remaining.empty();) {
                auto eol = remaining.find_first_of("\r\n");
                lines.emplace_back(remaining.substr(0, eol));
                if (eol == std::string_view::npos)
                    break;
                if (remaining[eol] == '\r' && eol + 1 < remaining.size() && remaining[eol + 1] == '\n')
                    ++eol;
                remaining.remove_prefix(eol + 1);
            }
            *out << static_cast<std::int32_t>(lines.size());
            for (auto &line : lines)
                text(line);
        }
    }
};
} // namespace

CaptionButton::CaptionButton() : Unit({1, 15, 0, system_button_face, 0}) { version = 1; }
void CaptionButton::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    fields(in, out, {CustomGesture, GridSize, BackColor, Border});
}

FontComboBox::FontComboBox() : Unit({}) {
    version = 1;
    props.resize(HighlightText + 1, 0);
    props[Name] = std::string{};
    props[Font] = edk::bytes{};
    num(Background) = static_cast<int>(0xff000005u);
    num(TextColor) = static_cast<int>(0xff000008u);
    num(Index) = -1;
    num(Highlight) = static_cast<int>(0xff00000du);
    num(HighlightText) = static_cast<int>(0xff00000eu);
}
void FontComboBox::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    PropertyArchive archive{*this, in, out};
    archive.fields({Background, TextColor});
    archive.font(Font);
    archive.range(Preview, Oem);
    archive.fields({Name, Index, Highlight, HighlightText});
}
void FontComboBox::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    convert_string(str(Name), fn, arg);
}

TipOfDay::TipOfDay() : Unit({}) {
    version = 1;
    props.resize(NextVisible + 1, 0);
    for (int property : {Header, Tips, Title, CheckBoxText, CloseText, NextText})
        props[property] = std::string{};
    str(Header) = "你知道吗？";
    str(Title) = "每日一贴";
    str(CheckBoxText) = "在启动时显示";
    str(CloseText) = "关闭 (&C)";
    str(NextText) = "下一帖 (&N)";
    props[HeaderFont] = edk::bytes{};
    props[TipsFont] = edk::bytes{};
    num(Color) = system_button_face;
    num(HeaderColor) = num(TipsColor) = static_cast<int>(0xff000008u);
    num(ShowOnStartup) = 1;
    num(CloseVisible) = num(NextVisible) = 1;
}
void TipOfDay::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    PropertyArchive archive{*this, in, out};
    archive.fields({Header});
    archive.font(HeaderFont);
    archive.fields({HeaderColor});
    archive.lines(str(Tips));
    archive.font(TipsFont);
    archive.fields({TipsColor, Title, ShowOnStartup, CheckBoxText, HideCheckBox, DialogStyle, Color,
                    CloseText, CloseDisabled, CloseVisible, NextText, NextDisabled, NextVisible});
}
void TipOfDay::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    for (int property : {Header, Tips, Title, CheckBoxText, CloseText, NextText})
        convert_string(str(property), fn, arg);
    convert_font(blob(HeaderFont), fn, arg);
    convert_font(blob(TipsFont), fn, arg);
}

FilenameEdit::FilenameEdit()
    : ButtonEdit(Kind::File, {AcceptFiles, FlatButton, ButtonWidth, DirectInput, DisabledColor,
                              DisabledTextColor, Flat, EditMask, Glyph, ImageKind, NumGlyphs, ShowButton,
                              Text, Color, Font, ReadOnly, BorderStyle}) {
    props.resize(BorderStyle + 1, 0);
    for (int property : {DefaultExt, DialogFiles, DialogTitle, EditMask, FileName, Filter, InitialDir, Text,
                         LongName, ShortName})
        props[property] = std::string{};
    num(FilterIndex) = 1;
    num(PathMustExist) = 1;
    num(FileMustExist) = 1;
    num(ShowButton) = num(DirectInput) = num(NumGlyphs) = num(BorderStyle) = 1;
    num(ImageKind) = 1;
    num(AcceptFiles) = 1;
    props[Glyph] = edk::bytes{};
    props[Font] = edk::bytes{};
    num(Color) = static_cast<int>(0xff000005u);
    num(DisabledColor) = system_button_face;
    num(DisabledTextColor) = static_cast<int>(0xff000011u);
}
DirectoryEdit::DirectoryEdit()
    : ButtonEdit(Kind::Directory, {AcceptFiles, FlatButton, ButtonWidth, DirectInput, DisabledColor,
                                   DisabledTextColor, Flat, EditMask, Glyph, ImageKind, NumGlyphs, ShowButton,
                                   Text, Color, Font, ReadOnly, BorderStyle}) {
    props.resize(BorderStyle + 1, 0);
    for (int property : {DialogText, EditMask, InitialDir, Text, LongName, ShortName})
        props[property] = std::string{};
    num(ShowButton) = num(DirectInput) = num(NumGlyphs) = num(BorderStyle) = 1;
    num(ImageKind) = 1;
    num(AcceptFiles) = 1;
    props[Glyph] = edk::bytes{};
    props[Font] = edk::bytes{};
    num(Color) = static_cast<int>(0xff000005u);
    num(DisabledColor) = system_button_face;
    num(DisabledTextColor) = static_cast<int>(0xff000011u);
}
ComboEdit::ComboEdit()
    : ButtonEdit(Kind::Combo,
                 {-1, FlatButton, ButtonWidth, DirectInput, DisabledColor, DisabledTextColor, Flat, EditMask,
                  Glyph, ImageKind, NumGlyphs, ShowButton, Text, Color, Font, ReadOnly, BorderStyle}) {
    props.resize(ReadOnly + 1, 0);
    props[Items] = std::string{};
    props[EditMask] = std::string{};
    props[Text] = std::string{};
    props[Glyph] = edk::bytes{};
    props[Font] = edk::bytes{};
    num(ShowButton) = num(DirectInput) = num(NumGlyphs) = num(BorderStyle) = 1;
    num(ImageKind) = 1;
    num(Color) = static_cast<int>(0xff000005u);
    num(DisabledColor) = system_button_face;
    num(DisabledTextColor) = static_cast<int>(0xff000011u);
}
void FilenameEdit::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    PropertyArchive a{*this, in, out};
    a.fields({AcceptFiles, AddQuotes});
    a.range(FileSystem, URLMRU);
    a.range(Suggest, KeyDrops);
    a.fields({FlatButton, ButtonWidth, DefaultExt, DialogKind});
    a.range(FileReadOnly, ForceShowHidden);
    a.fields({DialogTitle, DirectInput, DisabledColor, DisabledTextColor});
    a.fields({EditMask});
    a.fields({FileName, Filter, FilterIndex, Flat, Glyph, ImageKind, InitialDir, NumGlyphs, ReadOnly,
              ShowButton, Text, Color});
    a.font(Font);
    a.fields({BorderStyle});
}
void DirectoryEdit::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    PropertyArchive a{*this, in, out};
    a.fields({AcceptFiles, DialogText});
    a.range(FileSystem, URLMRU);
    a.range(Suggest, KeyDrops);
    a.fields(
        {FlatButton, ButtonWidth, DialogKind, AllowCreate, DirectInput, DisabledColor, DisabledTextColor});
    a.fields({EditMask});
    a.fields({Flat, Glyph, ImageKind, InitialDir, NumGlyphs, ReadOnly, ShowButton, Text, Color});
    a.font(Font);
    a.fields({BorderStyle});
}
void ComboEdit::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    PropertyArchive a{*this, in, out};
    a.fields({Alignment, AlwaysEnableButton});
    a.lines(str(Items));
    a.range(Suggest, KeyDrops);
    a.fields({BorderStyle, FlatButton, ButtonWidth, DirectInput, DisabledColor, DisabledTextColor});
    a.fields({EditMask});
    a.fields({Flat, Glyph, ImageKind, NumGlyphs, ShowButton, Text, Color});
    a.font(Font);
    a.fields({ReadOnly});
}
void ButtonEdit::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    for (auto &property : props)
        if (auto text = std::get_if<std::string>(&property); text && !text->empty())
            convert_string(*text, fn, arg);
    convert_font(blob(index.font), fn, arg);
}
} // namespace jedi
