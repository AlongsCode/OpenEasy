//! 易语言支持库（EDK）`no_std` C ABI 定义。
//! 与 `edk/include/edk/abi.hpp` 在 32 位（i686）和 64 位（x86_64 / LP64）保持布局一致，由编译期 `size_of` / `offset_of!` 约束。

#![no_std]
#![allow(clippy::missing_safety_doc)]

pub mod gui;

#[cfg(test)]
extern crate std;

use core::ffi::{c_char, c_void};
use core::mem::{offset_of, size_of};
use core::ops::{BitAnd, BitOr};

// ============================================================================
// 0. Primitive ABI Aliases
// ============================================================================

pub type DataType = u32;
pub type Dword = u32;
pub type Word = u16;
pub type Byte = u8;
/// Win32 `BOOL` (4-byte signed integer).
pub type Bool = i32;
/// Platform-width opaque handle (`HWND` / `HMENU` / `HGLOBAL` / `HICON`).
pub type Handle = *mut c_void;
/// Component handle (`HUNIT`, x86 = 4B / x64 = 8B).
pub type HUnit = usize;
/// Notification callback return value (`x86 = 4B / x64 = 8B`).
pub type NotifyRet = usize;
/// Notification callback parameter (`x86 = 4B / x64 = 8B`).
pub type NotifyParam = usize;

/// Losslessly converts a pointer to a `NotifyRet` / `NotifyParam`.
#[inline]
pub fn notify_ptr<T>(ptr: *const T) -> NotifyRet {
    ptr as usize
}

// ============================================================================
// 1. 协议枚举与位标志（repr(transparent) 固定宽度）
// ============================================================================

