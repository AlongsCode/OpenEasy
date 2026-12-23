#pragma once

namespace vclbase::property {
namespace Form {
enum : int {BackColor, Count};
}
namespace Panel {
enum : int {Border, BkColor, BkImage, BkAlign, Align, Count};
}
namespace Grid {
enum : int {HasBorder, ColCount, RowCount, Col, Row, DefaultColWidth, DefaultRowHeight, EditorMode, FixedColor, FixedCols, FixedRows, GridHeight, GridWidth, GridLineWidth, LeftCol, TopRow, VisibleColCount, VisibleRowCount, ScrollBars, FixedVertLine, FixedHorzLine, VertLine, HorzLine, RangSelect, DrawFocusSelected, RowSizing, ColSizing, RomMovinging, ColMovinging, Editing, Tabs, RowSelect, AlwaysShowEditor, ThumbTracking, Count};
}
namespace Combo {
enum : int {Type, DropDownCount, ImageList, Text, AutoComp, AutoSuggest, AutoAppend, SugSearch, FilterPrefixes, UseTab, UpDownKeyDropsList, DropedDown, ItemIndex, MaxLength, MaxLength2, MaxLength3, Count};
}
namespace ColorDialog {
enum : int {Color, Count};
}
namespace FindDialog {
enum : int {SearchText, Down, WholeWord, MatchCase, DisableUpDown, DisableWholeWord, DisableMatchCase, HideUpDown, HideWholeWord, HideMatchCase, FindNext, Count};
}
namespace LabeledEdit {
enum : int {Border, Content, ContentColor, BkColor, TxtFont, LblPos, EditLabel, Caption, CaptionFntColor, CaptionBkColor, CaptionTxtFont, CaptionHint, IsCaptionHint, ReadOnly, Maxlength, Hint, IsShowHint, CharCase, Count};
}
namespace MaskEdit {
enum : int {EditMask, BackColor, BevelEdges, beLeft, beTop, beRight, beBottom, Border, CharCase, ReadOnly, Text, TxtFont, TextColor, Count};
}
namespace BitButton {
enum : int {Glyph, Kind, Layout, Margin, NumGlyphs, Spacing, Caption, Font, Count};
}
namespace RadioGroup {
enum : int {Columns, ItemIndex, Items, Ctl3D, Caption, BackColor, Font, Count};
}
namespace ValueList {
enum : int {Strings, RowCount, ColCount, Row, Col, DisplayOptions, doColumnTitles, doAutoColResize, doKeyColFixed, DropDownRows, KeyOption, keyEdit, keyAdd, keyDelete, keyUnique, TitleCaptions, BorderStyle, DefaultRowHeight, DefaultColWidth, EditorMode, DefaultDrawing, FixedColor, FixedCols, GridWidth, GridHeight, GridLineWidth, TopRow, LeftCol, GridOption, goFixedHorzLine, goFixedVertLine, goHorzLine, goVertLine, goRangeSelect, goDrawFocusSelected, goRowSizing, goColSizing, goRowMoving, Reserved, goEditing, goTabs, goRowSelect, goAlwaysShowEditor, goThumbTracking, ScrollBars, VisibleRowCount, VisibleColCount, Ctl3D, Color, Font, Count};
}
namespace HotKey {
enum : int {HotKey, Modifiers, hkShift, hkCtrl, hkAlt, hkExt, InvalidKeys, hcNone, hcShift, hcCtrl, hcAlt, hcShiftCtrl, hcShiftAlt, hcCtrlAlt, hcShiftCtrlAlt, Count};
}
namespace PictureDialog {
enum : int {FileName, Filter, FilterIndex, InitalDir, DefaultExt, CrteatePrompt, FileMustExist, PathMustExist, Count};
}
namespace ScrollBox {
enum : int {Border, AutoScroll, AutoSize, HorzScrollBar, VisibleHorz, RangeHorz, PositionHorz, VertScrollBar, VisibleVert, RangeVert, PositionVert, Color, Count};
}
namespace RbSplitter {
enum : int {Align, MinSize, AutoSnap, ResizeStyle, DefaultColor1, DefaultColor2, OverColor1, OverColor2, FadeSpeed, Count};
}
namespace Splitter {
enum : int {Align, Beveled, BkColor, MinSize, AutoSnap, ResizeStyle, Count};
}
namespace SingleInstance {
enum : int {IDText, InstanceExist, Count};
}
namespace GifButton {
enum : int {Caption, Font, CaptionColor, Gif1, Gif2, Layout, Margin, Spacing, Count};
}
} // namespace vclbase::property


