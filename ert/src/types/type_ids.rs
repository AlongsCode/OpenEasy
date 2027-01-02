//! Canonical built-in data type IDs (`DTP_*`) and 0-based type table indices (`OWNER_*`).
//!
//! Single source of truth shared across ERT (`feature = "ert"`), Win32 provider
//! (`feature = "win32-provider"`), and legacy monolithic `krnln` builds.
//!
//! Encoding convention (Easy Language ABI):
//! - `OWNER_*`: 0-based index `0..55` in `types::TYPES` (used in `owner_type` metadata and `local_type(idx)`).
//! - `DTP_*`: `(1 << 16) | (OWNER_* + 1)` (`0x0001_0001..=0x0001_0037`) — canonical core library type ID.

#![allow(dead_code)]

use edk::abi::DataType;

/// Base library slot prefix for built-in core/Win32 data types (`lib_index = 1`).
pub const CORE_LIB_TYPE_BASE: DataType = 0x0001_0000;

/// Converts a 0-based built-in `OWNER_*` index into its canonical `0x0001_00xx` `DataType`.
#[inline]
pub const fn dtp_from_owner(owner_type: i32) -> DataType {
    CORE_LIB_TYPE_BASE | ((owner_type as u32) + 1)
}

// ---------------------------------------------------------------------------
// 0-based built-in type indices (types::TYPES[0..55])
// ---------------------------------------------------------------------------

pub const OWNER_WINDOW: i32 = 0;
pub const OWNER_RPT: i32 = 1;
pub const OWNER_MENU: i32 = 2;
pub const OWNER_FONT: i32 = 3;
pub const OWNER_EDIT_BOX: i32 = 4;
pub const OWNER_PIC_BOX: i32 = 5;
pub const OWNER_SHAPE_BOX: i32 = 6;
pub const OWNER_DRAW_PANEL: i32 = 7;
pub const OWNER_GROUP_BOX: i32 = 8;
pub const OWNER_LABEL: i32 = 9;
pub const OWNER_BUTTON: i32 = 10;
pub const OWNER_CHECK_BOX: i32 = 11;
pub const OWNER_RADIO_BOX: i32 = 12;
pub const OWNER_COMBO_BOX: i32 = 13;
pub const OWNER_LIST_BOX: i32 = 14;
pub const OWNER_CHK_LIST_BOX: i32 = 15;
pub const OWNER_H_SCROLL_BAR: i32 = 16;
pub const OWNER_V_SCROLL_BAR: i32 = 17;
pub const OWNER_PROCESS_BAR: i32 = 18;
pub const OWNER_SLIDER_BAR: i32 = 19;
pub const OWNER_TAB: i32 = 20;
pub const OWNER_ANIMATE_BOX: i32 = 21;
pub const OWNER_DATE_PICKER: i32 = 22;
pub const OWNER_MONTH_CALENDAR: i32 = 23;
pub const OWNER_DRIVER_BOX: i32 = 24;
pub const OWNER_DIR_BOX: i32 = 25;
pub const OWNER_FILE_BOX: i32 = 26;
pub const OWNER_COLOR_PICKER: i32 = 27;
pub const OWNER_HYPER_LINKER: i32 = 28;
pub const OWNER_SPIN: i32 = 29;
pub const OWNER_COMMON_DLG: i32 = 30;
pub const OWNER_TIMER: i32 = 31;
pub const OWNER_PRINTER: i32 = 32;
pub const OWNER_FIELD_INFO: i32 = 33;
pub const OWNER_UDP2: i32 = 34;
pub const OWNER_UDP: i32 = 35;
pub const OWNER_CLIENT: i32 = 36;
pub const OWNER_SERVER: i32 = 37;
pub const OWNER_SERIAL_PORT: i32 = 38;
pub const OWNER_PRINT_INFO: i32 = 39;
pub const OWNER_GRID: i32 = 40;
pub const OWNER_DATA_SRC: i32 = 41;
pub const OWNER_N_PROVIDER: i32 = 42;
pub const OWNER_DB_PROVIDER: i32 = 43;
pub const OWNER_PIC_BTN: i32 = 44;
pub const OWNER_ODBCDB: i32 = 45;
pub const OWNER_ODBC_PROVIDER: i32 = 46;
pub const OWNER_COM_OBJECT: i32 = 47;
pub const OWNER_VARIANT: i32 = 48;
pub const OWNER_VARIANT_TYPE: i32 = 49;
pub const OWNER_ERROR_CONTROL: i32 = 50;
pub const OWNER_JSON: i32 = 51;
pub const OWNER_ERROR_INFO: i32 = 52;
pub const OWNER_TIMER_OBJ: i32 = 53;
pub const OWNER_DLG_TEMPLATE: i32 = 54;