/// Helper macro defining an FFI-safe `#[repr(transparent)]` value wrapper.
macro_rules! define_abi_enum {
    ($(#[$meta:meta])* pub struct $name:ident($inner:ty); $($(#[$cmeta:meta])* $cname:ident = $val:expr;)*) => {
        $(#[$meta])*
        #[repr(transparent)]
        #[derive(Copy, Clone, Debug, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
        pub struct $name(pub $inner);

        impl $name {
            $($(#[$cmeta])* pub const $cname: Self = Self($val);)*

            #[inline]
            pub const fn raw(self) -> $inner {
                self.0
            }
        }
    };
}

/// Helper macro defining an FFI-safe `#[repr(transparent)]` bitmask wrapper.
macro_rules! define_abi_flags {
    ($(#[$meta:meta])* pub struct $name:ident($inner:ty); $($(#[$cmeta:meta])* $cname:ident = $val:expr;)*) => {
        $(#[$meta])*
        #[repr(transparent)]
        #[derive(Copy, Clone, Debug, Default, PartialEq, Eq, Hash)]
        pub struct $name(pub $inner);

        impl $name {
            $($(#[$cmeta])* pub const $cname: Self = Self($val);)*

            #[inline]
            pub const fn raw(self) -> $inner {
                self.0
            }

            #[inline]
            pub const fn bits(self) -> $inner {
                self.0
            }

            #[inline]
            pub const fn union(self, rhs: Self) -> Self {
                Self(self.0 | rhs.0)
            }

            #[inline]
            pub const fn intersection(self, rhs: Self) -> Self {
                Self(self.0 & rhs.0)
            }

            #[inline]
            pub const fn contains(self, flag: Self) -> bool {
                (self.0 & flag.0) == flag.0
            }

            #[inline]
            pub const fn intersects(self, flag: Self) -> bool {
                (self.0 & flag.0) != 0
            }
        }

        impl BitOr for $name {
            type Output = Self;
            #[inline]
            fn bitor(self, rhs: Self) -> Self {
                Self(self.0 | rhs.0)
            }
        }

        impl BitAnd for $name {
            type Output = Self;
            #[inline]
            fn bitand(self, rhs: Self) -> Self {
                Self(self.0 & rhs.0)
            }
        }
    };
}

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

/// Constructs a system data type ID (`SDT_*`).
#[inline]
pub const fn make_sdt(lo: Byte, hi: Byte) -> DataType {
    (0x8000u32 << 16) | ((hi as u32) << 8) | (lo as u32)
}

pub const SDT_NULL: DataType = 0;
pub const SDT_NONE: DataType = 0;
pub const SDT_ALL: DataType = make_sdt(0, 0);
pub const SDT_BYTE: DataType = make_sdt(1, 1);
pub const SDT_SHORT: DataType = make_sdt(1, 2);
pub const SDT_INT: DataType = make_sdt(1, 3);
pub const SDT_INT64: DataType = make_sdt(1, 4);
pub const SDT_FLOAT: DataType = make_sdt(1, 5);
pub const SDT_DOUBLE: DataType = make_sdt(1, 6);
pub const SDT_UINT32: DataType = make_sdt(1, 7);
pub const SDT_UINT64: DataType = make_sdt(1, 8);
pub const SDT_UINT16: DataType = make_sdt(1, 9);
pub const SDT_INT_PTR: DataType = make_sdt(1, 10);
pub const SDT_PTR: DataType = make_sdt(1, 11);
pub const SDT_BOOL: DataType = make_sdt(2, 0);
pub const SDT_DATE_TIME: DataType = make_sdt(3, 0);
pub const SDT_TEXT: DataType = make_sdt(4, 0);
pub const SDT_BIN: DataType = make_sdt(5, 0);
pub const SDT_SUB_PTR: DataType = make_sdt(6, 0);
pub const SDT_STATEMENT: DataType = make_sdt(8, 0);

pub const DT_IS_ARY: DataType = 0x2000_0000;
pub const DT_IS_VAR: DataType = 0x2000_0000;

/// Encodes a library-local 0-based type index into an Easy Language `DATA_TYPE`.
#[inline]
pub const fn local_type(zero_based_index: u16) -> DataType {
    (zero_based_index as DataType) + 1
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
    /// Broad data type classification (`DTT_*`, 4 bytes).
    pub struct DataTypeKind(i32);
    NULL = 0;
    SYSTEM = 1;
    USER = 2;
    LIBRARY = 3;
}

#[inline]
pub const fn get_data_type_kind(dt: DataType) -> DataTypeKind {
    if dt == 0 {
        return DataTypeKind::NULL;
    }
    let hi = dt & 0xC000_0000;
    if hi == 0x8000_0000 {
        DataTypeKind::SYSTEM
    } else if hi == 0x4000_0000 {
        DataTypeKind::USER
    } else {
        DataTypeKind::LIBRARY
    }
}

define_abi_enum! {
    /// Host-to-library notification codes (`NL_*`, 4 bytes).
    pub struct NotifyLib(i32);
    SYS_NOTIFY_FUNCTION = 1;
    FREE_LIB_DATA = 6;
    GET_COM_INTERFACE_IID = 8;
    CONVERT_UNIT_PROPERTY = 9;
    GET_CMD_FUNC_NAMES = 14;
    GET_NOTIFY_LIB_FUNC_NAME = 15;
    GET_DEPENDENT_LIBS = 16;
    UNLOAD_FROM_IDE = 17;
    IDE_READY = 18;
    RIGHT_POPUP_MENU_SHOW = 19;
    ADD_NEW_ELEMENT = 20;
    NAS_GET_HBITMAP = 1003;
    NAS_CREATE_CWND_OBJECT_FROM_HWND = 1007;
    NAS_DELETE_CWND_OBJECT = 1008;
    NAS_DETACH_CWND_OBJECT = 1009;
    NAS_GET_HWND_OF_CWND_OBJECT = 1010;
    NAS_ATTACH_CWND_OBJECT = 1011;
    NAS_GET_PIC_DATA_TYPE = 1030;
    NAS_DECODE_IMAGE_RGBA = 1031;
    NAS_FREE_DECODED_IMAGE = 1032;
    NAS_GET_JSON_VTABLE = 1035;
    NAS_GET_ATTR_SCHEMA = 1040;
    NAS_GET_ASYNC_VTABLE = 1045;
    NAS_GET_GUI_VTABLE = 1050;
    REGISTER_UNIVERSAL_WIDGETS = 1051;
    NAS_GET_PLATFORM_TABLE = 1055;
    REGISTER_SERVICES = 1056;
}

/// Notification result codes (`NR_*`, pointer-sized).
pub mod notify_result {
    use super::NotifyRet;
    pub const OK: NotifyRet = 0;
    pub const ERR: NotifyRet = !0usize;
    pub const DELAY_FREE: NotifyRet = 2015;
}

define_abi_enum! {
    /// Easy Language program execution mode (`PT_*`, 4 bytes).
    pub struct ProgramType(i32);
    EDIT_VER = 1;
    DEBUG_RUN_VER = 2;
    RELEASE_RUN_VER = 3;
}

define_abi_enum! {
    /// Library-to-host notification codes (`NES_*` / `NAS_*` / `NRS_*`, 4 bytes).
    pub struct NotifySys(i32);
    // NES_* (IDE only)
    NES_GET_MAIN_HWND = 1;
    NES_RUN_FUNC = 2;
    NES_PICK_IMAGE_INDEX_DLG = 7;
    // NAS_* (IDE & runtime)
    NAS_GET_APP_ICON = 1000;
    NAS_GET_FORM_OBJECT_MAP = 1001;
    NAS_GET_LIB_DATA_TYPE_INFO = 1002;
    NAS_GET_HBITMAP = 1003;
    NAS_GET_LANG_ID = 1004;
    NAS_GET_VER = 1005;
    NAS_GET_PATH = 1006;
    NAS_CREATE_CWND_OBJECT_FROM_HWND = 1007;
    NAS_DELETE_CWND_OBJECT = 1008;
    NAS_DETACH_CWND_OBJECT = 1009;
    NAS_GET_HWND_OF_CWND_OBJECT = 1010;
    NAS_ATTACH_CWND_OBJECT = 1011;
    NAS_REGISTER_IDLE_CALLBACK = 1012;
    NAS_UNREGISTER_IDLE_CALLBACK = 1013;
    NAS_IS_EWIN = 1014;
    NAS_GET_PIC_DATA_TYPE = 1030;
    NAS_DECODE_IMAGE_RGBA = 1031;
    NAS_FREE_DECODED_IMAGE = 1032;
    NAS_GET_JSON_VTABLE = 1035;
    NAS_GET_ATTR_SCHEMA = 1040;
    NAS_GET_ASYNC_VTABLE = 1045;
    NAS_GET_GUI_VTABLE = 1050;
    NAS_BROADCAST_UNIVERSAL_WIDGETS = 1051;
    NAS_REGISTER_UI_TIMER_HOST = 1052;
    NAS_GET_PLATFORM_TABLE = 1055;
    NAS_REGISTER_SERVICE = 1056;
    NAS_UNREGISTER_SERVICE = 1057;
    NAS_QUERY_SERVICE = 1058;
    // NRS_* (runtime)
    NRS_UNIT_DESTROIED = 2000;
    NRS_CONVERT_NUM_TO_INT = 2001;
    NRS_GET_CMD_LINE_STR = 2002;
    NRS_GET_EXE_PATH_STR = 2003;
    NRS_GET_EXE_NAME = 2004;
    NRS_LOAD_WINFORM = 2005;
    NRS_GET_UNIT_PTR = 2006;
    NRS_GET_AND_CHECK_UNIT_PTR = 2007;
    NRS_EVENT_NOTIFY = 2008;
    NRS_DO_EVENTS_DISABLE_EVENT = 2009;
    NRS_DO_EVENTS_ENABLE_EVENT = 2010;
    NRS_GET_FILE_OPEN_MODE = 2011;
    NRS_REGISTER_OPEN_FILE = 2012;
    NRS_UNREGISTER_OPEN_FILE = 2013;
    NRS_CLOSE_ALL_FILE = 2014;
    NRS_PLAY_MUSIC = 2015;
    NRS_STOP_PLAY = 2016;
    NRS_GET_EVENT_SOURCE_ID = 2017;
    NRS_DO_EVENTS = 2018;
    NRS_REGISTER_BACKPIC_CACHE = 2019;
    NRS_FREE_BACKPIC_CACHE = 2020;
    NRS_IS_BACKPIC_CACHE = 2021;
    NRS_GET_UNIT_DATA_TYPE = 2022;
    NRS_FREE_ARY = 2023;
    NRS_MALLOC = 2024;
    NRS_MFREE = 2025;
    NRS_MREALLOC = 2026;
    NRS_RUNTIME_ERR = 2027;
    NRS_EXIT_PROGRAM = 2028;
    NRS_GET_DATA_TYPE_KIND = 2029;
    NRS_GET_PRG_TYPE = 2030;
    NRS_EVENT_NOTIFY2 = 2031;
    NRS_GET_WINFORM_COUNT = 2032;
    NRS_GET_WINFORM_HWND = 2033;
    NRS_GET_BITMAP_DATA = 2034;
    NRS_FREE_COM_OBJECT = 2035;
    NRS_GET_COM_INTERFACE_IID = 2036;
    NRS_SET_MENU_CHANGED = 2037;
    NRS_GET_MENU_ITEM_INFO = 2038;
    NRS_CHK_TAB_VISIBLE = 2039;
    NRS_REFRESH_MENU = 2040;
}

define_abi_enum! {
    /// Unit additional notification codes (`NU_*`, 4 bytes).
    pub struct NotifyUnit(i32);
    GET_CREATE_SIZE_IN_DESIGNER = 0;
}

define_abi_enum! {
    /// `NAS_GET_PATH` kind (`dwParam1`, pointer-sized).
    pub struct NasPathKind(NotifyParam);
    SYSTEM_DIR = 1;
    SAMPLE_DIR = 1001;
    TOOLS_DIR = 1002;
    HELP_DIR = 1003;
    MODULE_DIR = 1004;
    LIB_DIR = 1005;
    SETUP_DIR = 1006;
    USER_EXE_DIR = 2001;
    USER_EXE_NAME = 2002;
}

define_abi_enum! {
    /// `NL_ADD_NEW_ELEMENT` kind (4 bytes).
    pub struct AddNewElementType(i32);
    NEW_VAR = 0;
    NEW_SUB = 1;
    NEW_CONST_RES = 2;
}

define_abi_enum! {
    /// `NL_ADD_NEW_ELEMENT` variable scope (4 bytes).
    pub struct NewVarExtentType(i32);
    GLOBAL_VAR = 0;
    MOD_VAR = 1;
    LOCAL_VAR = 2;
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

// ============================================================================
// 2. Constants & OS / Property Mapping Helpers
// ============================================================================

pub const LEGACY_LIB_FORMAT_VER: Dword = 2000_0101;
pub const LIB_FORMAT_VER: Dword = 2026_0101;
pub const OPENEASY_SYSTEM_MAJOR_VER: i32 = 6;
pub const OPENEASY_SYSTEM_MINOR_VER: i32 = 0;
pub const ERT_MAJOR_VER: i32 = 1;
pub const ERT_MINOR_VER: i32 = 0;

#[inline]
pub const fn is_legacy_lib_format_ver(ver: Dword) -> bool {
    ver != 0 && ver <= LEGACY_LIB_FORMAT_VER
}

#[inline]
pub const fn is_supported_lib_format_ver(ver: Dword) -> bool {
    ver == LEGACY_LIB_FORMAT_VER || ver == LIB_FORMAT_VER
}
pub const FUNC_NAME_GET_LIB_INFO: &[u8] = b"GetNewInf\0";
pub const CORE_LIBRARY_GUID: &[u8] = b"d09f2340818511d396f6aaf844c7e325\0";
pub const HOST_DESIGN_PROPERTY_COUNT: i32 = 8;
pub const DATA_TYPE_SYSTEM_MASK: DataType = 0x8000_0000;
pub const FONT_DATA_TYPE: DataType = (1 << 16) | 4;
pub const JSON_DATA_TYPE: DataType = (1 << 16) | 52;
pub const K_JSON_DATA_TYPE: DataType = JSON_DATA_TYPE;
pub const ERROR_INFO_DATA_TYPE: DataType = (1 << 16) | 53;
pub const K_ERROR_INFO_DATA_TYPE: DataType = ERROR_INFO_DATA_TYPE;
pub const TIMER_DATA_TYPE: DataType = (1 << 16) | 54;
pub const K_TIMER_DATA_TYPE: DataType = TIMER_DATA_TYPE;
pub const UI_TIMER_HOST_ABI_VERSION: u32 = 1;
pub const LIB_BITMAP_CX: i32 = 16;
pub const LIB_BITMAP_CY: i32 = 13;
pub const MAX_EVENT2_ARG_COUNT: usize = 12;
pub const JSON_ABI_VERSION: u32 = 1;
pub const K_JSON_ABI_VERSION: u32 = JSON_ABI_VERSION;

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

// ============================================================================
// 3. C ABI 结构体与联合体（x86 / x64 布局对齐 abi.hpp）
// ============================================================================

/// OLE Automation `DATE` wrapper (`SDT_DATE_TIME`, 8-byte IEEE 754 `f64`).
#[repr(transparent)]
#[derive(Copy, Clone, Debug, Default, PartialEq, PartialOrd)]
pub struct DateTime(pub f64);

/// Component identifier pair (`MUNIT`, 8 bytes).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct UnitRef {
    pub form_id: Dword,
    pub unit_id: Dword,
}

/// Alias matching `edk::abi::munit`.
pub type MUnit = UnitRef;

/// Evaluates a statement in its captured frame and writes the returned value's type.
pub type PfnStatementEval = unsafe extern "C" fn(*mut c_void, *mut DataType) -> i64;

/// Statement callback descriptor (`STATMENT_CALL_DATA`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct StatementCallData {
    /// Address of a `PfnStatementEval`.
    pub sub_code_adr: usize,
    /// Opaque capture frame, or zero for an expression without captures.
    pub sub_ebp: usize,
}

/// Value union inside `MDataInf` (x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub union MDataValue {
    pub byte_val: Byte,
    pub short_val: i16,
    pub int_val: i32,
    pub uint_val: u32,
    pub int64_val: i64,
    pub uint16_val: u16,
    pub uint64_val: u64,
    pub intptr_val: isize,
    pub uintptr_val: usize,
    pub float_val: f32,
    pub double_val: f64,
    pub date_val: f64,
    pub bool_val: Bool,
    pub text_ptr: *mut c_char,
    pub bin_ptr: *mut Byte,
    pub sub_code_adr: usize,
    pub statement: StatementCallData,
    pub unit: UnitRef,
    pub compound_data: *mut c_void,
    pub json_ptr: HJson,
    pub ary_data: *mut c_void,

    pub p_byte: *mut Byte,
    pub p_short: *mut i16,
    pub p_int: *mut i32,
    pub p_uint: *mut u32,
    pub p_int64: *mut i64,
    pub p_uint16: *mut u16,
    pub p_uint64: *mut u64,
    pub p_intptr: *mut isize,
    pub p_uintptr: *mut usize,
    pub p_float: *mut f32,
    pub p_double: *mut f64,
    pub p_date: *mut f64,
    pub p_bool: *mut Bool,
    pub pp_text: *mut *mut c_char,
    pub pp_bin: *mut *mut Byte,
    pub p_sub_code_adr: *mut usize,
    pub p_statement: *mut StatementCallData,
    pub p_unit: *mut UnitRef,
    pub pp_compound_data: *mut *mut c_void,
    pub pp_json: *mut HJson,
    pub pp_ary_data: *mut *mut c_void,
}

impl Default for MDataValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            statement: StatementCallData {
                sub_code_adr: 0,
                sub_ebp: 0,
            },
        }
    }
}

/// Easy Language runtime parameter / return value slot (`MDATA_INF`).
///
/// Packed to 1-byte alignment to match `#pragma pack(push, 1)` in `abi.hpp`:
/// x86 = 12 bytes (`dt_data_type` at `+8`), x64 = 20 bytes (`dt_data_type` at `+16`).
#[repr(C, packed(1))]
#[derive(Copy, Clone)]
pub struct MDataInf {
    pub value: MDataValue,
    pub dt_data_type: DataType,
}

impl Default for MDataInf {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl MDataInf {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            value: MDataValue::zeroed(),
            dt_data_type: SDT_NULL,
        }
    }
}

/// Command parameter descriptor (`ARG_INFO`, x86 = 24B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct ArgInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub bitmap_index: i16,
    pub bitmap_count: i16,
    pub data_type: DataType,
    pub default_value: isize,
    pub state: ArgState,
}
unsafe impl Sync for ArgInfo {}

/// Command metadata descriptor (`CMD_INFO`, x86 = 36B / x64 = 56B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct CmdInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub category: i16,
    pub state: CommandState,
    pub ret_val_type: DataType,
    pub reserved: Word,
    pub user_level: CommandLevel,
    pub bitmap_index: i16,
    pub bitmap_count: i16,
    pub arg_count: i32,
    pub begin_arg_info: *const ArgInfo,
}
unsafe impl Sync for CmdInfo {}

