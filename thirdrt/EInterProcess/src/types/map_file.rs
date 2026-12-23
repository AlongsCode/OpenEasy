//! 数据类型 2「内存映射文件」 (MapFile)

use edk::abi::*;

static CMDS_INDEX: [i32; 9] = [17, 18, 19, 20, 21, 22, 23, 24, 25];

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "映射文件指针",
    "MapFileData",
    SDT_INT,
    "无",
    ElementState::HIDDEN,
    0
)];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("内存映射文件"),
    eg_name: edk::cstr!("MapFile"),
    explain: edk::cstr!("该数据类型提供对内存映射文件的创建，读写操作的支持"),
    cmd_count: 9,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};
