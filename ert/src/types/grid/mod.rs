//! 数据类型 40「表格」 (Grid, `type_id = 40 / 0x00010029`)
//! copy/paste, and Win32 GDI paginated printing & print preview.

use core::ffi::{c_char, c_void};
use core::mem::{size_of, transmute};
use core::ptr;
#[cfg(windows)]
use std::collections::HashSet;
use std::sync::{Arc, OnceLock};

use edk::abi::*;

use crate::types::data_src::{
    self, DataProvider, DsNotifyKind, NormalProvider, SharedDataSource, SharedProvider,
    CELL_PIC_DATA, CELL_PIC_FILE, CELL_TEXT, DEFAULT_COL_WIDTH, DEFAULT_FONT_SIZE,
    DEFAULT_ROW_HEIGHT, FONT_BOLD, FONT_ITALIC, FONT_STRIKEOUT, FONT_UNDERLINE, KIND_GRID,
    LINE_BOTTOM, LINE_CROSS, LINE_DOUBLE_SLASH, LINE_LEFT, LINE_RIGHT, LINE_SLASH, LINE_TOP,
    WM_EL_SET_UNIT_NAME,
};
use crate::types::type_ids::OWNER_GRID;

#[cfg(windows)]
use crate::runtime::image;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, create_hbitmap_premul, cstr_to_string, draw_image_mode,
    ensure_window_class_registered, fire_unit_event_full, notify_unit_destroyed, w32,
    write_cstring_cache, PropReader, PropWriter, ScopedHFont, CLR_DEFAULT,
};
#[cfg(not(windows))]
use crate::runtime::ui_common::{PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::ds_w32;

mod commands;
#[cfg(windows)]
mod events;
#[cfg(windows)]
mod layout;
#[cfg(windows)]
mod paint;
#[cfg(windows)]
mod state;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use commands::*;
#[cfg(windows)]
use events::*;
#[cfg(windows)]
use paint::*;
#[cfg(windows)]
use state::*;

// 0. Static Metadata (Exact parity with E-Language krnln Grid)

static PROPERTIES: [UnitProperty; 18] = edk::edk_host_public_props![
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("表格线颜色", "LineColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("缩放比", "Scale", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定显示表格时所使用的缩放百分比，值在 20 到 1000 之间"),
    edk::edk_unit_prop!("允许选择块", "EnableSelection", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许操作者选择表格单元格区域"),
    edk::edk_unit_prop!("显示标尺", "ShowRuler", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("显示空表格线", "ShowHide", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否用虚线显示空表格线"),
    edk::edk_unit_prop!("禁止调整行高", "DisableResizeRow", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否禁止操作者调整表格行高"),
    edk::edk_unit_prop!("禁止调整列宽", "DisableResizeCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否禁止操作者调整表格列宽"),
    edk::edk_unit_prop!("允许粘贴扩展", "AutoExtend", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定当粘贴表格数据时，如果现行表格尺寸无法容纳，是否允许自动扩展"),
];

static EVENTS: [EventInfo2; 6] = [
    edk::edk_event2!("光标位置改变", "当操作者改变了光标位置后会产生本事件"),
    edk::edk_event2!("选择行列数改变", "当操作者更改了当前被选择区域的行列数时会产生本事件"),
    edk::edk_event2!(
        "内容被改变",
        "当操作者修改了单元格内容时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [
            edk::edk_event_arg2!("行号", "参数值记录内容被改变的单元格区首行号", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("列号", "参数值记录内容被改变的单元格区首列号", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("行数", "参数值记录内容被改变的表格行数目", EventArgState::NONE, SDT_INT),
            edk::edk_event_arg2!("列数", "参数值记录内容被改变的表格列数目", EventArgState::NONE, SDT_INT),
        ],
        SDT_NULL
    ),
    edk::edk_event2!(
        "行高被改变",
        "当操作者调整了表格行行高时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [edk::edk_event_arg2!(
            "行号",
            "参数值记录行高被改变的表格行号",
            EventArgState::NONE,
            SDT_INT
        )],
        SDT_NULL
    ),
    edk::edk_event2!(
        "列宽被改变",
        "当操作者调整了表格列列宽时即产生此事件",
        EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
        [edk::edk_event_arg2!(
            "列号",
            "参数值记录列宽被改变的表格列号",
            EventArgState::NONE,
            SDT_INT
        )],
        SDT_NULL
    ),
    edk::edk_event2!("尺寸被扩展", "当操作者粘贴来自剪贴板的表格单元数据时，如果为了容纳该数据自动扩展了表格尺寸，即产生此事件"),
];

// 1. Exact CPIGrid v1 Binary Wire Layout

#[derive(Clone, Debug, PartialEq, Eq)]
struct GridProps {
    data_source_name: String,
    line_color: u32,
    back_color: u32,
    scale: i32,
    enable_sel: i32,
    show_ruler: i32,
    show_hide: i32,
    disable_resize_row: i32,
    disable_resize_col: i32,
    auto_extend: i32,
}

impl Default for GridProps {
    fn default() -> Self {
        Self {
            data_source_name: String::new(),
            line_color: 0x0000_0000,
            back_color: 0x00FF_FFFF,
            scale: 100,
            enable_sel: 1,
            show_ruler: 1,
            show_hide: 1,
            disable_resize_row: 0,
            disable_resize_col: 0,
            auto_extend: 1,
        }
    }
}

impl GridProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        let Some(lc) = rd.read_u32() else { self.reset(); return false; };
        let Some(bc) = rd.read_u32() else { self.reset(); return false; };
        let Some(sc) = rd.read_i32() else { self.reset(); return false; };
        let Some(es) = rd.read_i32() else { self.reset(); return false; };
        let Some(sr) = rd.read_i32() else { self.reset(); return false; };
        let Some(sh) = rd.read_i32() else { self.reset(); return false; };
        let Some(drr) = rd.read_i32() else { self.reset(); return false; };
        let Some(drc) = rd.read_i32() else { self.reset(); return false; };
        let Some(ae) = rd.read_i32() else { self.reset(); return false; };
        let Some(dsn) = rd.read_string(false) else { self.reset(); return false; };
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        self.line_color = lc;
        self.back_color = bc;
        self.scale = sc.clamp(20, 1000);
        self.enable_sel = if es != 0 { 1 } else { 0 };
        self.show_ruler = if sr != 0 { 1 } else { 0 };
        self.show_hide = if sh != 0 { 1 } else { 0 };
        self.disable_resize_row = if drr != 0 { 1 } else { 0 };
        self.disable_resize_col = if drc != 0 { 1 } else { 0 };
        self.auto_extend = if ae != 0 { 1 } else { 0 };
        self.data_source_name = dsn;
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_u32(self.line_color);
        wr.write_u32(self.back_color);
        wr.write_i32(self.scale);
        wr.write_i32(self.enable_sel);
        wr.write_i32(self.show_ruler);
        wr.write_i32(self.show_hide);
        wr.write_i32(self.disable_resize_row);
        wr.write_i32(self.disable_resize_col);
        wr.write_i32(self.auto_extend);
        wr.write_string(&self.data_source_name);
    }
}

// 4. Unit Interface Export & TYPE_INFO

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Grid,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_grid))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_grid,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_grid,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_grid,
                    ))
                }
                InterfaceId::IS_NEED_THIS_KEY => {
                    Some(transmute::<PfnIsNeedThisKey, PfnInterface>(
                        is_need_this_key_grid,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_grid))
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


const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(OWNER_GRID);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("表格"),
    eg_name: edk::cstr!("Grid"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1022,
    event_count: 6,
    event_begin: EVENTS.as_ptr(),
    property_count: 18,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