impl CmdInfo {
    #[inline]
    pub const fn is_hidden(&self) -> bool {
        self.state.intersects(CommandState::HIDDEN)
    }
    #[inline]
    pub const fn is_error(&self) -> bool {
        self.state.intersects(CommandState::ERROR)
    }
    #[inline]
    pub const fn is_disabled_in_release(&self) -> bool {
        self.state.intersects(CommandState::DISABLED_IN_RELEASE)
    }
    #[inline]
    pub const fn returns_array(&self) -> bool {
        self.state.intersects(CommandState::RETURN_ARRAY)
    }
    #[inline]
    pub const fn accepts_extra_arguments(&self) -> bool {
        self.state.intersects(CommandState::ALLOW_APPEND_NEW_ARG)
    }
}

/// Struct / enum element descriptor (`LIB_DATA_TYPE_ELEMENT`, x86 = 28B / x64 = 56B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibDataTypeElement {
    pub data_type: DataType,
    pub ary_spec: *const Byte,
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub state: ElementState,
    pub default_value: isize,
}
unsafe impl Sync for LibDataTypeElement {}

/// Component property descriptor (`UNIT_PROPERTY`, x86 = 20B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct UnitProperty {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub kind: PropertyKind,
    pub state: PropertyState,
    pub pick_str: *const c_char,
}
unsafe impl Sync for UnitProperty {}

/// Binary payload variant inside `UnitPropertyValue`.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct UnitPropertyBinary {
    pub data: *mut Byte,
    pub data_size: i32,
}

/// Component property value union (`UNIT_PROPERTY_VALUE`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub union UnitPropertyValue {
    pub int_val: i32,
    pub double_val: f64,
    pub bool_val: Bool,
    pub date_time: f64,
    pub color: u32,
    pub text: *mut c_char,
    pub file_name: *mut c_char,
    pub data: UnitPropertyBinary,
}

impl Default for UnitPropertyValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl UnitPropertyValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            data: UnitPropertyBinary {
                data: core::ptr::null_mut(),
                data_size: 0,
            },
        }
    }
}

/// Legacy v1 event argument descriptor (`EVENT_ARG_INFO`, x86 = 12B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventArgState,
}
unsafe impl Sync for EventArgInfo {}

/// Legacy v1 event descriptor (`EVENT_INFO`, x86 = 20B / x64 = 32B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventInfo {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventState,
    pub arg_count: i32,
    pub event_arg_info: *const EventArgInfo,
}
unsafe impl Sync for EventInfo {}

/// Event v2 argument descriptor (`EVENT_ARG_INFO2`, x86 = 16B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgInfo2 {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventArgState,
    pub data_type: DataType,
}
unsafe impl Sync for EventArgInfo2 {}

/// Event v2 descriptor (`EVENT_INFO2`, x86 = 24B / x64 = 40B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventInfo2 {
    pub name: *const c_char,
    pub explain: *const c_char,
    pub state: EventState,
    pub arg_count: i32,
    pub event_arg_info: *const EventArgInfo2,
    pub ret_data_type: DataType,
}
unsafe impl Sync for EventInfo2 {}

// ============================================================================
// 4. Function Pointer Types (`extern "system"` = stdcall, `extern "C"` = cdecl)
// ============================================================================

pub type PfnGetLibInfo = unsafe extern "system" fn() -> *const LibInfo;
pub type PfnInterface = unsafe extern "system" fn();
pub type PfnGetInterface = unsafe extern "system" fn(interface_no: InterfaceId) -> Option<PfnInterface>;
pub type PfnExecuteCmd =
    unsafe extern "C" fn(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf);
pub type PfnNotifyLib =
    unsafe extern "system" fn(msg: NotifyLib, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnNotifySys =
    unsafe extern "system" fn(msg: NotifySys, param1: NotifyParam, param2: NotifyParam) -> NotifyRet;
pub type PfnOnNotifyUnit = unsafe extern "system" fn(
    msg: NotifyUnit,
    param1: NotifyParam,
    param2: NotifyParam,
) -> NotifyRet;
pub type PfnRunAddIn = unsafe extern "system" fn(addin_fn_index: i32) -> i32;
pub type PfnSuperTpl = unsafe extern "system" fn(template_index: i32) -> i32;
pub type PfnCnv = unsafe extern "system" fn(ps: *mut c_char, state: Dword, param: isize);
pub type PfnLangCnv = unsafe extern "system" fn(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle;

pub type PfnCreateUnit = unsafe extern "system" fn(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit;

pub type PfnPropertyUpdateUi =
    unsafe extern "system" fn(h_unit: HUnit, property_index: i32) -> Bool;
pub type PfnDlgInitCustomizeData = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    modified: *mut Bool,
    result_extra_data: *mut c_void,
) -> Bool;
pub type PfnNotifyPropertyChanged = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut c_char,
) -> Bool;
pub type PfnGetAllPropertyData = unsafe extern "system" fn(h_unit: HUnit) -> Handle;
pub type PfnGetPropertyData = unsafe extern "system" fn(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool;
pub type PfnGetIconPropertyData =
    unsafe extern "system" fn(all_data: *mut Byte, all_data_size: i32) -> Handle;
pub type PfnIsNeedThisKey = unsafe extern "system" fn(h_unit: HUnit, key: Word) -> Bool;
pub type PfnMessageFilter = unsafe extern "system" fn(msg: *mut c_void) -> Bool;

// ============================================================================
// 5. Top-Level Metadata, Event, Image & JSON C-ABI Structs
// ============================================================================

/// Data type descriptor (`LIB_DATA_TYPE_INFO`, x86 = 56B / x64 = 104B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibDataTypeInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub cmd_count: i32,
    pub cmds_index: *const i32,
    pub state: DataTypeState,
    pub unit_bmp_id: Dword,
    pub event_count: i32,
    pub event_begin: *const EventInfo2,
    pub property_count: i32,
    pub property_begin: *const UnitProperty,
    pub get_interface: Option<PfnGetInterface>,
    pub element_count: i32,
    pub element_begin: *const LibDataTypeElement,
}
unsafe impl Sync for LibDataTypeInfo {}

/// Library constant descriptor (`LIB_CONST_INFO`, x86 = 32B / x64 = 48B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibConstInfo {
    pub name: *const c_char,
    pub eg_name: *const c_char,
    pub explain: *const c_char,
    pub layout: i16,
    pub const_type: ConstType,
    pub text: *const c_char,
    pub value: f64,
}
unsafe impl Sync for LibConstInfo {}

