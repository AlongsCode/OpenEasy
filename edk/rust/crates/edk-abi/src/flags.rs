//! Protocol enums, bitmask wrappers, and OS / property type mapping helpers.

use crate::primitives::{
    DataType, Word, FONT_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_DATE_TIME, SDT_DOUBLE, SDT_INT,
    SDT_NULL, SDT_TEXT,
};

define_abi_enum! {
    /// Library language version (`LIB_INFO::m_nLanguage`, 4 bytes).
    pub struct Lang(i32);
    GBK = 1;
    ENGLISH = 2;
    BIG5 = 3;
    SHIFT_JIS = 4;
    UTF8 = 5;
}

define_abi_flags! {
    /// Target operating system flags (`__OS_*`, 4 bytes).
    pub struct OsFlag(u32);
    NONE = 0;
    WINDOWS = 0x8000_0000;
    LINUX = 0x4000_0000;
    UNIX = 0x2000_0000;
    ANDROID = 0x1000_0000;
    ALL = 0xF000_0000;
}

define_abi_enum! {
    /// Command difficulty level (`LVL_*`, 2 bytes).
    pub struct CommandLevel(i16);
    SIMPLE = 1;
    SECONDARY = 2;
    MEDIUM = 2;
    HIGH = 3;
}

define_abi_flags! {
    /// Argument state flags (`ARG_INFO::m_dwState` / `AS_*`, 4 bytes).
    pub struct ArgState(u32);
    NONE = 0;
    HAS_DEFAULT_VALUE = 1 << 0;
    DEFAULT_VALUE_EMPTY = 1 << 1;
    OPTIONAL = 1 << 1;
    RECEIVE_VAR = 1 << 2;
    RECEIVE_VAR_ARRAY = 1 << 3;
    RECEIVE_VAR_OR_ARRAY = 1 << 4;
    RECEIVE_ARRAY_DATA = 1 << 5;
    RECEIVE_ALL_TYPE = 1 << 6;
    RECEIVE_VAR_OR_OTHER = 1 << 9;
    /// 编译器传入 `ReflectStructArg*`（含 `ReflectStructDesc*` 与结构体/数组数据指针）。
    RECEIVE_STRUCT_DESC = 1 << 10;
}

define_abi_flags! {
    /// Command state flags (`CMD_INFO::m_wState` / `CT_*`, 2 bytes).
    pub struct CommandState(u16);
    NONE = 0;
    HIDDEN = 1 << 2;
    ERROR = 1 << 3;
    DISABLED_IN_RELEASE = 1 << 4;
    ALLOW_APPEND_NEW_ARG = 1 << 5;
    RETURN_ARRAY = 1 << 6;
    OBJECT_COPY = 1 << 7;
    OBJECT_FREE = 1 << 8;
    OBJECT_CONSTRUCT = 1 << 9;
    ASYNC = 1 << 10;
    FALLIBLE = 1 << 11;
    OS_WIN = 0x8000;
    OS_LINUX = 0x4000;
    OS_UNIX = 0x2000;
    OS_ANDROID = 0x1000;
    OS_ALL = 0xF000;
}

define_abi_flags! {
    /// Data type state flags (`LIB_DATA_TYPE_INFO::m_dwState` / `LDT_*`, 4 bytes).
    pub struct DataTypeState(u32);
    NONE = 0;
    HIDDEN = 1 << 0;
    ERROR = 1 << 1;
    EXTERNAL_EVENT = 1 << 3;
    MSG_FILTER_CONTROL = 1 << 5;
    WINDOW_UNIT = 1 << 6;
    CONTAINER = 1 << 7;
    TAB_UNIT = 1 << 8;
    FORCE_TAB_STOP = 1 << 13;
    FUNCTION_PROVIDER = 1 << 15;
    CANNOT_GET_FOCUS = 1 << 16;
    DEFAULT_NO_TAB_STOP = 1 << 17;
    EXTERNAL_COMPONENT = 1 << 21;
    ENUM = 1 << 22;
    NO_ELEMENT_TABLE = 1 << 23;
    HAS_PROPERTY_CONVERTER = 1 << 25;
    UNIVERSAL_UNIT = 1 << 27;
    OS_WIN = 0x8000_0000;
    OS_LINUX = 0x4000_0000;
    OS_UNIX = 0x2000_0000;
    OS_ANDROID = 0x1000_0000;
    OS_ALL = 0xF000_0000;
}

