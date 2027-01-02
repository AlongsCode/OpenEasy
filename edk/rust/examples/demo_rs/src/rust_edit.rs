//! 原生 Win32 `"Edit"` 组件包装示例："Rust编辑框"（`RustEditBox`）。
//! 使用 `wrap_hwnd_or_fallback_with_id`、`SetWindowSubclass` 与自适应消息反射。

use core::ptr;

#[cfg(windows)]
use edk::abi::{InterfaceId, PfnInterface};
use edk::abi::{
    DataTypeState, Dword, EventInfo2, LibDataTypeInfo, PropertyKind, UnitProperty, UnitRef,
};
use edk::props::{PropReader, PropWriter};
use edk::ui::HOST_PUBLIC_PROPS;
use edk::{cstr, edk_cmd, edk_event2, edk_unit_interface, edk_unit_prop};

#[cfg(windows)]
mod win_impl;

pub const RUST_EDIT_BMP_ID: Dword = 1002;
const PROP_ARCHIVE_VERSION: u32 = 1;
pub const CLR_DEFAULT: u32 = 0xFF00_0000;
const DEFAULT_PLACEHOLDER: &str = "请输入内容...";
#[cfg(windows)]
pub(self) const PASSWORD_BULLET_CHAR: usize = 0x25CF; // Unicode '●'

/// Serializable property block for `RustEditBox`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct RustEditProps {
    pub text: String,
    pub placeholder: String,
    pub text_color: u32,
    pub bg_color: u32,
    pub read_only: bool,
    pub password_mode: bool,
    pub max_length: i32,
    pub multiline: bool,
}

impl Default for RustEditProps {
    fn default() -> Self {
        Self {
            text: String::new(),
            placeholder: DEFAULT_PLACEHOLDER.to_string(),
            text_color: CLR_DEFAULT,
            bg_color: CLR_DEFAULT,
            read_only: false,
            password_mode: false,
            max_length: 0,
            multiline: false,
        }
    }
}

impl RustEditProps {
    pub fn from_bytes(bytes: &[u8]) -> Self {
        if bytes.is_empty() {
            return Self::default();
        }
        let mut r = PropReader::new(bytes);
        match r.read_u32() {
            Some(v) if v >= 1 => {}
            _ => return Self::default(),
        }
        let text = r.read_utf8_string().unwrap_or_default();
        let placeholder = r
            .read_utf8_string()
            .unwrap_or_else(|| DEFAULT_PLACEHOLDER.to_string());
        let text_color = r.read_u32().unwrap_or(CLR_DEFAULT);
        let bg_color = r.read_u32().unwrap_or(CLR_DEFAULT);
        let read_only = r.read_u8().unwrap_or(0) != 0;
        let password_mode = r.read_u8().unwrap_or(0) != 0;
        let max_length = r.read_i32().unwrap_or(0).max(0);
        let multiline = r.read_u8().unwrap_or(0) != 0;
        Self {
            text,
            placeholder,
            text_color,
            bg_color,
            read_only,
            password_mode,
            max_length,
            multiline,
        }
    }

    pub fn to_writer(&self) -> PropWriter {
        let mut w = PropWriter::with_capacity(64 + self.text.len() + self.placeholder.len());
        w.write_u32(PROP_ARCHIVE_VERSION);
        w.write_utf8_string(&self.text);
        w.write_utf8_string(&self.placeholder);
        w.write_u32(self.text_color);
        w.write_u32(self.bg_color);
        w.write_u8(u8::from(self.read_only));
        w.write_u8(u8::from(self.password_mode));
        w.write_i32(self.max_length.max(0));
        w.write_u8(u8::from(self.multiline));
        w
    }
}

static RUST_EDIT_PROPS: [UnitProperty; 16] = [
    HOST_PUBLIC_PROPS[0],
    HOST_PUBLIC_PROPS[1],
    HOST_PUBLIC_PROPS[2],
    HOST_PUBLIC_PROPS[3],
    HOST_PUBLIC_PROPS[4],
    HOST_PUBLIC_PROPS[5],
    HOST_PUBLIC_PROPS[6],
    HOST_PUBLIC_PROPS[7],
    edk_unit_prop!(
        "内容",
        "Text",
        "编辑框当前 UTF-8 文本内容（支持 Emoji）",
        PropertyKind::TEXT
    ),
    edk_unit_prop!(
        "提示文本",
        "Placeholder",
        "内容为空时显示的占位提示文本（EM_SETCUEBANNER）",
        PropertyKind::TEXT
    ),
    edk_unit_prop!(
        "文本颜色",
        "TextColor",
        "前景文字颜色（支持可编辑与只读状态）",
        PropertyKind::COLOR
    ),
    edk_unit_prop!(
        "背景颜色",
        "BackColor",
        "背景填充颜色（支持可编辑与只读状态）",
        PropertyKind::COLOR_BACK
    ),
    edk_unit_prop!(
        "是否只读",
        "ReadOnly",
        "为真时禁止用户编辑内容（EM_SETREADONLY）",
        PropertyKind::BOOL
    ),
    edk_unit_prop!(
        "密码模式",
        "PasswordMode",
        "为真时以 Unicode 圆点 '●' (U+25CF) 掩码显示内容",
        PropertyKind::BOOL
    ),
    edk_unit_prop!(
        "最大长度",
        "MaxLength",
        "允许输入的最大字符数（0 表示使用系统默认上限）",
        PropertyKind::INT
    ),
    edk_unit_prop!(
        "多行模式",
        "MultiLine",
        "为真时启用多行编辑与垂直滚动条（修改后重建窗口）",
        PropertyKind::BOOL
    ),
];