/// Root support library descriptor returned by `GetNewInf` (`LIB_INFO`, x86 = 144B / x64 = 264B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibInfo {
    pub lib_format_ver: Dword,
    pub guid: *const c_char,
    pub major_version: i32,
    pub minor_version: i32,
    pub build_number: i32,
    pub rq_sys_major_ver: i32,
    pub rq_sys_minor_ver: i32,
    pub rq_sys_krnl_lib_major_ver: i32,
    pub rq_sys_krnl_lib_minor_ver: i32,
    pub name: *const c_char,
    pub language: Lang,
    pub explain: *const c_char,
    pub state: LibState,
    pub author: *const c_char,
    pub zip_code: *const c_char,
    pub address: *const c_char,
    pub photo: *const c_char,
    pub fax: *const c_char,
    pub email: *const c_char,
    pub home_page: *const c_char,
    pub other: *const c_char,
    pub data_type_count: i32,
    pub data_type: *const LibDataTypeInfo,
    pub category_count: i32,
    pub category: *const c_char,
    pub cmd_count: i32,
    pub begin_cmd_info: *const CmdInfo,
    pub cmds_func: *const PfnExecuteCmd,
    pub run_addin_fn: Option<PfnRunAddIn>,
    pub addin_fn_info: *const c_char,
    pub notify: Option<PfnNotifyLib>,
    pub super_template: Option<PfnSuperTpl>,
    pub super_template_info: *const c_char,
    pub lib_const_count: i32,
    pub lib_const: *const LibConstInfo,
    pub depend_files: *const c_char,
}
unsafe impl Sync for LibInfo {}

/// Extended library descriptor (`LIB_INFO2`, x86 = 160B / x64 = 296B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct LibInfo2 {
    pub inf_lib: LibInfo,
    pub hardware_code: *const c_char,
    pub buying_tips: *const c_char,
    pub buying_url: *const c_char,
    pub license_to_user_name: *const c_char,
}
unsafe impl Sync for LibInfo2 {}

/// Raw byte buffer pair (`MDATA`, x86 = 8B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct MData {
    pub data: *mut Byte,
    pub data_size: i32,
}

/// Legacy v1 event notification payload (`EVENT_NOTIFY`, 44 bytes).
#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct EventNotify {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub event_index: i32,
    pub arg_count: i32,
    pub arg_value: [i32; 5],
    pub has_ret_val: Bool,
    pub ret_val: i32,
}

impl EventNotify {
    #[inline]
    pub const fn new(form_id: Dword, unit_id: Dword, event_index: i32) -> Self {
        Self {
            form_id,
            unit_id,
            event_index,
            arg_count: 0,
            arg_value: [0; 5],
            has_ret_val: 0,
            ret_val: 0,
        }
    }
}

/// Event v2 argument slot (`EVENT_ARG_VALUE`, x86 = 16B / x64 = 24B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventArgValue {
    pub inf: MDataInf,
    pub state: EventArgValueFlag,
}

impl Default for EventArgValue {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl EventArgValue {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            inf: MDataInf::zeroed(),
            state: EventArgValueFlag::NONE,
        }
    }
}

/// Event v2 notification payload (`EVENT_NOTIFY2`, x86 = 224B / x64 = 328B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct EventNotify2 {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub event_index: i32,
    pub arg_count: i32,
    pub args: [EventArgValue; MAX_EVENT2_ARG_COUNT],
    pub has_ret_val: Bool,
    pub ret_data: MDataInf,
}

impl Default for EventNotify2 {
    #[inline]
    fn default() -> Self {
        Self::new(0, 0, 0)
    }
}

impl EventNotify2 {
    #[inline]
    pub const fn new(form_id: Dword, unit_id: Dword, event_index: i32) -> Self {
        Self {
            form_id,
            unit_id,
            event_index,
            arg_count: 0,
            args: [EventArgValue::zeroed(); MAX_EVENT2_ARG_COUNT],
            has_ret_val: 0,
            ret_data: MDataInf::zeroed(),
        }
    }
}

/// Cross-platform image decode request (`image_decode_request`, x86 = 12B / x64 = 16B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct ImageDecodeRequest {
    pub data: *const u8,
    pub size: u32,
    pub desired_icon_size: i32,
}

/// Cross-platform decoded RGBA image buffer (`decoded_image_rgba`, x86 = 24B / x64 = 32B).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct DecodedImageRgba {
    pub rgba: *mut u8,
    pub width: u32,
    pub height: u32,
    pub format: i32,
    pub has_alpha: u8,
    pub reserved: [u8; 3],
    pub hotspot_x: u16,
    pub hotspot_y: u16,
}

impl Default for DecodedImageRgba {
    #[inline]
    fn default() -> Self {
        Self::zeroed()
    }
}

impl DecodedImageRgba {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            rgba: core::ptr::null_mut(),
            width: 0,
            height: 0,
            format: 0,
            has_alpha: 0,
            reserved: [0; 3],
            hotspot_x: 0,
            hotspot_y: 0,
        }
    }
}

/// Cross-library standard JSON handle header.
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonHandle {
    pub vtable: *const JsonVTable,
}

/// Single-element compound storage box for core library `JSON` (`json_box`).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonBox {
    pub handle: *mut JsonHandle,
}

/// Strongly-typed handle to a host-allocated core library `JSON` box (`hjson_t`).
pub type HJson = *mut JsonBox;

pub type PfnJsonSink =
    unsafe extern "C" fn(data: *const c_char, size: usize, ctx: *mut c_void);

