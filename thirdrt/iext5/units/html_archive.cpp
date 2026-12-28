#include "html.hpp"
namespace iext5 {
namespace {
void convert_blob(edk::bytes &b, abi::pfn_cnv_t fn, intptr_t arg) {
    if (b.empty())
        return;
    auto before = bytes_text(b);
    std::string text(before);
    convert_string(text, fn, arg);
    if (text == before)
        return;
    auto end = text.size() + (before.size() < b.size() ? 1 : 0);
    auto ptr = reinterpret_cast<const abi::byte_t *>(text.data());
    b = edk::bytes(ptr, ptr + end);
}
} // namespace
Html::Html() : Unit({}) {
    version = 1;
    props.resize(25, 0);
    for (int p : {HTML, CSS, IconImages, PicImages})
        props[p] = edk::bytes{};
    props[RootPath] = std::string{};
    num(Border) = 3;
    num(BackColor) = default_color;
    num(BackColor2) = GetSysColor(COLOR_INFOBK);
    num(BackColor3) = RGB(255, 192, 192);
    num(Transparency) = 10;
    num(MarginX) = num(MarginY) = 1;
    num(LegacyFontColor) = GetSysColor(COLOR_INFOTEXT);
}
void Html::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    reserved(in, out, 12, header);
    fields(in, out, {Border, BackColor});
    auto scalar = [&](int &n) {
        if (in)
            *in >> n;
        else
            *out << n;
    };
    scalar(reserved_background);
    fields(in, out, {BackColor2, BackColor3, Effect, Granularity, LegacyFlag1, Transparency});
    fields(in, out, {IconImages, PicImages, LegacyFontColor, MarginX, MarginY, HTML, CSS});
}
void Html::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_blob(blob(HTML), fn, arg);
    convert_blob(blob(CSS), fn, arg);
}
Tip::Tip() : Unit({}) {
    version = 1;
    props.resize(71, 0);
    for (int p : {Font, IconImages, PicImages, CSS})
        props[p] = edk::bytes{};
    num(BackColor) = num(BackColor1) = GetSysColor(COLOR_INFOBK);
    num(BackColor2) = RGB(255, 192, 192);
    num(BackColor3) = RGB(192, 192, 255);
    num(Granularity) = 5;
    num(Direction) = 9;
    num(Transparency) = 10;
    // 原版 CPPToolTip 隐藏风格属性默认开启带手柄、圆角、阴影。
    num(Anchor) = num(Shadow) = num(Round) = 1;
    num(AllowMultiple) = num(HideWhenHover) = 1;
    num(RoundX) = num(RoundY) = num(AnchorY) = num(AnchorMargin) = 16;
    num(MarginX) = num(MarginY) = num(AnchorX) = 12;
    num(BeforeShow) = 600;
    num(Stay) = 3000;
    num(BorderColor) = GetSysColor(COLOR_INFOTEXT);
    num(BorderX) = num(BorderY) = 1;
    num(ShadowGradient) = 1;
    num(ShadowDarken) = 60;
    num(ShadowX) = 5;
    num(ShadowY) = 3;
    num(ShadowDepthX) = num(ShadowDepthY) = 7;
}
void Tip::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    reserved(in, out, 12, header);
    fields(in, out,
           {BackColor, BackColor1, BackColor2, BackColor3, Effect, Granularity, Direction, Transparency,
            AllowMultiple, MouseTracking, HideWhenLeave});
    int retain_on_hover = !num(HideWhenHover);
    if (in) {
        *in >> retain_on_hover;
        num(HideWhenHover) = !retain_on_hover;
    } else
        *out << retain_on_hover;
    fields(in, out, {DisableAutoShow});
    reserved(in, out, 12, background_reserved);
    fields(in, out, {IconImages,    PicImages,  RoundX,       RoundY,         MarginX,
                     MarginY,       AnchorX,    AnchorY,      AnchorMargin,   AnchorOffsetX,
                     AnchorOffsetY, BeforeShow, Stay,         FadeIn,         FadeOut,
                     BorderColor,   BorderX,    BorderY,      ShadowGradient, ShadowDarken,
                     ShadowX,       ShadowY,    ShadowDepthX, ShadowDepthY,   CSS});
}
void Tip::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_blob(blob(CSS), fn, arg);
}
std::string_view bytes_text(const edk::bytes &b) {
    if (b.empty())
        return {};
    const auto p = reinterpret_cast<const char *>(b.data());
    return {p, strnlen(p, b.size())};
}
} // namespace iext5
