//! 数据类型 13「音效」 (SoundEffectType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 4] = [
    edk::edk_enum_item!("混合", "SoundEffectMixed", -2, ""),
    edk::edk_enum_item!("无声音", "SoundNone", 0, ""),
    edk::edk_enum_item!("停止前一声音", "SoundStopPrevious", 1, ""),
    edk::edk_enum_item!("外部声音文件", "SoundFile", 2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("音效"),
    eg_name: edk::cstr!("SoundEffectType"),
    explain: edk::cstr!("音效类型"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 4,
    element_begin: ELEMENTS.as_ptr(),
};