define_abi_flags! {
    /// Data type element state flags (`LIB_DATA_TYPE_ELEMENT::m_dwState` / `LES_*`, 4 bytes).
    pub struct ElementState(u32);
    NONE = 0;
    HAS_DEFAULT_VALUE = 1 << 0;
    HIDDEN = 1 << 1;
}

define_abi_enum! {
    /// Library constant kind (`LIB_CONST_INFO::m_shtType` / `CT_*`, 2 bytes).
    pub struct ConstType(i16);
    NULL = 0;
    NUM = 1;
    BOOL = 2;
    TEXT = 3;
}

define_abi_flags! {
    /// Support library state flags (`LIB_INFO::m_dwState` / `LBS_*`, 4 bytes).
    pub struct LibState(u32);
    NONE = 0;
    FUNC_NO_RUN_CODE = 1 << 2;
    NO_EDIT_INFO = 1 << 3;
    IS_DB_LIB = 1 << 5;
    HAS_SUPER_TEMPLATE = 1 << 6;
    LIB_INFO2 = 1 << 7;
    IDE_PLUGIN = 1 << 8;
    OS_WIN = 0x8000_0000;
    OS_LINUX = 0x4000_0000;
    OS_UNIX = 0x2000_0000;
    OS_ANDROID = 0x1000_0000;
    OS_ALL = 0xF000_0000;
}

define_abi_enum! {
    /// Unit interface query ID (`PFN_GET_INTERFACE` / `ITF_*`, 4 bytes).
    pub struct InterfaceId(i32);
    CREATE_UNIT = 1;
    PROPERTY_UPDATE_UI = 2;
    DLG_INIT_CUSTOMIZE_DATA = 3;
    NOTIFY_PROPERTY_CHANGED = 4;
    GET_ALL_PROPERTY_DATA = 5;
    GET_PROPERTY_DATA = 6;
    GET_ICON_PROPERTY_DATA = 7;
    IS_NEED_THIS_KEY = 8;
    LANG_CNV = 9;
    MSG_FILTER = 11;
    GET_NOTIFY_RECEIVER = 12;
}

define_abi_enum! {
    /// Component property kind (`UNIT_PROPERTY::m_shtType` / `UD_*`, 2 bytes).
    pub struct PropertyKind(i16);
    PICK_SPEC_INT = 1000;
    INT = 1001;
    DOUBLE = 1002;
    BOOL = 1003;
    DATE_TIME = 1004;
    TEXT = 1005;
    PICK_INT = 1006;
    PICK_TEXT = 1007;
    EDIT_PICK_TEXT = 1008;
    PIC = 1009;
    ICON = 1010;
    CURSOR = 1011;
    MUSIC = 1012;
    FONT = 1013;
    COLOR = 1014;
    COLOR_TRANS = 1015;
    FILE_NAME = 1016;
    COLOR_BACK = 1017;
    DATA_SOURCE = 1018;
    DATA_PROVIDER = 1019;
    DATA_COLUMN = 1020;
    QUERY_TEXT = 1021;
    QUERY_SQL = 1022;
    IMAGE_LIST = 1023;
    CUSTOMIZE = 1024;
}

define_abi_flags! {
    /// Component property state flags (`UNIT_PROPERTY::m_wState` / `UW_*`, 2 bytes).
    pub struct PropertyState(u16);
    NONE = 0;
    HAS_INDENT = 1 << 0;
    GROUP_LINE = 1 << 1;
    READ_ONLY = 1 << 2;
    CANNOT_INIT = 1 << 3;
    HIDDEN = 1 << 4;
    OS_WINDOWS = 0x8000;
    FIXED_SLOT_MASK = 0xE000;
}

define_abi_flags! {
    /// Event state flags (`EVENT_INFO(2)::m_dwState` / `EV_*`, 4 bytes).
    pub struct EventState(u32);
    NONE = 0;
    HIDDEN = 1 << 0;
    KEY_EVENT = 1 << 2;
    RETURN_INT = 1 << 3;
    RETURN_BOOL = 1 << 4;
    OS_WINDOWS = 0x4000_0000;
    VERSION2 = 1 << 31;
}

