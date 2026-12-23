#include "controls.hpp"
namespace iext3 {
namespace {
void fixed_font(edk::archive_reader *in, edk::archive_writer *out, edk::bytes &font) {
    if (in) {
        auto s = in->read_raw(sizeof(LOGFONTA));
        font = edk::bytes(s.data(), s.data() + s.size());
    } else if (font.size() == sizeof(LOGFONTA))
        out->write_raw(font);
    else {
        std::array<abi::byte_t, sizeof(LOGFONTA)> fallback{};
        out->write_raw(fallback);
    }
}
} // namespace
Outlook::Outlook() : Unit({}) {
    version = 6;
    props.resize(ShowIconOnImage + 1, 0);
    for (int i : {Items, BigImageList, SmallImageList, FolderFont, ItemFont, FolderIcon, FolderBackImage})
        props[i] = edk::bytes{};
    num(FolderIndex) = num(ItemIndex) = -1;
    num(BackColor) = RGB(128, 128, 128);
    for (int i = FolderBgColor; i <= LegacyColor; ++i)
        num(i) = -16777216;
    num(FolderHeight) = 22;
    num(ShowTextOnImage) = num(ShowIconOnImage) = 1;
}
void Outlook::after_change(int p) {
    if (p == Items)
        dirty = false;
    const unsigned needed = p == ShowIconOnImage                      ? 5
                            : p == ShowTextOnImage                    ? 4
                            : p == FolderIcon || p == FolderBackImage ? 2
                            : p == XPStyle || p == IsFlashItem        ? 1
                                                                      : 0;
    if (needed && (version == 0xffffff || version < needed))
        version = needed;
}
void Tabs::after_change(int p) {
    if (p == Items)
        dirty = false;
    if (p == Font) {
        use_default_font = blob(Font).empty();
        version = std::max(version, 6u);
    }
    const unsigned needed = p == NotHoverSelTab                                     ? 7
                            : p == VerticalCaption                                  ? 5
                            : p == HideMe                                           ? 3
                            : (p >= UseUserGradientColors && p <= SelGradientColor) ? 2
                                                                                    : 0;
    version = std::max(version, needed);
}
void Outlook::archive(edk::archive_reader *in, edk::archive_writer *out) {
    if (out && dirty)
        pack();
    fields(in, out, {FolderIndex, ItemIndex, BackColor});
    if (in)
        *in >> version;
    else
        *out << version;
    if (version > 6 && version != 0xffffff)
        throw edk::archive_error("Unknown OutlookBar property version");
    fields(in, out,
           {RangeStyle, BigImageList, SmallImageList, Items, FolderBgColor, FolderBgDownColor, FolderBgHoverColor,
            FolderSelBgColor, FolderTextColor, FolderTextDownColor, FolderTextHoverColor, FolderSelTextColor,
            ItemTextColor, ItemTextHoverColor, ItemSelTextColor, HilightBorder, DarkBorder, LegacyColor});
    fixed_font(in, out, blob(FolderFont));
    fixed_font(in, out, blob(ItemFont));
    fields(in, out, {FolderHeight, FolderScrollSpeed, FlatStyle});
    if (version == 0xffffff || version == 0)
        return;
    fields(in, out, {XPStyle, IsFlashItem});
    if (version >= 2)
        fields(in, out, {FolderIcon, FolderBackImage});
    if (version >= 4)
        fields(in, out, {ShowTextOnImage});
    if (version >= 5)
        fields(in, out, {ShowIconOnImage});
}
Tabs::Tabs() : Unit({}) {
    version = 7;
    props.resize(NotHoverSelTab + 1, 0);
    for (int i : {Font, Items, IconImageList, TabBackImageList, ScrollButtonsImageList, PageBackImage})
        props[i] = edk::bytes{};
    num(AllowMultiLines) = 1;
    num(TabHeight) = 20;
    num(UIStyle) = 1;
    for (int i : {NormalTabBackColor, HoverTabBackColor, SelTabBackColor, BorderLineColor, BackColor})
        num(i) = -16777216;
    num(HoverCaptionColor) = 255;
    num(SelCaptionColor) = 16711680;
    num(PageBackColor) = 11839377;
    num(NormalGradientColor) = num(HoverGradientColor) = num(SelGradientColor) = 15527148;
}
void Tabs::archive(edk::archive_reader *in, edk::archive_writer *out) {
    if (out && dirty)
        pack();
    archive_version(in, out, 7);
    fields(in, out, {TabDirection, AllowMultiLines, PageIndex, HideTabs});
    fixed_font(in, out, blob(Font));
    fields(in, out,
           {Items,
            TabHeight,
            UIStyle,
            TabStyle,
            CaptionAlign,
            IconImageList,
            TabBackImageList,
            ScrollButtonsImageList,
            PageBackImage,
            GradientTabBackColor,
            NormalTabBackColor,
            HoverTabBackColor,
            SelTabBackColor,
            ReservedTabColor,
            NormalCaptionColor,
            HoverCaptionColor,
            SelCaptionColor,
            ReservedCaptionColor,
            PageBackColor,
            BorderLineColor,
            BackColor,
            ReservedBackColor,
            ShowHiddenPage,
            EnableDisabledPage,
            ReservedFlag1,
            ReservedFlag2,
            ReservedFlag3});
    if (version >= 2)
        fields(in, out, {UseUserGradientColors, NormalGradientColor, HoverGradientColor, SelGradientColor});
    if (version >= 3)
        fields(in, out, {HideMe});
    if (version >= 5)
        fields(in, out, {VerticalCaption});
    if (version >= 6) {
        if (in)
            *in >> use_default_font;
        else
            *out << use_default_font;
    }
    if (version >= 7)
        fields(in, out, {NotHoverSelTab});
}
} // namespace iext3