use crate::runtime::ui_common::w32;

pub const TCS_BOTTOM: u32 = 0x0002;
pub const TCS_RIGHT: u32 = 0x0002;
pub const TCS_VERTICAL: u32 = 0x0080;
pub const TCS_MULTILINE: u32 = 0x0200;

pub const TCIF_TEXT: u32 = 0x0001;

pub const TCM_FIRST: u32 = 0x1300;
pub const TCM_GETITEMCOUNT: u32 = TCM_FIRST + 4;
pub const TCM_DELETEITEM: u32 = TCM_FIRST + 8;
pub const TCM_DELETEALLITEMS: u32 = TCM_FIRST + 9;
pub const TCM_GETCURSEL: u32 = TCM_FIRST + 11;
pub const TCM_SETCURSEL: u32 = TCM_FIRST + 12;
pub const TCM_GETITEMW: u32 = TCM_FIRST + 60;
pub const TCM_SETITEMW: u32 = TCM_FIRST + 61;
pub const TCM_INSERTITEMW: u32 = TCM_FIRST + 62;

pub const NM_CLICK: u32 = 0u32.wrapping_sub(2);
pub const TCN_FIRST: u32 = 0u32.wrapping_sub(550);
pub const TCN_SELCHANGE: u32 = TCN_FIRST.wrapping_sub(1);
pub const TCN_SELCHANGING: u32 = TCN_FIRST.wrapping_sub(2);
/// 原版易语言设计期通知父窗体同步选择夹子组件显隐的私有消息（`WM_APP + 0x3F2`）。
pub const WM_DESIGNER_CHK_TAB_VISIBLE: u32 = 0x83F2;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct TCITEMW {
    pub mask: u32,
    pub dwState: u32,
    pub dwStateMask: u32,
    pub pszText: *mut u16,
    pub cchTextMax: i32,
    pub iImage: i32,
    pub lParam: isize,
}

impl Default for TCITEMW {
    fn default() -> Self {
        Self {
            mask: 0,
            dwState: 0,
            dwStateMask: 0,
            pszText: core::ptr::null_mut(),
            cchTextMax: 0,
            iImage: 0,
            lParam: 0,
        }
    }
}

#[link(name = "user32")]
extern "system" {
    pub fn IntersectRect(
        lprc_dst: *mut w32::RECT,
        lprc_src1: *const w32::RECT,
        lprc_src2: *const w32::RECT,
    ) -> w32::BOOL;
}