/// Cross-library standard JSON vtable (`json_vtable`).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct JsonVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub create_null: unsafe extern "C" fn() -> *mut JsonHandle,
    pub retain: unsafe extern "C" fn(h: *mut JsonHandle) -> *mut JsonHandle,
    pub release: unsafe extern "C" fn(h: *mut JsonHandle),
    pub deep_clone: unsafe extern "C" fn(h: *const JsonHandle) -> *mut JsonHandle,
    pub detach: unsafe extern "C" fn(h: *mut JsonHandle) -> *mut JsonHandle,
    pub kind: unsafe extern "C" fn(h: *const JsonHandle) -> JsonKind,
    pub size: unsafe extern "C" fn(h: *const JsonHandle) -> usize,
    pub equals: unsafe extern "C" fn(a: *const JsonHandle, b: *const JsonHandle) -> Bool,
    pub parse: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
        err_cb: Option<PfnJsonSink>,
        err_ctx: *mut c_void,
    ) -> Bool,
    pub stringify: unsafe extern "C" fn(
        h: *const JsonHandle,
        indent: i32,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub set_null: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub set_bool: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: Bool),
    pub set_i64: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: i64),
    pub set_u64: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: u64),
    pub set_double: unsafe extern "C" fn(slot: *mut *mut JsonHandle, v: f64),
    pub set_string:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, utf8: *const c_char, len: usize),
    pub set_bytes:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, data: *const Byte, len: usize),
    pub set_empty_array: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub set_empty_object: unsafe extern "C" fn(slot: *mut *mut JsonHandle),
    pub get_bool: unsafe extern "C" fn(h: *const JsonHandle, out: *mut Bool) -> Bool,
    pub get_i64: unsafe extern "C" fn(h: *const JsonHandle, out: *mut i64) -> Bool,
    pub get_u64: unsafe extern "C" fn(h: *const JsonHandle, out: *mut u64) -> Bool,
    pub get_double: unsafe extern "C" fn(h: *const JsonHandle, out: *mut f64) -> Bool,
    pub get_string: unsafe extern "C" fn(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub get_bytes: unsafe extern "C" fn(
        h: *const JsonHandle,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub obj_has:
        unsafe extern "C" fn(h: *const JsonHandle, key: *const c_char, klen: usize) -> Bool,
    pub obj_get: unsafe extern "C" fn(
        h: *const JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> *const JsonHandle,
    pub obj_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub obj_remove: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        key: *const c_char,
        klen: usize,
    ) -> Bool,
    pub obj_key_at: unsafe extern "C" fn(
        h: *const JsonHandle,
        index: usize,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool,
    pub obj_val_at:
        unsafe extern "C" fn(h: *const JsonHandle, index: usize) -> *const JsonHandle,
    pub obj_merge: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        src: *const JsonHandle,
        overwrite: Bool,
    ) -> Bool,
    pub arr_get:
        unsafe extern "C" fn(h: *const JsonHandle, index: usize) -> *const JsonHandle,
    pub arr_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub arr_push:
        unsafe extern "C" fn(slot: *mut *mut JsonHandle, val: *const JsonHandle) -> Bool,
    pub arr_insert: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        index: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub arr_remove: unsafe extern "C" fn(slot: *mut *mut JsonHandle, index: usize) -> Bool,
    pub path_get: unsafe extern "C" fn(
        h: *const JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> *const JsonHandle,
    pub path_set: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
        val: *const JsonHandle,
    ) -> Bool,
    pub path_remove: unsafe extern "C" fn(
        slot: *mut *mut JsonHandle,
        path: *const c_char,
        plen: usize,
    ) -> Bool,
}

// ============================================================================
// 6. Compile-Time Layout Verification (Exact Mirror of abi.hpp static_asserts)
// ============================================================================

const _: () = {
    assert!(size_of::<Handle>() == size_of::<*const c_void>());
    assert!(size_of::<HUnit>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyRet>() == size_of::<*const c_void>());
    assert!(size_of::<NotifyParam>() == size_of::<*const c_void>());
    assert!(size_of::<Lang>() == 4);
    assert!(size_of::<OsFlag>() == 4);
    assert!(size_of::<CommandLevel>() == 2);
    assert!(size_of::<ArgState>() == 4);
    assert!(size_of::<CommandState>() == 2);
    assert!(size_of::<DataTypeState>() == 4);
    assert!(size_of::<ElementState>() == 4);
    assert!(size_of::<ConstType>() == 2);
    assert!(size_of::<LibState>() == 4);
    assert!(size_of::<InterfaceId>() == 4);
    assert!(size_of::<PropertyKind>() == 2);
    assert!(size_of::<PropertyState>() == 2);
    assert!(size_of::<EventState>() == 4);
    assert!(size_of::<EventArgState>() == 4);
    assert!(size_of::<LangCnvFlag>() == 4);
    assert!(size_of::<DataTypeKind>() == 4);
    assert!(size_of::<NotifyLib>() == 4);
    assert!(size_of::<ProgramType>() == 4);
    assert!(size_of::<NotifySys>() == 4);
    assert!(size_of::<NotifyUnit>() == 4);
    assert!(size_of::<NasPathKind>() == size_of::<NotifyParam>());
    assert!(size_of::<AddNewElementType>() == 4);
    assert!(size_of::<NewVarExtentType>() == 4);
    assert!(size_of::<EventArgValueFlag>() == 4);
    assert!(size_of::<JsonKind>() == 4);
    assert!(size_of::<DateTime>() == 8);
    assert!(JSON_DATA_TYPE == 0x0001_0034);
    assert!(K_JSON_DATA_TYPE == 0x0001_0034);
    assert!(JSON_ABI_VERSION == 1);
    assert!(K_JSON_ABI_VERSION == 1);
    assert!(size_of::<JsonHandle>() == size_of::<*const c_void>());
    assert!(size_of::<JsonBox>() == size_of::<*mut JsonHandle>());
    assert!(offset_of!(JsonBox, handle) == 0);
    assert!(offset_of!(JsonVTable, abi_version) == 0);
    assert!(offset_of!(JsonVTable, struct_size) == 4);
    assert!(offset_of!(JsonVTable, create_null) == 8);
    assert!(size_of::<JsonVTable>() == 8 + 40 * size_of::<*const c_void>());
    assert!(offset_of!(JsonVTable, path_remove) == 8 + 39 * size_of::<*const c_void>());
};

#[cfg(target_pointer_width = "32")]
const _: () = {
    assert!(size_of::<UnitRef>() == 8);
    assert!(size_of::<StatementCallData>() == 8);
    assert!(size_of::<MDataInf>() == 12);
    assert!(offset_of!(MDataInf, dt_data_type) == 8);
    assert!(size_of::<LibInfo>() == 144);
    assert!(size_of::<LibInfo2>() == 160);
    assert!(offset_of!(LibInfo, guid) == 0x04);
    assert!(offset_of!(LibInfo, name) == 0x24);
    assert!(offset_of!(LibInfo, language) == 0x28);
    assert!(offset_of!(LibInfo, state) == 0x30);
    assert!(offset_of!(LibInfo, data_type_count) == 0x54);
    assert!(offset_of!(LibInfo, data_type) == 0x58);
    assert!(offset_of!(LibInfo, cmd_count) == 0x64);
    assert!(offset_of!(LibInfo, cmds_func) == 0x6C);
    assert!(offset_of!(LibInfo, notify) == 0x78);
    assert!(size_of::<LibDataTypeInfo>() == 56);
    assert!(offset_of!(LibDataTypeInfo, state) == 0x14);
    assert!(offset_of!(LibDataTypeInfo, get_interface) == 0x2C);
    assert!(size_of::<LibDataTypeElement>() == 28);
    assert!(offset_of!(LibDataTypeElement, state) == 0x14);
    assert!(size_of::<UnitProperty>() == 20);
    assert!(offset_of!(UnitProperty, state) == 0x0E);
    assert!(size_of::<UnitPropertyValue>() == 8);
    assert!(size_of::<CmdInfo>() == 36);
    assert!(offset_of!(CmdInfo, state) == 0x0E);
    assert!(size_of::<ArgInfo>() == 24);
    assert!(offset_of!(ArgInfo, state) == 0x14);
    assert!(size_of::<EventArgInfo>() == 12);
    assert!(offset_of!(EventArgInfo, state) == 0x08);
    assert!(size_of::<EventInfo>() == 20);
    assert!(offset_of!(EventInfo, state) == 0x08);
    assert!(size_of::<EventArgInfo2>() == 16);
    assert!(offset_of!(EventArgInfo2, state) == 0x08);
    assert!(size_of::<EventInfo2>() == 24);
    assert!(offset_of!(EventInfo2, state) == 0x08);
    // MSVC x86 aligns f64 to 8 bytes (32B); System V i386 aligns f64 to 4 bytes (28B).
    #[cfg(target_env = "msvc")]
    assert!(size_of::<LibConstInfo>() == 32);
    assert!(size_of::<MData>() == 8);
    assert!(size_of::<EventNotify>() == 44);
    assert!(size_of::<EventArgValue>() == 16);
    assert!(offset_of!(EventArgValue, state) == 0x0C);
    assert!(size_of::<EventNotify2>() == 224);
    assert!(size_of::<ImageDecodeRequest>() == 12);
    assert!(size_of::<DecodedImageRgba>() == 24);
    assert!(size_of::<JsonHandle>() == 4);
    assert!(size_of::<JsonBox>() == 4);
    assert!(size_of::<JsonVTable>() == 168);
    assert!(offset_of!(JsonVTable, path_remove) == 164);
};

#[cfg(target_pointer_width = "64")]
const _: () = {
    assert!(size_of::<UnitRef>() == 8);
    assert!(size_of::<StatementCallData>() == 16);
    assert!(size_of::<MDataInf>() == 20);
    assert!(offset_of!(MDataInf, dt_data_type) == 16);
    assert!(size_of::<LibInfo>() == 264);
    assert!(size_of::<LibInfo2>() == 296);
    assert!(offset_of!(LibInfo, guid) == 0x08);
    assert!(offset_of!(LibInfo, name) == 0x30);
    assert!(offset_of!(LibInfo, language) == 0x38);
    assert!(offset_of!(LibInfo, state) == 0x48);
    assert!(offset_of!(LibInfo, data_type_count) == 0x90);
    assert!(offset_of!(LibInfo, data_type) == 0x98);
    assert!(offset_of!(LibInfo, cmd_count) == 0xB0);
    assert!(offset_of!(LibInfo, cmds_func) == 0xC0);
    assert!(offset_of!(LibInfo, notify) == 0xD8);
    assert!(size_of::<LibDataTypeInfo>() == 104);
    assert!(offset_of!(LibDataTypeInfo, state) == 0x28);
    assert!(offset_of!(LibDataTypeInfo, get_interface) == 0x50);
    assert!(size_of::<LibDataTypeElement>() == 56);
    assert!(offset_of!(LibDataTypeElement, state) == 0x28);
    assert!(size_of::<UnitProperty>() == 40);
    assert!(offset_of!(UnitProperty, state) == 0x1A);
    assert!(size_of::<UnitPropertyValue>() == 16);
    assert!(size_of::<CmdInfo>() == 56);
    assert!(offset_of!(CmdInfo, state) == 0x1A);
    assert!(size_of::<ArgInfo>() == 40);
    assert!(offset_of!(ArgInfo, state) == 0x20);
    assert!(size_of::<EventArgInfo>() == 24);
    assert!(offset_of!(EventArgInfo, state) == 0x10);
    assert!(size_of::<EventInfo>() == 32);
    assert!(offset_of!(EventInfo, state) == 0x10);
    assert!(size_of::<EventArgInfo2>() == 24);
    assert!(offset_of!(EventArgInfo2, state) == 0x10);
    assert!(size_of::<EventInfo2>() == 40);
    assert!(offset_of!(EventInfo2, state) == 0x10);
    assert!(size_of::<LibConstInfo>() == 48);
    assert!(size_of::<MData>() == 16);
    assert!(size_of::<EventNotify>() == 44);
    assert!(size_of::<EventArgValue>() == 24);
    assert!(offset_of!(EventArgValue, state) == 0x14);
    assert!(size_of::<EventNotify2>() == 328);
    assert!(size_of::<ImageDecodeRequest>() == 16);
    assert!(size_of::<DecodedImageRgba>() == 32);
    assert!(size_of::<JsonHandle>() == 8);
    assert!(size_of::<JsonBox>() == 8);
    assert!(size_of::<JsonVTable>() == 328);
    assert!(offset_of!(JsonVTable, path_remove) == 320);
};

// ============================================================================
// 6b. 静态反射结构体描述符 C-ABI（对齐 edk/include/edk/reflect.hpp）
// ============================================================================

pub const REFLECT_ABI_VERSION_V1: u32 = 1;
pub const REFLECT_ABI_VERSION: u32 = 2;

pub mod reflect_type {
    pub const VOID: u8      = 0;
    pub const BYTE: u8      = 1;
    pub const SHORT: u8     = 2;
    pub const UINT16: u8    = 3;
    pub const INT: u8       = 4;
    pub const UINT32: u8    = 5;
    pub const INT64: u8     = 6;
    pub const UINT64: u8    = 7;
    pub const INT_PTR: u8   = 8;
    pub const UINT_PTR: u8  = 9;
    pub const FLOAT: u8     = 10;
    pub const DOUBLE: u8    = 11;
    pub const BOOL: u8      = 12;
    pub const DATE_TIME: u8 = 13;
    pub const TEXT: u8      = 14;
    pub const BIN: u8       = 15;
    pub const JSON: u8      = 16;
    pub const STRUCT: u8    = 17;
}

pub mod reflect_field_flag {
    pub const NONE: u32        = 0;
    pub const IGNORE_JSON: u32 = 1 << 0;
    pub const OMIT_EMPTY: u32  = 1 << 1;
    pub const REQUIRED: u32    = 1 << 2;
    pub const READ_ONLY: u32   = 1 << 3;
    pub const IS_ARRAY: u32    = 1 << 4;
    pub const BY_REF: u32      = 1 << 5;
}

pub mod reflect_struct_arg_flag {
    pub const NONE: u32     = 0;
    pub const BY_REF: u32   = 1 << 0;
    pub const IS_ARRAY: u32 = 1 << 1;
}

pub type PfnStructSlot = unsafe extern "C" fn(slot: *mut *mut c_void);

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectAttrKv {
    pub name_utf8: *const c_char,
    pub value_utf8: *const c_char,
}

unsafe impl Sync for ReflectAttrKv {}

pub const REFLECT_FIELD_DESC_V1_SIZE: usize = 3 * size_of::<*const c_void>() + 16;
pub const REFLECT_STRUCT_DESC_V1_SIZE: usize = 4 * size_of::<*const c_void>() + 24;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectFieldDesc {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub json_name_utf8: *const c_char,
    pub sub_desc: *const ReflectStructDesc,
    pub offset: u32,
    pub elem_size: u32,
    pub flags: u32,
    pub type_kind: u8,
    pub array_dims: u8,
    pub reserved: u16,
    // ---- v2 fields ----
    pub attrs: *const ReflectAttrKv,
    pub attr_count: u32,
    pub reserved2: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectStructDesc {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub fields: *const ReflectFieldDesc,
    pub new_fn: Option<PfnStructSlot>,
    pub release_fn: Option<PfnStructSlot>,
    pub abi_version: u32,
    pub struct_size: u32,
    pub type_id: u32,
    pub byte_size: u32,
    pub field_count: u32,
    pub flags: u32,
    // ---- v2 fields ----
    pub attrs: *const ReflectAttrKv,
    pub attr_count: u32,
    pub field_size: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ReflectStructArg {
    pub desc: *const ReflectStructDesc,
    pub data: *mut c_void,
    pub abi_version: u32,
    pub struct_size: u32,
    pub type_id: u32,
    pub flags: u32,
}

const _: () = {
    assert!(size_of::<ReflectAttrKv>() == 2 * size_of::<*const c_void>());
    assert!(size_of::<ReflectFieldDesc>() == 4 * size_of::<*const c_void>() + 24);
    assert!(size_of::<ReflectStructDesc>() == 5 * size_of::<*const c_void>() + 32);
    assert!(size_of::<ReflectStructArg>() == 2 * size_of::<*const c_void>() + 16);
    assert!(offset_of!(ReflectFieldDesc, attrs) == REFLECT_FIELD_DESC_V1_SIZE);
    assert!(offset_of!(ReflectStructDesc, attrs) == REFLECT_STRUCT_DESC_V1_SIZE);
};

// ============================================================================
// 6c. Extension Attribute Schema & Declarative Hook C-ABI (mirrors edk/include/edk/attributes.hpp)
// ============================================================================

pub const ATTR_SCHEMA_ABI_VERSION_V1: u32 = 1;
pub const ATTR_SCHEMA_ABI_VERSION: u32 = 2;
pub const NO_HOOK_CMD_SLOT: i32 = -1;

pub mod attr_hook_flags {
    pub const NONE: u32             = 0;
    pub const STARTUP_REGISTER: u32 = 1 << 0;
    pub const ALLOW_ASYNC: u32      = 1 << 1;
    pub const ALLOW_FALLIBLE: u32   = 1 << 2;
    pub const COLLECT_STRUCT: u32   = 1 << 3;
    pub const PASS_OWNER_ATTRS: u32 = 1 << 4;
}

pub mod attr_target_mask {
    pub const NONE: u32         = 0;
    pub const ASSEMBLY: u32     = 1 << 0;
    pub const CLASS: u32        = 1 << 1;
    pub const HANDLER: u32      = 1 << 2;
    pub const PARAM: u32        = 1 << 3;
    pub const LOCAL: u32        = 1 << 4;
    pub const ASSEMBLY_VAR: u32 = 1 << 5;
    pub const GLOBAL: u32       = 1 << 6;
    pub const DATA_TYPE: u32    = 1 << 7;
    pub const MEMBER: u32       = 1 << 8;
    pub const DLL_COMMAND: u32  = 1 << 9;
    pub const DLL_PARAM: u32    = 1 << 10;
    pub const ALL: u32          = 0x7FF;
}

pub mod attr_value_kind {
    pub const NONE: u8       = 0;
    pub const BOOL: u8       = 1;
    pub const STRING: u8     = 2;
    pub const INT: u8        = 3;
    pub const ENUM: u8       = 4;
    pub const ROUTE_PATH: u8 = 5;
    pub const RANGE: u8      = 6;
}

pub mod attr_origin {
    pub const SYSTEM_BUILTIN: u8    = 0;
    pub const LIBRARY_EXTENSION: u8 = 1;
}

pub mod attr_schema_flags {
    pub const NONE: u16       = 0;
    pub const REPEATABLE: u16 = 1 << 0;
    pub const REQUIRED: u16   = 1 << 1;
    pub const POSITIVE: u16   = 1 << 2;
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrSchemaItem {
    // ---- v1 fields ----
    pub name_utf8: *const c_char,
    pub alias_utf8: *const c_char,
    pub group_utf8: *const c_char,
    pub doc_utf8: *const c_char,
    pub default_value_utf8: *const c_char,
    pub enum_options_utf8: *const c_char,
    pub target_mask: u32,
    pub value_kind: u8,
    pub origin: u8,
    pub flags: u16,
    // ---- v2 fields ----
    pub hook_cmd_slot: i32,
    pub hook_flags: u32,
}

unsafe impl Sync for AttrSchemaItem {}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrSchemaTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub namespace_utf8: *const c_char,
    pub count: u32,
    pub items: *const AttrSchemaItem,
    // ---- v2 fields ----
    pub item_size: u32,
    pub reserved: u32,
}

unsafe impl Sync for AttrSchemaTable {}

pub const ATTR_HOOK_ABI_VERSION: u32 = 1;

pub mod attr_hook_target_kind {
    pub const HANDLER: u32   = 1;
    pub const DATA_TYPE: u32 = 2;
    pub const ASSEMBLY: u32  = 3;
    pub const CLASS: u32     = 4;
}

pub mod attr_hook_reg_flags {
    pub const NONE: u32          = 0;
    pub const IS_ASYNC: u32      = 1 << 0;
    pub const IS_FALLIBLE: u32   = 1 << 1;
    pub const IS_CLASS_ITEM: u32 = 1 << 2;
    pub const HAS_RETURN: u32    = 1 << 3;
}

pub type PfnAttrHookInvoke = unsafe extern "C" fn(
    argc: i32,
    args: *const MDataInf,
    out_ret: *mut MDataInf,
    out_err: *mut c_void,
) -> i32;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrHookParamDesc {
    pub name_utf8: *const c_char,
    pub struct_desc: *const ReflectStructDesc,
    pub attrs: *const ReflectAttrKv,
    pub type_id: u32,
    pub attr_count: u32,
}

unsafe impl Sync for AttrHookParamDesc {}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct AttrHookRegistration {
    pub attr_name_utf8: *const c_char,
    pub attr_value_utf8: *const c_char,
    pub owner_name_utf8: *const c_char,
    pub target_name_utf8: *const c_char,
    pub owner_attrs: *const ReflectAttrKv,
    pub target_attrs: *const ReflectAttrKv,
    pub params: *const AttrHookParamDesc,
    pub target_struct: *const ReflectStructDesc,
    pub invoke_thunk: Option<PfnAttrHookInvoke>,
    pub reserved_ptr: *const c_void,
    pub abi_version: u32,
    pub struct_size: u32,
    pub target_kind: u32,
    pub reg_flags: u32,
    pub target_id: u32,
    pub owner_attr_count: u32,
    pub target_attr_count: u32,
    pub param_count: u32,
    pub return_type: u32,
    pub reserved_u32: u32,
}

unsafe impl Sync for AttrHookRegistration {}

const _: () = {
    assert!(size_of::<AttrSchemaItem>() == 6 * size_of::<*const c_void>() + 16);
    assert!(offset_of!(AttrSchemaItem, hook_cmd_slot) == 6 * size_of::<*const c_void>() + 8);
    assert!(size_of::<AttrSchemaTable>() == offset_of!(AttrSchemaTable, item_size) + 8);
    assert!(size_of::<AttrHookParamDesc>() == 3 * size_of::<*const c_void>() + 8);
    assert!(size_of::<AttrHookRegistration>() == 10 * size_of::<*const c_void>() + 40);
};

// ============================================================================
// 6d. Shared Async Coroutine Runtime C-ABI (NotifyLib::NAS_GET_ASYNC_VTABLE = 1045)
// ============================================================================

pub const ASYNC_ABI_VERSION: u32 = 1;

pub type PfnCoroResume = unsafe extern "C" fn(coro_hdl: *mut c_void);
pub type PfnTaskCompleteCb = unsafe extern "C" fn(task_id: i64, ctx: *mut c_void);
pub type PfnBlockingThunk = unsafe extern "C" fn(env: *mut c_void, out_ret: *mut MDataInf);

/// Packed layout matching `%easy_record_00010035 = type <{ i32, ptr, ptr, ptr }>` (`错误信息`).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct ErrorInfoData {
    pub code: i32,
    pub msg: *mut c_char,
    pub source: *mut c_char,
    pub trace: *mut c_char,
}

impl ErrorInfoData {
    #[inline]
    pub const fn zeroed() -> Self {
        Self {
            code: 0,
            msg: core::ptr::null_mut(),
            source: core::ptr::null_mut(),
            trace: core::ptr::null_mut(),
        }
    }
}

pub type PfnBlockingFallibleThunk =
    unsafe extern "C" fn(env: *mut c_void, out_ret: *mut MDataInf, out_err: *mut ErrorInfoData);

#[repr(C)]
pub struct AsyncVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub create_task: unsafe extern "C" fn() -> i64,
    pub retain_task: unsafe extern "C" fn(task_id: i64),
    pub release_task: unsafe extern "C" fn(task_id: i64),
    pub cancel_task: unsafe extern "C" fn(task_id: i64),
    pub is_done: unsafe extern "C" fn(task_id: i64) -> Bool,
    pub complete_mdata: unsafe extern "C" fn(task_id: i64, val: *const MDataInf),
    pub complete_text_utf8: unsafe extern "C" fn(task_id: i64, ptr: *const u8, len: usize),
    pub complete_bin: unsafe extern "C" fn(task_id: i64, ptr: *const u8, len: usize),
    pub complete_i64: unsafe extern "C" fn(task_id: i64, val: i64),
    pub try_poll_coro: unsafe extern "C" fn(
        awaited_task_id: i64,
        resume_fn: PfnCoroResume,
        coro_hdl: *mut c_void,
        out_val: *mut MDataInf,
    ) -> Bool,
    pub take_result: unsafe extern "C" fn(awaited_task_id: i64, out_val: *mut MDataInf) -> Bool,
    pub block_on: unsafe extern "C" fn(task_id: i64, out_val: *mut MDataInf) -> Bool,
    pub on_complete: unsafe extern "C" fn(
        task_id: i64,
        cb: PfnTaskCompleteCb,
        ctx: *mut c_void,
    ) -> Bool,
    pub spawn_coro: unsafe extern "C" fn(resume_fn: PfnCoroResume, coro_hdl: *mut c_void),
    pub spawn_blocking: unsafe extern "C" fn(run_fn: PfnBlockingThunk, env: *mut c_void) -> i64,
    pub sleep_ms: unsafe extern "C" fn(ms: i32) -> i64,
    pub join_all: unsafe extern "C" fn(task_ids: *const i64, count: i32) -> i64,
    pub complete_error: unsafe extern "C" fn(
        task_id: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
    ),
    pub take_error: unsafe extern "C" fn(task_id: i64, out_err: *mut ErrorInfoData) -> Bool,
    pub join_all_timeout:
        unsafe extern "C" fn(task_ids: *const i64, count: i32, timeout_ms: i32) -> i64,
    pub spawn_blocking_fallible:
        unsafe extern "C" fn(run_fn: PfnBlockingFallibleThunk, env: *mut c_void) -> i64,
    pub complete_error_trace: unsafe extern "C" fn(
        task_id: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
        trace_ptr: *const u8,
        trace_len: usize,
    ),
}

unsafe impl Sync for AsyncVTable {}

// ============================================================================
// 6e. UI Thread Timer Host Dispatch C-ABI (NotifySys::NAS_REGISTER_UI_TIMER_HOST = 1052)
// ============================================================================

pub type PfnUiTimerCallback = unsafe extern "C" fn(ctx: *mut c_void);

#[repr(C)]
#[derive(Copy, Clone)]
pub struct UiTimerHostVTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub post_ex: unsafe extern "C" fn(
        exec: PfnUiTimerCallback,
        release: PfnUiTimerCallback,
        ctx: *mut c_void,
    ) -> Bool,
    pub is_ui_thread: unsafe extern "C" fn() -> Bool,
}

