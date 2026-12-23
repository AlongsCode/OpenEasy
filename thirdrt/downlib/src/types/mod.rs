//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。

pub mod download;
pub mod ftp_upload;
pub mod ftp_assistant;
pub mod task_param;
pub mod down_const;

#[allow(dead_code)]
pub static TYPES: edk::SyncTable<[edk::abi::LibDataTypeInfo; 5]> = edk::SyncTable::new(edk::library::with_android_types([
    download::TYPE_INFO,
    ftp_upload::TYPE_INFO,
    ftp_assistant::TYPE_INFO,
    task_param::TYPE_INFO,
    down_const::TYPE_INFO,
]));

pub fn init_text_defaults() {
    unsafe {
        let table = &mut *TYPES.get();
        task_param::init_text_defaults(&mut table[3]);
    }
}
