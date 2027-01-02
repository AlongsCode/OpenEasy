//! Excel Automation DISPID 常量（兼容 Microsoft Office Excel 9..16 与 WPS 表格）。

use crate::com::DISPID;

// _Application
pub const APP_LEFT: DISPID = 0x7f;
pub const APP_TOP: DISPID = 0x7e;
pub const APP_WIDTH: DISPID = 0x7a;
pub const APP_HEIGHT: DISPID = 0x7b;
pub const APP_CAPTION: DISPID = 0x8b;
pub const APP_APPLICATION: DISPID = 0x94;
pub const APP_QUIT: DISPID = 0x12e;
pub const APP_ACTIVE_PRINTER: DISPID = 0x132;
pub const APP_SEND_KEYS: DISPID = 0x17f;
pub const APP_VERSION: DISPID = 0x188;
pub const APP_WINDOW_STATE: DISPID = 0x18c;
pub const APP_VISIBLE: DISPID = 0x22e;
pub const APP_WORKBOOKS: DISPID = 0x23c;
pub const APP_ACTIVE_WINDOW: DISPID = 0x2f7;
pub const APP_STANDARD_FONT: DISPID = 0x39c;
pub const APP_STANDARD_FONT_SIZE: DISPID = 0x39d;
pub const APP_DISPLAY_FULL_SCREEN: DISPID = 0x425;
pub const APP_ENABLE_EVENTS: DISPID = 0x4bc;
pub const APP_RUN: DISPID = 0x103;

// Window
pub const WINDOW_ACTIVATE: DISPID = 0x130;
pub const WINDOW_ZOOM: DISPID = 0x297;

// Workbooks
pub const BOOKS_ADD: DISPID = 0xb5;
pub const BOOKS_CLOSE: DISPID = 0x115;
pub const BOOKS_OPEN: DISPID = 0x2aa;

// _Workbook
pub const BOOK_APPLICATION: DISPID = 0x94;
pub const BOOK_ACTIVATE: DISPID = 0x130;
pub const BOOK_SHEETS: DISPID = 0x1e5;

// Sheets
pub const SHEETS_COUNT: DISPID = 0x76;
pub const SHEETS_ITEM: DISPID = 0xaa;
pub const SHEETS_ADD: DISPID = 0xb5;
pub const SHEETS_PRINT_PREVIEW: DISPID = 0x119;
pub const SHEETS_PRINT_OUT: DISPID = 0x6ec;

// _Worksheet
pub const SHEET_NAME: DISPID = 0x6e;
pub const SHEET_DELETE: DISPID = 0x75;
pub const SHEET_RANGE: DISPID = 0xc5;
pub const SHEET_SAVE_AS: DISPID = 0x11c;
pub const SHEET_ACTIVATE: DISPID = 0x130;
pub const SHEET_STANDARD_HEIGHT: DISPID = 0x197;
pub const SHEET_STANDARD_WIDTH: DISPID = 0x198;
pub const SHEET_INDEX: DISPID = 0x1e6;
pub const SHEET_MOVE: DISPID = 0x27d;
pub const SHEET_CHART_OBJECTS: DISPID = 0x424;
pub const SHEET_SET_BACKGROUND_PICTURE: DISPID = 0x4a4;
pub const SHEET_SHAPES: DISPID = 0x561;

// Shapes
pub const SHAPES_ADD_PICTURE: DISPID = 0x6bb;

// Range
pub const RANGE_VALUE: DISPID = 0x6;
pub const RANGE_CLEAR: DISPID = 0x6f;
pub const RANGE_H_ALIGN: DISPID = 0x88;
pub const RANGE_V_ALIGN: DISPID = 0x89;
pub const RANGE_FONT: DISPID = 0x92;
pub const RANGE_INDENT_LEVEL: DISPID = 0xc9;
pub const RANGE_SHRINK_TO_FIT: DISPID = 0xd1;
pub const RANGE_SELECT: DISPID = 0xeb;
pub const RANGE_AUTO_FIT: DISPID = 0xed;
pub const RANGE_COLUMNS: DISPID = 0xf1;
pub const RANGE_COLUMN_WIDTH: DISPID = 0xf2;
pub const RANGE_ROW_HEIGHT: DISPID = 0x110;
pub const RANGE_WRAP_TEXT: DISPID = 0x114;
pub const RANGE_MERGE: DISPID = 0x234;
pub const RANGE_READING_ORDER: DISPID = 0x3cf;
pub const RANGE_ADD_INDENT: DISPID = 0x427;
pub const RANGE_BORDER_AROUND: DISPID = 0x42b;
pub const RANGE_NUMBER_FORMAT_LOCAL: DISPID = 0x449;
pub const RANGE_UNMERGE: DISPID = 0x568;

// Font
pub const FONT_BOLD: DISPID = 0x60;
pub const FONT_COLOR: DISPID = 0x63;
pub const FONT_ITALIC: DISPID = 0x65;
pub const FONT_SHADOW: DISPID = 0x67;
pub const FONT_SIZE: DISPID = 0x68;
pub const FONT_STRIKETHROUGH: DISPID = 0x69;
pub const FONT_UNDERLINE: DISPID = 0x6a;
pub const FONT_NAME: DISPID = 0x6e;
pub const FONT_SUPERSCRIPT: DISPID = 0xb2;
pub const FONT_SUBSCRIPT: DISPID = 0xb3;

// ChartObjects / ChartObject / _Chart / ChartTitle / Axis / AxisTitle / Series
pub const CHART_OBJECTS_PARENT: DISPID = 0x96;
pub const CHART_OBJECTS_ADD: DISPID = 0xb5;
pub const CHART_OBJECT_CHART: DISPID = 0x7;
pub const CHART_AXES: DISPID = 0x17;
pub const CHART_HAS_TITLE: DISPID = 0x36;
pub const CHART_SERIES_COLLECTION: DISPID = 0x44;
pub const CHART_TITLE: DISPID = 0x51;
pub const CHART_TYPE: DISPID = 0x578;
pub const CHART_SET_SOURCE_DATA: DISPID = 0x585;
pub const CHART_TITLE_TEXT: DISPID = 0x8a;
pub const AXIS_HAS_TITLE: DISPID = 0x36;
pub const AXIS_TITLE: DISPID = 0x52;
pub const AXIS_TITLE_CAPTION: DISPID = 0x8b;
pub const SERIES_NAME: DISPID = 0x6e;
pub const SERIES_APPLY_DATA_LABELS: DISPID = 0x97;
pub const SERIES_XVALUES: DISPID = 0x457;

// XlAxisType & XlAxisGroup
pub const XL_CATEGORY: i32 = 1;
pub const XL_VALUE: i32 = 2;
pub const XL_PRIMARY: i32 = 1;
