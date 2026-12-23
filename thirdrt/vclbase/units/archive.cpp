#include "controls.hpp"
#include "properties.hpp"

namespace vclbase {
namespace prop = property;

void LegacyArchive::fixed(edk::bytes& bytes, size_t length) {
    if (input) {
        auto slice = input->read_raw(length);
        bytes = slice.empty() ? edk::bytes{} : edk::bytes(slice.data(),slice.data()+slice.size());
    } else if (bytes.size() == length) {
        output->write_raw(bytes);
    } else {
        edk::bytes zeros;
        zeros.resize(length,0);
        output->write_raw(zeros);
    }
}
void LegacyArchive::finish(edk::bytes& bytes) {
    fixed(bytes,input ? input->remaining() : bytes.size());
}
void LegacyArchive::dword_flags(int& stored,std::initializer_list<int*> flags) {
    if (input)
        field(stored);
    unsigned bit=1;
    for(auto* value:flags){
        if(input) *value=(static_cast<unsigned>(stored)&bit)!=0;
        else if(*value) stored|=int(bit);
        else stored&=~int(bit);
        bit<<=1;
    }
}

std::vector<std::string> split_lines(std::string_view text){
    std::vector<std::string> lines;
    while(!text.empty()){
        auto end=text.find_first_of("\r\n");
        lines.emplace_back(text.substr(0,end));
        if(end==text.npos)
            break;
        size_t size=1;
        if(text[end]=='\r'&&end+1<text.size()&&text[end+1]=='\n')
            ++size;
        text.remove_prefix(end+size);
    }
    return lines;
}
std::string join_lines(const std::vector<std::string>& lines){
    std::string text;
    for(const auto& line:lines) {
        text.append(line).append("\r\n");
    }
    return text;
}

Control::Control(Kind kind): Unit({}),kind(kind) {
    version=1;
    const auto reset_properties=[&](int count, std::initializer_list<int> text={},
                                    std::initializer_list<int> binary={}) {
        props.assign(count,0);
        for(int index:text) props[index]=std::string{};
        for(int index:binary) props[index]=edk::bytes{};
    };
    #include "property_defaults.inc"
    switch(kind) {
    case Kind::Form: num(prop::Form::BackColor)=static_cast<int>(0xff00000f); break;
    case Kind::Panel: num(prop::Panel::BkColor)=static_cast<int>(0xff00000f); break;
    case Kind::Grid:
        num(prop::Grid::ColCount)=5;num(prop::Grid::RowCount)=5;
        num(prop::Grid::DefaultColWidth)=64;num(prop::Grid::DefaultRowHeight)=20;
        num(prop::Grid::GridLineWidth)=1;num(prop::Grid::HasBorder)=1;
        num(prop::Grid::FixedCols)=1;num(prop::Grid::FixedRows)=1;
        num(prop::Grid::FixedColor)=static_cast<int>(0xff00000f);
        num(prop::Grid::ScrollBars)=3;
        for(int i=prop::Grid::FixedVertLine;i<=prop::Grid::HorzLine;++i)num(i)=1;
        break;
    case Kind::Combo:
        num(prop::Combo::DropDownCount)=8;num(prop::Combo::ItemIndex)=-1;break;
    case Kind::FindDialog:
        num(prop::FindDialog::Down)=1;break;
    case Kind::LabeledEdit:
        num(prop::LabeledEdit::Border)=3;num(prop::LabeledEdit::BkColor)=0xffffff;break;
    case Kind::MaskEdit:
        num(prop::MaskEdit::Border)=3;num(prop::MaskEdit::BackColor)=static_cast<int>(0xff000005);
        for(int i=prop::MaskEdit::beLeft;i<=prop::MaskEdit::beBottom;++i)num(i)=1;
        break;
    case Kind::BitButton:
        num(prop::BitButton::Margin)=-1;num(prop::BitButton::Spacing)=4;num(prop::BitButton::NumGlyphs)=1;break;
    case Kind::RadioGroup:
        num(prop::RadioGroup::Columns)=1;num(prop::RadioGroup::ItemIndex)=-1;num(prop::RadioGroup::Ctl3D)=1;
        num(prop::RadioGroup::BackColor)=static_cast<int>(0xff00000f);break;
    case Kind::ValueList:
        num(prop::ValueList::DefaultColWidth)=75;num(prop::ValueList::DefaultRowHeight)=18;
        num(prop::ValueList::ColCount)=2;num(prop::ValueList::doColumnTitles)=1;
        num(prop::ValueList::Color)=static_cast<int>(0xff000005);
        num(prop::ValueList::FixedColor)=static_cast<int>(0xff00000f);
        num(prop::ValueList::GridLineWidth)=1;num(prop::ValueList::goEditing)=1;break;
    case Kind::PictureDialog:
        str(prop::PictureDialog::Filter)="图像文件 (*.bmp;*.png;*.jpg;*.gif)|*.bmp;*.png;*.jpg;*.gif|所有文件 (*.*)|*.*";
        num(prop::PictureDialog::FilterIndex)=1; num(prop::PictureDialog::FileMustExist)=1;
        num(prop::PictureDialog::PathMustExist)=1;break;
    case Kind::ScrollBox:
        num(prop::ScrollBox::AutoScroll)=1;num(prop::ScrollBox::Border)=1;
        num(prop::ScrollBox::VisibleHorz)=1;num(prop::ScrollBox::VisibleVert)=1;
        num(prop::ScrollBox::Color)=static_cast<int>(0xff00000f);break;
    case Kind::RbSplitter:
        num(prop::RbSplitter::Align)=3;num(prop::RbSplitter::MinSize)=30;
        num(prop::RbSplitter::ResizeStyle)=2;num(prop::RbSplitter::DefaultColor1)=static_cast<int>(0xff00000f);
        break;
    case Kind::Splitter:
        num(prop::Splitter::Align)=3;num(prop::Splitter::MinSize)=30;
        num(prop::Splitter::ResizeStyle)=2;num(prop::Splitter::BkColor)=static_cast<int>(0xff00000f);
        break;
    case Kind::GifButton:
        num(prop::GifButton::Margin)=-1;num(prop::GifButton::Spacing)=4;break;
    default:break;
    }
}

void Control::archive(edk::archive_reader* in, edk::archive_writer* out) {
    LegacyArchive data(in,out);
    data.field(version);
    if(version>1){
        data.finish(legacyTail);
        return;
    }
    const auto rw=[&](std::initializer_list<int> props){fields(in,out,props);};
    const auto font=[&](int index){data.fixed(blob(index),sizeof(LOGFONTA));};
    const auto bits=[&](int& saved,std::initializer_list<int*> destinations){
        auto b=static_cast<std::uint8_t>(saved);
        if(in) data.field(b);
        saved=b;
        unsigned bit=1;
        for(auto* p:destinations){
            if(in) *p=(saved & static_cast<int>(bit))!=0;
            else if(*p) saved|=static_cast<int>(bit);
            else saved&=~static_cast<int>(bit);
            bit<<=1;
        }
        if(out) { b=static_cast<std::uint8_t>(saved);data.field(b); }
    };
    const auto strings=[&](int propertyIndex){
        auto& value=str(propertyIndex);
        auto& list=stringLists[propertyIndex];
        if(in){
            std::int32_t count{};
            data.field(count);
            if(count<0 || size_t(count)>data.remaining()/sizeof(std::int32_t))
                throw edk::archive_error("无效的组件文本列表长度");
            list.resize(count);
            for(auto& line:list){
                edk::bytes raw;
                data.field(raw);
                if(raw.empty())line.clear();
                else line.assign(reinterpret_cast<const char*>(raw.data()),raw.size());
            }
            value=join_lines(list);
        }else{
            if(join_lines(list)!=value)list=split_lines(value);
            auto count=static_cast<std::int32_t>(list.size());
            data.field(count);
            for(auto& line:list) *out << edk::bytes_view(reinterpret_cast<const abi::byte_t*>(line.data()),line.size());
        }
    };

    switch(kind){
    case Kind::Form:
        rw({prop::Form::BackColor});break;
    case Kind::Panel: {
        using namespace prop::Panel;
        rw({Border,BkColor,BkImage,BkAlign,Align});break;
    }
    case Kind::Grid: {
        using namespace prop::Grid;
        auto border=static_cast<std::uint8_t>(num(HasBorder));
        data.field(border);num(HasBorder)=border;
        rw({ColCount,RowCount,Col,Row,DefaultColWidth,DefaultRowHeight,FixedColor,FixedCols,FixedRows,GridLineWidth,LeftCol,TopRow});
        auto bars=static_cast<std::uint8_t>(num(ScrollBars));data.field(bars);num(ScrollBars)=bars;
        auto options=static_cast<std::uint16_t>(spare[0]);
        constexpr int flagProps[]{FixedVertLine,FixedHorzLine,VertLine,HorzLine,RangSelect,DrawFocusSelected,
            RowSizing,ColSizing,RomMovinging,ColMovinging,Editing,Tabs,RowSelect,AlwaysShowEditor,ThumbTracking};
        if(in)data.field(options);
        for(unsigned i=0;i<std::size(flagProps);++i){
            const auto bit=static_cast<std::uint16_t>(1u<<i);
            if(in) num(flagProps[i])=(options&bit)!=0;
            else if(num(flagProps[i])) options|=bit;
            else options&=~bit;
        }
        spare[0]=options;
        if(out)data.field(options);
        break;
    }
    case Kind::Combo: {
        using namespace prop::Combo;
        rw({Type,DropDownCount,ImageList,Text});
        bits(spare[0],{&num(AutoSuggest),&num(AutoAppend),&num(SugSearch),&num(FilterPrefixes),&num(UseTab),&num(UpDownKeyDropsList)});
        rw({MaxLength});
        break;
    }
    case Kind::ColorDialog:rw({prop::ColorDialog::Color});break;
    case Kind::FindDialog: {
        using namespace prop::FindDialog;
        rw({SearchText,Down,WholeWord,MatchCase,DisableUpDown,DisableWholeWord,DisableMatchCase,
            HideUpDown,HideWholeWord,HideMatchCase,FindNext});
        break;
    }
    case Kind::LabeledEdit: {
        using namespace prop::LabeledEdit;
        rw({Border,Content,ContentColor,BkColor});font(TxtFont);
        rw({LblPos,Caption,CaptionFntColor,CaptionBkColor});font(CaptionTxtFont);
        rw({CaptionHint,IsCaptionHint,ReadOnly,Maxlength,Hint,IsShowHint,CharCase});break;
    }
    case Kind::MaskEdit: {
        using namespace prop::MaskEdit;
        rw({EditMask,BackColor});
        bits(spare[0],{&num(beLeft),&num(beTop),&num(beRight),&num(beBottom)});
        rw({Border,CharCase,ReadOnly,Text});
        font(TxtFont);rw({TextColor});break;
    }
    case Kind::BitButton: {
        using namespace prop::BitButton;
        rw({Glyph,prop::BitButton::Kind,Layout,Margin,NumGlyphs,Spacing,Caption});font(Font);break;
    }
    case Kind::RadioGroup: {
        using namespace prop::RadioGroup;
        rw({Columns});strings(Items);rw({Ctl3D,ItemIndex,Caption,BackColor});font(Font);break;
    }
    case Kind::ValueList: {
        using namespace prop::ValueList;
        strings(Strings);
        rw({doColumnTitles,doAutoColResize,doKeyColFixed,DropDownRows,keyEdit,keyAdd,keyDelete,keyUnique});
        strings(TitleCaptions);
        rw({BorderStyle,DefaultColWidth,DefaultRowHeight,DefaultDrawing,FixedColor,FixedCols,GridLineWidth,LeftCol,TopRow,
            goFixedHorzLine,goFixedVertLine,goHorzLine,goVertLine,goRangeSelect,goDrawFocusSelected,goRowSizing,goColSizing,
            goRowMoving,goEditing,goTabs,goRowSelect,goAlwaysShowEditor,goThumbTracking,ScrollBars,Ctl3D,Color});
        font(Font);
        break;
    }
    case Kind::HotKey: {
        using namespace prop::HotKey;
        rw({prop::HotKey::HotKey});
        bits(spare[0],{&num(hkShift),&num(hkCtrl),&num(hkAlt),&num(hkExt)});
        bits(spare[1],{&num(hcNone),&num(hcShift),&num(hcCtrl),&num(hcAlt),&num(hcShiftCtrl),&num(hcShiftAlt),&num(hcCtrlAlt),&num(hcShiftCtrlAlt)});
        break;
    }
    case Kind::PictureDialog: {
        using namespace prop::PictureDialog;
        rw({FileName,Filter,FilterIndex,InitalDir,DefaultExt,CrteatePrompt,FileMustExist,PathMustExist});break;
    }
    case Kind::ScrollBox: {
        using namespace prop::ScrollBox;
        rw({Border,VisibleHorz,RangeHorz,PositionHorz,VisibleVert,RangeVert,PositionVert,Color,AutoScroll,AutoSize});break;
    }
    case Kind::RbSplitter: {
        using namespace prop::RbSplitter;
        rw({Align,MinSize,AutoSnap,ResizeStyle,DefaultColor1,DefaultColor2,OverColor1,OverColor2,FadeSpeed});break;
    }
    case Kind::Splitter: {
        using namespace prop::Splitter;
        rw({Align,Beveled,BkColor,MinSize,AutoSnap,ResizeStyle});break;
    }
    case Kind::SingleInstance:rw({prop::SingleInstance::IDText});break;
    case Kind::GifButton: {
        using namespace prop::GifButton;
        rw({Caption});font(Font);rw({CaptionColor,Gif1,Gif2,Layout,Margin,Spacing});break;
    }
    }
    data.finish(legacyTail);
}

void Control::convert(abi::pfn_cnv_t callback,intptr_t argument) {
    for(auto& field:props)
        if(auto* s=std::get_if<std::string>(&field))convert_string(*s,callback,argument);
    const auto conv=[&](int i){convert_font(blob(i),callback,argument);};
    switch(kind){
    case Kind::LabeledEdit:conv(prop::LabeledEdit::TxtFont);conv(prop::LabeledEdit::CaptionTxtFont);break;
    case Kind::MaskEdit:conv(prop::MaskEdit::TxtFont);break;
    case Kind::BitButton:conv(prop::BitButton::Font);break;
    case Kind::RadioGroup:conv(prop::RadioGroup::Font);break;
    case Kind::ValueList:conv(prop::ValueList::Font);break;
    case Kind::GifButton:conv(prop::GifButton::Font);break;
    default:break;
    }
}

} // namespace vclbase