unsafe impl Sync for UiTimerHostVTable {}

const _: () = {
    assert!(TIMER_DATA_TYPE == 0x0001_0036);
    assert!(size_of::<UiTimerHostVTable>() == 8 + 2 * size_of::<*const c_void>());
};

// ============================================================================
// 6f. Extended Target Platform Support Table C-ABI (NotifyLib::NAS_GET_PLATFORM_TABLE = 1055)
// ============================================================================

pub const PLATFORM_TABLE_ABI_VERSION: u32 = 1;
pub const MAX_PLATFORM_OVERRIDES: u32 = 4096;

define_abi_flags! {
    /// 64-bit extended OS platform mask (`edk::platform::ExtOs`).
    pub struct ExtOs(u64);
    NONE = 0;
    WINDOWS = 1u64 << 0;
    LINUX = 1u64 << 1;
    UNIX = 1u64 << 2;
    ANDROID = 1u64 << 3;
    HARMONY_OS = 1u64 << 4;
    IOS = 1u64 << 5;
    MAC_OS = 1u64 << 6;
    LEGACY_ALL = (1u64 << 0) | (1u64 << 1) | (1u64 << 2) | (1u64 << 3);
    KNOWN_ALL = (1u64 << 0) | (1u64 << 1) | (1u64 << 2) | (1u64 << 3) | (1u64 << 4) | (1u64 << 5) | (1u64 << 6);
}

