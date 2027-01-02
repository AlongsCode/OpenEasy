use edk::abi::LibDataTypeInfo;

#[path = "../types/type_ids.rs"]
pub mod type_ids;
pub use type_ids::*;

#[path = "../types/field_inf.rs"]
pub mod field_inf;
#[path = "../types/json.rs"]
pub mod json;
#[path = "../types/error_info.rs"]
pub mod error_info;
#[path = "../types/timer_obj.rs"]
pub mod timer_obj;

// These four type IDs are encoded in the current command signatures and EDK.
pub static TYPES: edk::SyncTable<[LibDataTypeInfo; 54]> = edk::SyncTable::new({
    let mut entries = [crate::reserved::RESERVED_TYPE; 54];
    entries[OWNER_FIELD_INFO as usize] = field_inf::TYPE_INFO;
    entries[OWNER_JSON as usize] = json::TYPE_INFO;
    entries[OWNER_ERROR_INFO as usize] = error_info::TYPE_INFO;
    entries[OWNER_TIMER_OBJ as usize] = timer_obj::TYPE_INFO;
    edk::library::with_android_types(entries)
});

pub fn init_text_defaults() {}
