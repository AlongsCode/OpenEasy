use edk::abi::{NotifyParam, NotifyRet};

pub const WIN32_GUID: &[u8] = b"207b557719734aceb6554da832b44d7e";
pub const QUERY_WINDOW_SERVICE: i32 = 0x45525401;
pub const VERSION: u32 = 1;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct WindowService {
    pub size: u32,
    pub version: u32,
    pub notify: Option<unsafe extern "C" fn(i32, NotifyParam, NotifyParam) -> NotifyRet>,
    pub load_archive: Option<unsafe extern "C" fn(*const u8, usize, usize) -> i32>,
    pub load_begin_win: Option<extern "C" fn(u32)>,
    pub message_loop: Option<extern "C" fn(i32)>,
    pub read_property: Option<extern "C" fn(u32, u32, i32, i32) -> i64>,
    pub write_property: Option<extern "C" fn(u32, u32, i32, i32, u64)>,
    pub shutdown: Option<extern "C" fn()>,
}
