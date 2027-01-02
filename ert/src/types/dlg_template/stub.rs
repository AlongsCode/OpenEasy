use core::ffi::c_void;

use edk::abi::MDataInf;

pub fn do_modal(_: &[MDataInf]) -> i32 {
    -1
}
pub fn create_modeless(_: &[MDataInf]) -> usize {
    0
}
pub fn get_item(_: usize, _: i32) -> usize {
    0
}
pub fn get_item_text(_: usize, _: i32) -> String {
    String::new()
}
pub fn set_item_text(_: usize, _: i32, _: &str) -> bool {
    false
}
pub fn end_dialog_hwnd(_: *mut c_void, _: i32) -> bool {
    false
}
pub fn chk_clear(_: usize, _: i32) {}
pub fn chk_add(_: usize, _: i32, _: &str, _: i32, _: bool, _: bool) -> i32 {
    -1
}
pub fn chk_count(_: usize, _: i32) -> i32 {
    0
}
pub fn chk_get_cur_sel(_: usize, _: i32) -> i32 {
    -1
}
pub fn chk_set_cur_sel(_: usize, _: i32, _: i32) -> bool {
    false
}
pub fn chk_get_data(_: usize, _: i32, _: i32) -> i32 {
    0
}
pub fn chk_is_checked(_: usize, _: i32, _: i32) -> bool {
    false
}
pub fn chk_set_checked(_: usize, _: i32, _: i32, _: bool) -> bool {
    false
}
pub fn chk_set_enabled(_: usize, _: i32, _: i32, _: bool) -> bool {
    false
}
