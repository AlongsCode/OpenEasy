#include "bar.hpp"
namespace iext6 {
Bar::Bar() : Unit({}) {
    version = 1;
    props.resize(60, 0);
    for (int p : {BackgroundImages, ForegroundImages, EndsImageList, ThumbImages, Font})
        props[p] = edk::bytes{};
    num(PageChange) = 10;
    num(LineChange) = 1;
    num(MaxValue) = 100;
    num(Value) = 30;
    for (int p : {ShowEnds, ShowThumb, ShowBackground, ShowForeground, ShowBackgroundEnds, ShowBackgroundCenter,
                  ShowForegroundEnds, ShowForegroundCenter, ShowThumbEnds, ShowThumbCenter, AllowTracking,
                  ShowPercentText, AllowUserAdjust, StretchThumb, IndentBackgroundEnds})
        num(p) = 1;
    num(BackgroundDrawing) = num(ForegroundDrawing) = num(ThumbDrawing) = 3;
    legacy[6] = legacy[7] = -1;
}
void Bar::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    auto scalar = [&](int &n) {
        if (in)
            *in >> n;
        else
            *out << n;
    };
    auto drawing = [&](int p) {
        int value = num(p) + 1;
        scalar(value);
        if (in)
            num(p) = value - 1;
    };
    fields(in, out,
           {BackgroundImages, ForegroundImages, EndsImageList, ThumbImages, PageChange, LineChange, MinValue,
            MaxValue, Value, ShowEnds, ShowThumb});
    scalar(legacy[0]);
    fields(in, out, {ShowForeground, ShowBackgroundEnds});
    scalar(legacy[1]);
    fields(in, out, {ShowBackgroundCenter, ShowForegroundEnds});
    scalar(legacy[2]);
    fields(in, out, {ShowForegroundCenter, ShowThumbEnds});
    scalar(legacy[3]);
    fields(in, out, {ShowThumbCenter});
    for (int i = 4; i <= 8; ++i)
        scalar(legacy[i]);
    fields(in, out, {Kind, Direction, Style});
    for (int p : {BackgroundDrawing, ForegroundDrawing, ThumbDrawing})
        drawing(p);
    fields(in, out, {AllowTracking});
    scalar(legacy[9]);
    fields(in, out, {ShowPercentText, AllowUserAdjust, TextColor, StretchThumb});
    reserved(in, out, 60, blob(Font));
    fields(in, out, {AutoBackHeight, IndentBackgroundEnds});
    if (in)
        reserved(in, out, in->remaining(), tail);
    else if (!tail.empty())
        out->write_raw(tail);
}
void Bar::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
}
} // namespace iext6