static RUST_EDIT_EVENTS: [EventInfo2; 2] = [
    edk_event2!("内容被改变", "当编辑框内的文本内容发生变化时触发（EN_CHANGE）"),
    edk_event2!("回车被按下", "单行运行模式下按下回车键（VK_RETURN）时触发"),
];

/// Command indices in `demo_rs` belonging to type `3` (`Rust编辑框`):
/// `[8]` = `追加文本` (`demo_rs_fnEditAppend`), `[9]` = `清空内容` (`demo_rs_fnEditClear`).
static RUST_EDIT_CMD_INDICES: [i32; 2] = [8, 9];

// ============================================================================
// Member Methods (Slots [8] and [9], bound to local type index 3 `Rust编辑框`)
// ============================================================================

/// [8] `Rust编辑框.追加文本 (append_text)` — appends UTF-8 text via `EM_SETSEL` + `EM_REPLACESEL`.
#[edk_cmd(
    name = "追加文本",
    eg = "append_text",
    explain = "向 Rust 编辑框末尾追加指定 UTF-8 文本并触发内容被改变事件",
    symbol = "demo_rs_fnEditAppend",
    owner_type = 3
)]
pub fn edit_append(
    unit: UnitRef,
    #[arg(name = "欲追加文本", explain = "要追加到编辑框末尾的 UTF-8 文本")] text: &str,
) {
    #[cfg(windows)]
    win_impl::append_text_impl(unit, text);
    #[cfg(not(windows))]
    let _ = (unit, text);
}

/// [9] `Rust编辑框.清空内容 (clear_text)` — clears all text inside the `Rust编辑框`.
#[edk_cmd(
    name = "清空内容",
    eg = "clear_text",
    explain = "清空 Rust 编辑框中的全部文本内容",
    symbol = "demo_rs_fnEditClear",
    owner_type = 3
)]
pub fn edit_clear(unit: UnitRef) {
    #[cfg(windows)]
    win_impl::clear_text_impl(unit);
    #[cfg(not(windows))]
    let _ = unit;
}

// ============================================================================
// Component Interface & Descriptor (`_demo_rs_GetInterface_RustEditBox@4` / x64)
// ============================================================================

edk_unit_interface! {
    pub fn get_interface_rust_edit,
    stem = demo_rs,
    eg = RustEditBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<
                    edk::abi::PfnCreateUnit,
                    PfnInterface,
                >(win_impl::create_rust_edit)),
                InterfaceId::PROPERTY_UPDATE_UI => Some(core::mem::transmute::<
                    edk::abi::PfnPropertyUpdateUi,
                    PfnInterface,
                >(win_impl::property_update_ui_rust_edit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<
                    edk::abi::PfnNotifyPropertyChanged,
                    PfnInterface,
                >(win_impl::notify_property_changed_rust_edit)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetAllPropertyData,
                    PfnInterface,
                >(win_impl::get_all_property_data_rust_edit)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<
                    edk::abi::PfnGetPropertyData,
                    PfnInterface,
                >(win_impl::get_property_data_rust_edit)),
                InterfaceId::IS_NEED_THIS_KEY => Some(core::mem::transmute::<
                    edk::abi::PfnIsNeedThisKey,
                    PfnInterface,
                >(win_impl::is_need_this_key_rust_edit)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<
                    edk::abi::PfnLangCnv,
                    PfnInterface,
                >(win_impl::lang_cnv_rust_edit)),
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

#[cfg(windows)]
const RUST_EDIT_STATE: DataTypeState =
    DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw());

#[cfg(not(windows))]
const RUST_EDIT_STATE: DataTypeState = DataTypeState(
    DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::HIDDEN.raw(),
);

/// `LIB_DATA_TYPE_INFO` descriptor for `"Rust编辑框"` (`RustEditBox`, local type index 3).
pub const RUST_EDIT_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: cstr!("Rust编辑框"),
    eg_name: cstr!("RustEditBox"),
    explain: cstr!("基于原生 Win32 Edit + SetWindowSubclass + 自适应消息反射封装的 Rust 编辑框组件"),
    cmd_count: RUST_EDIT_CMD_INDICES.len() as i32,
    cmds_index: RUST_EDIT_CMD_INDICES.as_ptr(),
    state: RUST_EDIT_STATE,
    unit_bmp_id: RUST_EDIT_BMP_ID,
    event_count: RUST_EDIT_EVENTS.len() as i32,
    event_begin: RUST_EDIT_EVENTS.as_ptr(),
    property_count: RUST_EDIT_PROPS.len() as i32,
    property_begin: RUST_EDIT_PROPS.as_ptr(),
    get_interface: Some(get_interface_rust_edit),
    element_count: 0,
    element_begin: ptr::null(),
};