define_abi_enum! {
    /// Target entity kind in `PlatformOverride::kind`.
    pub struct PlatformEntryKind(u32);
    COMMAND = 0;
    DATA_TYPE = 1;
}

define_abi_enum! {
    /// Merge mode in `PlatformOverride::mode`.
    pub struct PlatformOverrideMode(u32);
    REPLACE = 0;
    EXCLUDE = 1;
    INCLUDE = 2;
}

define_abi_flags! {
    /// Policy flags in `PlatformSupportTable::table_flags`.
    pub struct PlatformTableFlags(u32);
    NONE = 0;
    DEFAULTS_REQUIRE_LEGACY_LINUX = 1u32 << 0;
    DEFAULTS_REQUIRE_LEGACY_ANDROID = 1u32 << 1;
}

/// Single command or data-type platform override (24 bytes on both x86 and x64).
#[repr(C)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct PlatformOverride {
    pub kind: u32,
    pub index: u32,
    pub mode: u32,
    pub reserved: u32,
    pub os_mask: u64,
}

impl PlatformOverride {
    #[inline]
    pub const fn new(kind: PlatformEntryKind, index: u32, mode: PlatformOverrideMode, os: ExtOs) -> Self {
        Self {
            kind: kind.raw(),
            index,
            mode: mode.raw(),
            reserved: 0,
            os_mask: os.raw(),
        }
    }

    #[inline]
    pub const fn exclude_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(PlatformEntryKind::COMMAND, index, PlatformOverrideMode::EXCLUDE, os)
    }

    #[inline]
    pub const fn include_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(PlatformEntryKind::COMMAND, index, PlatformOverrideMode::INCLUDE, os)
    }

    #[inline]
    pub const fn replace_cmd(index: u32, os: ExtOs) -> Self {
        Self::new(PlatformEntryKind::COMMAND, index, PlatformOverrideMode::REPLACE, os)
    }

    #[inline]
    pub const fn exclude_type(index: u32, os: ExtOs) -> Self {
        Self::new(PlatformEntryKind::DATA_TYPE, index, PlatformOverrideMode::EXCLUDE, os)
    }

    #[inline]
    pub const fn include_type(index: u32, os: ExtOs) -> Self {
        Self::new(PlatformEntryKind::DATA_TYPE, index, PlatformOverrideMode::INCLUDE, os)
    }
}

/// C-ABI platform support declaration returned by `NotifyLib::NAS_GET_PLATFORM_TABLE (1055)`.
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct PlatformSupportTable {
    pub abi_version: u32,
    pub struct_size: u32,
    pub lib_os: u64,
    pub default_cmd_os: u64,
    pub default_type_os: u64,
    pub override_count: u32,
    pub table_flags: u32,
    pub overrides: *const PlatformOverride,
}

unsafe impl Sync for PlatformSupportTable {}

impl PlatformSupportTable {
    #[inline]
    pub const fn new(
        lib_os: ExtOs,
        default_cmd_os: ExtOs,
        default_type_os: ExtOs,
        table_flags: PlatformTableFlags,
        overrides: &'static [PlatformOverride],
    ) -> Self {
        Self {
            abi_version: PLATFORM_TABLE_ABI_VERSION,
            struct_size: size_of::<Self>() as u32,
            lib_os: lib_os.raw(),
            default_cmd_os: default_cmd_os.raw(),
            default_type_os: default_type_os.raw(),
            override_count: overrides.len() as u32,
            table_flags: table_flags.raw(),
            overrides: if overrides.is_empty() {
                core::ptr::null()
            } else {
                overrides.as_ptr()
            },
        }
    }

    #[inline]
    pub const fn simple(os: ExtOs) -> Self {
        Self::new(os, os, os, PlatformTableFlags::NONE, &[])
    }
}

#[inline]
pub const fn from_legacy_os_bits(legacy32: u32) -> u64 {
    let mut out = 0u64;
    if (legacy32 & OsFlag::WINDOWS.raw()) != 0 {
        out |= ExtOs::WINDOWS.raw();
    }
    if (legacy32 & OsFlag::LINUX.raw()) != 0 {
        out |= ExtOs::LINUX.raw();
    }
    if (legacy32 & OsFlag::UNIX.raw()) != 0 {
        out |= ExtOs::UNIX.raw();
    }
    if (legacy32 & OsFlag::ANDROID.raw()) != 0 {
        out |= ExtOs::ANDROID.raw();
    }
    out
}

