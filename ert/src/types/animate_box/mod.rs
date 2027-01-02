//! 数据类型 21「影像框」 (AnimateBox)
//! component (`type_id = 21 / 0x00010016`, `kind_tag = 0x4B00_0015`):
//!   native `SysAnimate32` AVI playback plus multi-frame GIF and static image
//!   rendering (`PNG`/`BMP`/`JPG`/`ICO`/`CUR`/`PCX`) via `SetTimer` and `GdiAlphaBlend`.

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod gif;
#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(all(test, windows))]
mod tests;
#[cfg(windows)]
mod unit;

#[cfg(windows)]
const ANIMATE_BOX_KIND_TAG: u32 = 0x4B00_0015;

static PROPERTIES: [UnitProperty; 13] = edk::edk_host_public_props![
    edk::edk_unit_prop!("文件名", "file", PropertyKind::FILE_NAME, PropertyState::OS_WINDOWS, "本属性指定欲播放影像文件的名称", "请输入影像文件的名称：\0影像文件 (*.avi)|*.avi\0avi\00"),
    edk::edk_unit_prop!("居中播放", "center", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("透明背景", "transparent", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("播放", "play", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "如果指定了有效的影像文件，通过改变此属性可控制其播放或停止。如在设计时置本属性为真，运行时影像文件在影像框被创建后即自动开始播放"),
    edk::edk_unit_prop!("播放次数", "PlayCount", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定影像的播放次数。如为 -1，则无限次地循环播放"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = AnimateBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(
                        unit::create_animate_box,
                    ))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed_animate_box,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data_animate_box,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data_animate_box,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(
                        unit::lang_cnv_animate_box,
                    ))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(21);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("影像框"),
    eg_name: edk::cstr!("AnimateBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::CANNOT_GET_FOCUS.raw()
            | DataTypeState::OS_WIN.raw()
            | 0x4000000u32,
    ),
    unit_bmp_id: 1014,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 13,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