// ---------------------------------------------------------------------------
// Canonical core DataType IDs (0x0001_0001..=0x0001_0037)
// ---------------------------------------------------------------------------

pub const DTP_WIN: DataType = 0x0001_0001;
pub const DTP_RPT: DataType = 0x0001_0002;
pub const DTP_MENU: DataType = 0x0001_0003;
pub const DTP_FONT: DataType = 0x0001_0004;
pub const DTP_EDIT_BOX: DataType = 0x0001_0005;
pub const DTP_PIC_BOX: DataType = 0x0001_0006;
pub const DTP_SHAPE_BOX: DataType = 0x0001_0007;
pub const DTP_DRAW_PANEL: DataType = 0x0001_0008;
pub const DTP_GROUP_BOX: DataType = 0x0001_0009;
pub const DTP_LABEL: DataType = 0x0001_000A;
pub const DTP_BUTTON: DataType = 0x0001_000B;
pub const DTP_CHECK_BOX: DataType = 0x0001_000C;
pub const DTP_RADIO_BOX: DataType = 0x0001_000D;
pub const DTP_COMBO_BOX: DataType = 0x0001_000E;
pub const DTP_LIST_BOX: DataType = 0x0001_000F;
pub const DTP_CHK_LIST_BOX: DataType = 0x0001_0010;
pub const DTP_H_SCROLL_BAR: DataType = 0x0001_0011;
pub const DTP_V_SCROLL_BAR: DataType = 0x0001_0012;
pub const DTP_PROCESS_BAR: DataType = 0x0001_0013;
pub const DTP_SLIDER_BAR: DataType = 0x0001_0014;
pub const DTP_TAB: DataType = 0x0001_0015;
pub const DTP_ANIMATE_BOX: DataType = 0x0001_0016;
pub const DTP_DATE_PICKER: DataType = 0x0001_0017;
pub const DTP_MONTH_CALENDAR: DataType = 0x0001_0018;
pub const DTP_DRIVER_BOX: DataType = 0x0001_0019;
pub const DTP_DIR_BOX: DataType = 0x0001_001A;
pub const DTP_FILE_BOX: DataType = 0x0001_001B;
pub const DTP_COLOR_PICKER: DataType = 0x0001_001C;
pub const DTP_HYPER_LINKER: DataType = 0x0001_001D;
pub const DTP_SPIN: DataType = 0x0001_001E;
pub const DTP_COMMON_DLG: DataType = 0x0001_001F;
pub const DTP_TIMER: DataType = 0x0001_0020;
pub const DTP_PRINTER: DataType = 0x0001_0021;
pub const DTP_FIELD_INFO: DataType = 0x0001_0022;
pub const DTP_UDP2: DataType = 0x0001_0023;
pub const DTP_UDP: DataType = 0x0001_0024;
pub const DTP_CLIENT: DataType = 0x0001_0025;
pub const DTP_SERVER: DataType = 0x0001_0026;
pub const DTP_SERIAL_PORT: DataType = 0x0001_0027;
pub const DTP_PRINT_INFO: DataType = 0x0001_0028;
pub const DTP_GRID: DataType = 0x0001_0029;
pub const DTP_DATA_SRC: DataType = 0x0001_002A;
pub const DTP_N_PROVIDER: DataType = 0x0001_002B;
pub const DTP_DB_PROVIDER: DataType = 0x0001_002C;
pub const DTP_PIC_BTN: DataType = 0x0001_002D;
pub const DTP_ODBCDB: DataType = 0x0001_002E;
pub const DTP_ODBC_PROVIDER: DataType = 0x0001_002F;
pub const DTP_COM_OBJECT: DataType = 0x0001_0030;
pub const DTP_VARIANT: DataType = 0x0001_0031;
pub const DTP_VARIANT_TYPE: DataType = 0x0001_0032;
pub const DTP_ERROR_CONTROL: DataType = 0x0001_0033;
pub const DTP_JSON: DataType = 0x0001_0034;
pub const DTP_ERROR_INFO: DataType = 0x0001_0035;
pub const DTP_TIMER_OBJ: DataType = 0x0001_0036;
pub const DTP_DLG_TEMPLATE: DataType = 0x0001_0037;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dtp_constants_match_owner_indices() {
        let pairs: &[(i32, DataType)] = &[
            (OWNER_WINDOW, DTP_WIN),
            (OWNER_RPT, DTP_RPT),
            (OWNER_MENU, DTP_MENU),
            (OWNER_FONT, DTP_FONT),
            (OWNER_EDIT_BOX, DTP_EDIT_BOX),
            (OWNER_PIC_BOX, DTP_PIC_BOX),
            (OWNER_SHAPE_BOX, DTP_SHAPE_BOX),
            (OWNER_DRAW_PANEL, DTP_DRAW_PANEL),
            (OWNER_GROUP_BOX, DTP_GROUP_BOX),
            (OWNER_LABEL, DTP_LABEL),
            (OWNER_BUTTON, DTP_BUTTON),
            (OWNER_CHECK_BOX, DTP_CHECK_BOX),
            (OWNER_RADIO_BOX, DTP_RADIO_BOX),
            (OWNER_COMBO_BOX, DTP_COMBO_BOX),
            (OWNER_LIST_BOX, DTP_LIST_BOX),
            (OWNER_CHK_LIST_BOX, DTP_CHK_LIST_BOX),
            (OWNER_H_SCROLL_BAR, DTP_H_SCROLL_BAR),
            (OWNER_V_SCROLL_BAR, DTP_V_SCROLL_BAR),
            (OWNER_PROCESS_BAR, DTP_PROCESS_BAR),
            (OWNER_SLIDER_BAR, DTP_SLIDER_BAR),
            (OWNER_TAB, DTP_TAB),
            (OWNER_ANIMATE_BOX, DTP_ANIMATE_BOX),
            (OWNER_DATE_PICKER, DTP_DATE_PICKER),
            (OWNER_MONTH_CALENDAR, DTP_MONTH_CALENDAR),
            (OWNER_DRIVER_BOX, DTP_DRIVER_BOX),
            (OWNER_DIR_BOX, DTP_DIR_BOX),
            (OWNER_FILE_BOX, DTP_FILE_BOX),
            (OWNER_COLOR_PICKER, DTP_COLOR_PICKER),
            (OWNER_HYPER_LINKER, DTP_HYPER_LINKER),
            (OWNER_SPIN, DTP_SPIN),
            (OWNER_COMMON_DLG, DTP_COMMON_DLG),
            (OWNER_TIMER, DTP_TIMER),
            (OWNER_PRINTER, DTP_PRINTER),
            (OWNER_FIELD_INFO, DTP_FIELD_INFO),
            (OWNER_UDP2, DTP_UDP2),
            (OWNER_UDP, DTP_UDP),
            (OWNER_CLIENT, DTP_CLIENT),
            (OWNER_SERVER, DTP_SERVER),
            (OWNER_SERIAL_PORT, DTP_SERIAL_PORT),
            (OWNER_PRINT_INFO, DTP_PRINT_INFO),
            (OWNER_GRID, DTP_GRID),
            (OWNER_DATA_SRC, DTP_DATA_SRC),
            (OWNER_N_PROVIDER, DTP_N_PROVIDER),
            (OWNER_DB_PROVIDER, DTP_DB_PROVIDER),
            (OWNER_PIC_BTN, DTP_PIC_BTN),
            (OWNER_ODBCDB, DTP_ODBCDB),
            (OWNER_ODBC_PROVIDER, DTP_ODBC_PROVIDER),
            (OWNER_COM_OBJECT, DTP_COM_OBJECT),
            (OWNER_VARIANT, DTP_VARIANT),
            (OWNER_VARIANT_TYPE, DTP_VARIANT_TYPE),
            (OWNER_ERROR_CONTROL, DTP_ERROR_CONTROL),
            (OWNER_JSON, DTP_JSON),
            (OWNER_ERROR_INFO, DTP_ERROR_INFO),
            (OWNER_TIMER_OBJ, DTP_TIMER_OBJ),
            (OWNER_DLG_TEMPLATE, DTP_DLG_TEMPLATE),
        ];
        assert_eq!(pairs.len(), 55);
        for (idx, &(owner, dtp)) in pairs.iter().enumerate() {
            assert_eq!(owner, idx as i32);
            assert_eq!(dtp, dtp_from_owner(owner));
        }
        assert_eq!(DTP_JSON, edk::abi::JSON_DATA_TYPE);
        assert_eq!(DTP_ERROR_INFO, edk::abi::ERROR_INFO_DATA_TYPE);
    }
}
