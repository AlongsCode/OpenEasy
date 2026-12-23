//! 数据类型 41「数据源」 (DataSrc, `type_id = 41 / 0x0001002A`)
//!   for Batch C (`Grid`, `DataSrc`, `NProvider`, `DBProvider`, `ODBCDB`, `ODBCProvider`).

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute};
use core::ptr;
use std::sync::{Arc, Mutex, OnceLock};

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, cstr_to_string, ensure_window_class_registered, fire_unit_event_full,
    notify_unit_destroyed, w32, write_cstring_cache, PropReader, PropWriter, CLR_DEFAULT,
};
#[cfg(not(windows))]
use crate::runtime::ui_common::{PropReader, PropWriter, CLR_DEFAULT};
#[cfg(windows)]
use crate::runtime::ui_host;

mod grd;

// 0. Static Metadata (Exact parity with E-Language krnln DataSrc)

static PROPERTIES: [UnitProperty; 12] = edk::edk_host_public_props![
    edk::edk_unit_prop!("数据提供者", "DataProvider", PropertyKind::DATA_PROVIDER, PropertyState::OS_WINDOWS, "指定本数据源所基于的数据提供者组件名，所有数据存取操作都将通过数据提供者实际完成"),
    edk::edk_unit_prop!("只读", "ReadOnly", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许操作者修改数据源内的数据，注意本属性并不限制在程序中直接修改数据"),
    edk::edk_unit_prop!("允许添加", "AllowAppend", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许操作者添加记录到数据源内，注意本属性并不限制在程序中直接添加记录"),
    edk::edk_unit_prop!("允许删除", "AllowDelete", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许操作者删除数据源内的记录，注意本属性并不限制在程序中直接删除记录"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("当前记录改变", "当操作者按下移动记录按钮移动了当前记录指针后，会产生本事件"),
    edk::edk_event2!("添加记录", "当操作者按下添加记录按钮添加了新记录后，会产生本事件"),
    edk::edk_event2!("删除记录", "当操作者按下删除记录按钮删除了当前记录后，会产生本事件"),
];

// 1. Unique Kind Tags & DataSrc / Grid Constants

pub(crate) const KIND_GRID: u32 = 0x4B00_0028;
pub(crate) const KIND_DATA_SRC: u32 = 0x4B00_0029;
pub(crate) const KIND_N_PROVIDER: u32 = 0x4B00_002A;
pub(crate) const KIND_DB_PROVIDER: u32 = 0x4B00_002B;
pub(crate) const KIND_ODBC_DB: u32 = 0x4B00_002D;
pub(crate) const KIND_ODBC_PROVIDER: u32 = 0x4B00_002E;

pub(crate) const CELL_TEXT: i32 = 1; // #文本
pub(crate) const CELL_PIC_FILE: i32 = 2; // #图片文件名
pub(crate) const CELL_PIC_DATA: i32 = 3; // #图片数据
pub(crate) const CELL_BIN_DATA: i32 = 4; // #字节集数据

pub(crate) const FONT_BOLD: i32 = 1;
pub(crate) const FONT_ITALIC: i32 = 2;
pub(crate) const FONT_UNDERLINE: i32 = 4;
pub(crate) const FONT_STRIKEOUT: i32 = 8;

pub(crate) const LINE_LEFT: i32 = 1;
pub(crate) const LINE_TOP: i32 = 2;
pub(crate) const LINE_RIGHT: i32 = 4;
pub(crate) const LINE_BOTTOM: i32 = 8;
pub(crate) const LINE_HORZ: i32 = 16;
pub(crate) const LINE_VERT: i32 = 32;
pub(crate) const LINE_SLASH: i32 = 64;
pub(crate) const LINE_DOUBLE_SLASH: i32 = 128;
pub(crate) const LINE_CROSS: i32 = 256;
pub(crate) const LINE_BOX: i32 = LINE_LEFT | LINE_TOP | LINE_RIGHT | LINE_BOTTOM;
pub(crate) const LINE_DIAG_MASK: i32 = LINE_SLASH | LINE_DOUBLE_SLASH | LINE_CROSS;

pub(crate) const CMB_LEFT: u8 = 0x01; // dir 1: #左单元格
pub(crate) const CMB_TOP: u8 = 0x02; // dir 2: #上单元格
pub(crate) const CMB_RIGHT: u8 = 0x04; // dir 3: #右单元格
pub(crate) const CMB_BOTTOM: u8 = 0x08; // dir 4: #下单元格

pub(crate) const DS_STATE_READ_ONLY: u32 = 1;
pub(crate) const DS_STATE_ALLOW_APPEND: u32 = 2;
pub(crate) const DS_STATE_ALLOW_DELETE: u32 = 4;

pub(crate) const MAGIC_CELLS: u32 = 1_465_144_148; // SaveDSCell / LoadDSCell

pub(crate) const DEFAULT_ROW_HEIGHT: i32 = 70; // 7.0 mm (in 0.1 mm)
pub(crate) const DEFAULT_COL_WIDTH: i32 = 260; // 26.0 mm (in 0.1 mm)
pub(crate) const DEFAULT_FONT_SIZE: i32 = 40; // 4.0 mm (in 0.1 mm)
pub(crate) const DEFAULT_EXTRA: i32 = 9; // 0.9 mm (in 0.1 mm)

pub(crate) const TYPE_PRINT_INF: DataType = 0x0001_0028; // 打印设置信息 (type 39)
pub(crate) const WM_EL_SET_UNIT_NAME: u32 = 0x806F;

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
pub(crate) mod ds_w32;
mod win_helpers;
mod print_cell;
mod provider;
mod registry;
mod unit;
mod commands;
#[cfg(all(test, windows))]
pub(crate) mod test_support;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use win_helpers::*;
pub(crate) use print_cell::*;
pub(crate) use provider::*;
pub(crate) use registry::*;
use unit::*;
pub(crate) use commands::*;

// 9. Unit Interface Export & TYPE_INFO

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DataSrc,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_datasrc))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_datasrc,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_datasrc,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_datasrc,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_datasrc))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(41);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("数据源"),
    eg_name: edk::cstr!("DataSrc"),
    explain: edk::cstr!("数据源提供对各种来源数据的统一操作接口。数据源组件各个按钮的含义分别是：到首记录、到上一记录、到下一记录、到尾记录、添加新记录、删除当前记录"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x80000u32),
    unit_bmp_id: 1136,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 12,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
