use edk::abi::*;

static METHODS: [i32; 7] = [5, 6, 7, 8, 9, 10, 11];
static FIELDS: [LibDataTypeElement; 1] = [LibDataTypeElement {
    state: ElementState::HIDDEN,
    ..edk::edk_struct_field!(
        "上次进度提示",
        "LastProgress",
        SDT_TEXT,
        "最近一次处理的文件名。"
    )
}];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("ZIP压缩类"),
    eg_name: edk::cstr!("ZipArchive"),
    explain: edk::cstr!("独立于窗口的 ZIP 压缩和解压类。可在并发任务中使用各自的实例。"),
    cmd_count: METHODS.len() as i32,
    cmds_index: METHODS.as_ptr(),
    state: dt_os(OsFlag::ALL),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: FIELDS.len() as i32,
    element_begin: FIELDS.as_ptr(),
};