define_abi_flags! {
    /// Event argument state flags (`EVENT_ARG_INFO(2)::m_dwState` / `EAS_*`, 4 bytes).
    pub struct EventArgState(u32);
    NONE = 0;
    BOOL = 1 << 0;
    BY_REF = 1 << 1;
}

define_abi_flags! {
    /// Language conversion callback flags (`PFN_CNV::dwState` / `CNV_*`, 4 bytes).
    pub struct LangCnvFlag(u32);
    NONE = 0;
    FONT_NAME = 1 << 0;
}

define_abi_enum! {
    /// Easy Language program execution mode (`PT_*`, 4 bytes).
    pub struct ProgramType(i32);
    EDIT_VER = 1;
    DEBUG_RUN_VER = 2;
    RELEASE_RUN_VER = 3;
}

define_abi_flags! {
    /// `EVENT_ARG_VALUE::m_dwState` / `EAV_*` (4 bytes).
    pub struct EventArgValueFlag(u32);
    NONE = 0;
    IS_POINTER = 1 << 0;
    IS_WIN_UNIT = 1 << 1;
}

define_abi_enum! {
    /// Cross-library standard JSON / ordered dictionary value kind (4 bytes).
    pub struct JsonKind(i32);
    NULL = 0;
    BOOL = 1;
    INT64 = 2;
    UINT64 = 3;
    DOUBLE = 4;
    STRING = 5;
    BYTES = 6;
    ARRAY = 7;
    OBJECT = 8;
}

#[inline]
pub const fn cmd_os(os: OsFlag) -> CommandState {
    CommandState((os.0 >> 16) as Word)
}

#[inline]
pub const fn prop_os(os: OsFlag) -> PropertyState {
    PropertyState((os.0 >> 16) as Word)
}

#[inline]
pub const fn event_os(os: OsFlag) -> EventState {
    EventState(os.0 >> 1)
}

#[inline]
pub const fn dt_os(os: OsFlag) -> DataTypeState {
    DataTypeState(os.0)
}

#[inline]
pub const fn lib_os(os: OsFlag) -> LibState {
    LibState(os.0)
}

/// Maps `PropertyKind` (`UD_BEGIN..=UD_END`) to its corresponding `DataType`.
#[inline]
pub const fn unit_property_data_type(kind: PropertyKind) -> DataType {
    if kind.0 < PropertyKind::PICK_SPEC_INT.0 || kind.0 > PropertyKind::CUSTOMIZE.0 {
        return SDT_NULL;
    }
    match kind {
        PropertyKind::PICK_SPEC_INT
        | PropertyKind::INT
        | PropertyKind::PICK_INT
        | PropertyKind::COLOR
        | PropertyKind::COLOR_TRANS
        | PropertyKind::COLOR_BACK => SDT_INT,
        PropertyKind::DOUBLE => SDT_DOUBLE,
        PropertyKind::BOOL => SDT_BOOL,
        PropertyKind::DATE_TIME => SDT_DATE_TIME,
        PropertyKind::TEXT
        | PropertyKind::PICK_TEXT
        | PropertyKind::EDIT_PICK_TEXT
        | PropertyKind::FILE_NAME
        | PropertyKind::DATA_SOURCE
        | PropertyKind::DATA_PROVIDER
        | PropertyKind::DATA_COLUMN
        | PropertyKind::QUERY_TEXT
        | PropertyKind::QUERY_SQL => SDT_TEXT,
        PropertyKind::FONT => FONT_DATA_TYPE,
        _ => SDT_BIN,
    }
}

#[inline]
pub const fn is_unit_text_property(kind: PropertyKind) -> bool {
    unit_property_data_type(kind) == SDT_TEXT
}

#[inline]
pub const fn is_unit_binary_property(kind: PropertyKind) -> bool {
    let dt = unit_property_data_type(kind);
    (dt == SDT_BIN || dt == FONT_DATA_TYPE) && kind.0 != PropertyKind::CURSOR.0
}
