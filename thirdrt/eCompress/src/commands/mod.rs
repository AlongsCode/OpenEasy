//! 支持库命令表（按原库 0..N-1 顺序注册）。

pub mod class_zip_bin_to_zip;
pub mod class_zip_folder_to_zip;
pub mod class_zip_get_zip_info;
pub mod class_zip_zip_to_folder;
pub mod fn_set_as_utf8;
mod zip_archive;
mod zip_entry_count;

pub const COMMANDS: [edk::CmdEntry; 13] = [
    class_zip_folder_to_zip::CMD,
    class_zip_bin_to_zip::CMD,
    class_zip_zip_to_folder::CMD,
    class_zip_get_zip_info::CMD,
    fn_set_as_utf8::CMD,
    zip_archive::PACK,
    zip_archive::BYTES,
    zip_archive::UNPACK,
    zip_archive::HINT,
    zip_archive::PACK_ASYNC,
    zip_archive::BYTES_ASYNC,
    zip_archive::UNPACK_ASYNC,
    zip_entry_count::CMD,
];
