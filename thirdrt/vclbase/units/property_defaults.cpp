#include "property_defaults.hpp"
#include "properties.hpp"

#include <initializer_list>
#include <string>

namespace vclbase {

void init_property_defaults(Kind kind, std::vector<Field>& props) {
    namespace prop = property;
    const auto reset_properties = [&](int count, std::initializer_list<int> text = {},
                                      std::initializer_list<int> binary = {}) {
        props.assign(count, 0);
        for (int index : text)
            props[index] = std::string{};
        for (int index : binary)
            props[index] = edk::bytes{};
    };

    // 组件属性按原支持库的索引排列。数值项默认零，文本和字节集项在此声明。
    switch (kind) {
    case Kind::Form: reset_properties(prop::Form::Count); break;
    case Kind::Panel: reset_properties(prop::Panel::Count, {}, {prop::Panel::BkImage}); break;
    case Kind::Grid: reset_properties(prop::Grid::Count); break;
    case Kind::Combo: reset_properties(prop::Combo::Count, {prop::Combo::Text}, {prop::Combo::ImageList}); break;
    case Kind::ColorDialog: reset_properties(prop::ColorDialog::Count); break;
    case Kind::FindDialog: reset_properties(prop::FindDialog::Count, {prop::FindDialog::SearchText}); break;
    case Kind::LabeledEdit:
        reset_properties(prop::LabeledEdit::Count,
                         {prop::LabeledEdit::Content, prop::LabeledEdit::Caption,
                          prop::LabeledEdit::CaptionHint, prop::LabeledEdit::Hint},
                         {prop::LabeledEdit::TxtFont, prop::LabeledEdit::CaptionTxtFont});
        break;
    case Kind::MaskEdit:
        reset_properties(prop::MaskEdit::Count, {prop::MaskEdit::EditMask, prop::MaskEdit::Text},
                         {prop::MaskEdit::TxtFont});
        break;
    case Kind::BitButton:
        reset_properties(prop::BitButton::Count, {prop::BitButton::Caption},
                         {prop::BitButton::Glyph, prop::BitButton::Font});
        break;
    case Kind::RadioGroup:
        reset_properties(prop::RadioGroup::Count, {prop::RadioGroup::Items, prop::RadioGroup::Caption},
                         {prop::RadioGroup::Font});
        break;
    case Kind::ValueList:
        reset_properties(prop::ValueList::Count, {prop::ValueList::Strings, prop::ValueList::TitleCaptions},
                         {prop::ValueList::Font});
        break;
    case Kind::HotKey: reset_properties(prop::HotKey::Count); break;
    case Kind::PictureDialog:
        reset_properties(prop::PictureDialog::Count,
                         {prop::PictureDialog::FileName, prop::PictureDialog::Filter,
                          prop::PictureDialog::InitalDir, prop::PictureDialog::DefaultExt});
        break;
    case Kind::ScrollBox: reset_properties(prop::ScrollBox::Count); break;
    case Kind::RbSplitter: reset_properties(prop::RbSplitter::Count); break;
    case Kind::Splitter: reset_properties(prop::Splitter::Count); break;
    case Kind::SingleInstance:
        reset_properties(prop::SingleInstance::Count, {prop::SingleInstance::IDText});
        break;
    case Kind::GifButton:
        reset_properties(prop::GifButton::Count, {prop::GifButton::Caption},
                         {prop::GifButton::Font, prop::GifButton::Gif1, prop::GifButton::Gif2});
        break;
    }
}

} // namespace vclbase