#[inline]
pub const fn to_legacy_os_bits(ext_mask: u64) -> u32 {
    let mut out = 0u32;
    if (ext_mask & ExtOs::WINDOWS.raw()) != 0 {
        out |= OsFlag::WINDOWS.raw();
    }
    if (ext_mask & ExtOs::LINUX.raw()) != 0 {
        out |= OsFlag::LINUX.raw();
    }
    if (ext_mask & ExtOs::UNIX.raw()) != 0 {
        out |= OsFlag::UNIX.raw();
    }
    if (ext_mask & ExtOs::ANDROID.raw()) != 0 {
        out |= OsFlag::ANDROID.raw();
    }
    out
}

const _: () = {
    assert!(size_of::<PlatformOverride>() == 24);
    assert!(offset_of!(PlatformOverride, os_mask) == 16);
    assert!(offset_of!(PlatformSupportTable, lib_os) == 8);
    assert!(offset_of!(PlatformSupportTable, default_cmd_os) == 16);
    assert!(offset_of!(PlatformSupportTable, default_type_os) == 24);
    assert!(offset_of!(PlatformSupportTable, override_count) == 32);
    assert!(offset_of!(PlatformSupportTable, table_flags) == 36);
    assert!(offset_of!(PlatformSupportTable, overrides) == 40);
};

// ============================================================================
// 6g. ERT Named Service Registry C-ABI (mirrors edk/include/edk/service_registry.hpp)
// ============================================================================

pub const SERVICE_ABI_VERSION: u32 = 1;
pub const SERVICE_FLAG_NONE: u32 = 0;
pub const SERVICE_FLAG_THREAD_CONFINED: u32 = 1u32 << 0;

pub const SERVICE_NAME_JSON: &str = "ert.json";
pub const SERVICE_NAME_ASYNC: &str = "ert.async";
pub const SERVICE_NAME_WINDOW: &str = "ert.window";
pub const SERVICE_NAME_PRINTER: &str = "ert.printer";
pub const SERVICE_NAME_GUI: &str = "ert.gui";
pub const SERVICE_NAME_UI_TIMER_HOST: &str = "ert.ui_timer_host";

pub const SERVICE_NAME_JSON_CSTR: &[u8] = b"ert.json\0";
pub const SERVICE_NAME_ASYNC_CSTR: &[u8] = b"ert.async\0";
pub const SERVICE_NAME_WINDOW_CSTR: &[u8] = b"ert.window\0";
pub const SERVICE_NAME_PRINTER_CSTR: &[u8] = b"ert.printer\0";
pub const SERVICE_NAME_GUI_CSTR: &[u8] = b"ert.gui\0";
pub const SERVICE_NAME_UI_TIMER_HOST_CSTR: &[u8] = b"ert.ui_timer_host\0";

/// Optional teardown callback invoked when a registered service is unregistered or shut down.
pub type PfnServiceShutdown = unsafe extern "C" fn(vtable: *mut c_void, user_data: *mut c_void);

/// C-ABI service registration descriptor (`NotifySys::NAS_REGISTER_SERVICE = 1056`).
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct ServiceDesc {
    pub struct_size: u32,
    pub version: u32,
    pub flags: u32,
    pub reserved: u32,
    pub name: *const c_char,
    pub vtable: *const c_void,
    pub shutdown: Option<PfnServiceShutdown>,
    pub user_data: *mut c_void,
}

unsafe impl Sync for ServiceDesc {}

impl ServiceDesc {
    #[inline]
    pub const fn new(
        name: *const c_char,
        version: u32,
        flags: u32,
        vtable: *const c_void,
        shutdown: Option<PfnServiceShutdown>,
        user_data: *mut c_void,
    ) -> Self {
        Self {
            struct_size: size_of::<Self>() as u32,
            version,
            flags,
            reserved: 0,
            name,
            vtable,
            shutdown,
            user_data,
        }
    }
}

/// C-ABI service query descriptor (`NotifySys::NAS_QUERY_SERVICE = 1058`).
#[repr(C)]
#[derive(Copy, Clone, Debug)]
pub struct ServiceQuery {
    pub struct_size: u32,
    pub min_version: u32,
    pub name: *const c_char,
    pub out_version: u32,
    pub out_flags: u32,
    pub out_vtable: *const c_void,
}

impl ServiceQuery {
    #[inline]
    pub const fn new(name: *const c_char, min_version: u32) -> Self {
        Self {
            struct_size: size_of::<Self>() as u32,
            min_version,
            name,
            out_version: 0,
            out_flags: 0,
            out_vtable: core::ptr::null(),
        }
    }
}

const _: () = {
    let p = size_of::<*const c_void>();
    assert!(size_of::<ServiceDesc>() == 16 + 4 * p);
    assert!(offset_of!(ServiceDesc, struct_size) == 0);
    assert!(offset_of!(ServiceDesc, version) == 4);
    assert!(offset_of!(ServiceDesc, flags) == 8);
    assert!(offset_of!(ServiceDesc, reserved) == 12);
    assert!(offset_of!(ServiceDesc, name) == 16);
    assert!(offset_of!(ServiceDesc, vtable) == 16 + p);
    assert!(offset_of!(ServiceDesc, shutdown) == 16 + 2 * p);
    assert!(offset_of!(ServiceDesc, user_data) == 16 + 3 * p);

    assert!(size_of::<ServiceQuery>() == 16 + 2 * p);
    assert!(offset_of!(ServiceQuery, struct_size) == 0);
    assert!(offset_of!(ServiceQuery, min_version) == 4);
    assert!(offset_of!(ServiceQuery, name) == 8);
    assert!(offset_of!(ServiceQuery, out_version) == 8 + p);
    assert!(offset_of!(ServiceQuery, out_flags) == 12 + p);
    assert!(offset_of!(ServiceQuery, out_vtable) == 16 + p);

    #[cfg(target_pointer_width = "32")]
    {
        assert!(size_of::<ServiceDesc>() == 32);
        assert!(size_of::<ServiceQuery>() == 24);
    }
    #[cfg(target_pointer_width = "64")]
    {
        assert!(size_of::<ServiceDesc>() == 48);
        assert!(size_of::<ServiceQuery>() == 32);
    }
};

// ============================================================================
// 7. Unit Tests
// ============================================================================

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn data_type_kind_and_local_type() {
        assert_eq!(local_type(0), 1);
        assert_eq!(local_type(2), 3);
        assert_eq!(get_data_type_kind(SDT_NULL), DataTypeKind::NULL);
        assert_eq!(get_data_type_kind(SDT_INT), DataTypeKind::SYSTEM);
        assert_eq!(get_data_type_kind(0x4000_0001), DataTypeKind::USER);
        assert_eq!(get_data_type_kind(local_type(0)), DataTypeKind::LIBRARY);
    }

    #[test]
    fn property_kind_mapping() {
        assert_eq!(unit_property_data_type(PropertyKind::INT), SDT_INT);
        assert_eq!(unit_property_data_type(PropertyKind::COLOR_BACK), SDT_INT);
        assert_eq!(unit_property_data_type(PropertyKind::DOUBLE), SDT_DOUBLE);
        assert_eq!(unit_property_data_type(PropertyKind::BOOL), SDT_BOOL);
        assert_eq!(unit_property_data_type(PropertyKind::DATE_TIME), SDT_DATE_TIME);
        assert_eq!(unit_property_data_type(PropertyKind::TEXT), SDT_TEXT);
        assert_eq!(unit_property_data_type(PropertyKind::FONT), FONT_DATA_TYPE);
        assert_eq!(unit_property_data_type(PropertyKind::PIC), SDT_BIN);
        assert!(is_unit_text_property(PropertyKind::TEXT));
        assert!(is_unit_binary_property(PropertyKind::PIC));
        assert!(is_unit_binary_property(PropertyKind::FONT));
        assert!(!is_unit_binary_property(PropertyKind::CURSOR));
    }

    #[test]
    fn os_flag_shifts_and_legacy_conversion() {
        assert_eq!(cmd_os(OsFlag::WINDOWS), CommandState::OS_WIN);
        assert_eq!(prop_os(OsFlag::WINDOWS), PropertyState::OS_WINDOWS);
        assert_eq!(event_os(OsFlag::WINDOWS), EventState::OS_WINDOWS);
        assert_eq!(dt_os(OsFlag::WINDOWS), DataTypeState::OS_WIN);
        assert_eq!(lib_os(OsFlag::WINDOWS), LibState::OS_WIN);
        assert_eq!(cmd_os(OsFlag::ANDROID), CommandState::OS_ANDROID);
        assert_eq!(dt_os(OsFlag::ANDROID), DataTypeState::OS_ANDROID);
        assert_eq!(lib_os(OsFlag::ANDROID), LibState::OS_ANDROID);
        assert_eq!(cmd_os(OsFlag::ALL), CommandState::OS_ALL);
        assert_eq!(from_legacy_os_bits(OsFlag::ALL.raw()), ExtOs::LEGACY_ALL.raw());
        assert_eq!(
            to_legacy_os_bits(ExtOs::WINDOWS.raw() | ExtOs::ANDROID.raw() | ExtOs::HARMONY_OS.raw()),
            OsFlag::WINDOWS.raw() | OsFlag::ANDROID.raw()
        );
    }
}
