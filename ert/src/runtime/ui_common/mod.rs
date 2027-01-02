//! Adaptive container reflection (`'EDKR'`), alpha-blended image drawing, icon/region builders,
//! binary property archive, Pure-Win32 FFI, and hidden `_EL_HideOwner` management for `ert` UI components.

mod archive;
#[cfg(windows)]
mod graphics;
#[cfg(windows)]
mod reflect;
#[cfg(windows)]
pub mod w32;
#[cfg(windows)]
mod win_ui;

pub use archive::*;
pub(crate) use crate::runtime::legacy_text::decode_legacy_gbk;
#[cfg(windows)]
pub use graphics::*;
#[cfg(windows)]
pub use reflect::{handle_container_reflect, mark_reflected_handled};
#[cfg(windows)]
pub use win_ui::*;
#[cfg(windows)]
pub(crate) use win_ui::apply_control_font;

// Common Constants, UnitKindTag & Private Coordination Messages

pub const CLR_DEFAULT: u32 = 0xFF00_0000;
pub const CLR_INVALID: u32 = 0xFFFF_FFFF;

pub mod kind_tag {
    pub const NONE: u32 = 0;
    pub const WIN_FORM: u32 = 0x4B57_4630; // 'KWF0' (type 0)
    pub const EDIT_BOX: u32 = 0x4B45_4434; // 'KED4' (type 4)
    pub const LABEL: u32 = 0x4B4C_4239; // 'KLB9' (type 9)
    pub const BUTTON: u32 = 0x4B42_5441; // 'KBTA' (type 10)
    pub const FOREIGN: u32 = 0x4B46_4F52; // 'KFOR' (foreign 1007 HWND)
}

/// Private Win32 messages shared between `window.rs`, child controls, and `class_window_*` methods.
pub const K_MSG_TRAY_CALLBACK: u32 = 0x8000 + 100; // WM_APP + 100
pub const K_MSG_DESTROY_FORM: u32 = 0x8000 + 101; // WM_APP + 101
pub const K_MSG_DIALOG_KEY: u32 = 0x8000 + 102; // WM_APP + 102
pub const K_MSG_SET_TRAY_ICON: u32 = 0x8000 + 103; // WM_APP + 103
pub const K_MSG_SET_TOPMOST: u32 = 0x8000 + 104; // WM_APP + 104

#[cfg(windows)]
pub use edk::ui::win32::{
    is_reflected_msg, reflect_msg, unreflect_msg, EDK_REFLECT_MAGIC, WM_EDK_QUERY_REFLECT,
    WM_EDK_REFLECT_BASE,
};

#[cfg(test)]
mod runtime_text_tests {
    use super::*;
    #[cfg(windows)]
    use core::mem::size_of;

    #[test]
    fn decode_runtime_text_keeps_utf8_regardless_of_process_acp() {
        assert_eq!(decode_runtime_text(b""), "");
        assert_eq!(decode_runtime_text("你好，世界😀".as_bytes()), "你好，世界😀");
        assert_eq!(decode_runtime_text("数独计算器 - 提示".as_bytes()), "数独计算器 - 提示");
        // Legacy invalid-UTF-8 GBK bytes still fall back cleanly instead of garbling.
        assert_eq!(decode_runtime_text(b"\xD6\xD0\xCE\xC4"), "中文");
    }

    #[cfg(windows)]
    #[test]
    fn create_font_from_bytes_rejects_all_zero_logfont_and_accepts_valid() {
        assert!(create_font_from_bytes(&[]).is_null());
        assert!(create_font_from_bytes(&[0u8; 60]).is_null());

        let mut lfa: w32::LOGFONTA = unsafe { core::mem::zeroed() };
        lfa.lfHeight = -12;
        lfa.lfWeight = 400;
        for (dst, &src) in lfa.lfFaceName.iter_mut().zip(b"SimSun".iter()) {
            *dst = src;
        }
        let raw = unsafe {
            core::slice::from_raw_parts(
                (&lfa as *const w32::LOGFONTA) as *const u8,
                size_of::<w32::LOGFONTA>(),
            )
        };
        let hf = create_font_from_bytes(raw);
        assert!(!hf.is_null());
        unsafe { w32::DeleteObject(hf) };
    }

    #[cfg(windows)]
    #[test]
    fn short_rgba_buffers_fail_safely_in_graphics_builders() {
        let malformed = crate::runtime::image::ImageRgba {
            width: 8,
            height: 8,
            rgba: vec![255u8; 4], // deliberately shorter than 8*8*4
            format: crate::runtime::image::ImageFormat::Bmp,
            has_alpha: false,
            hotspot_x: 0,
            hotspot_y: 0,
        };
        assert!(create_hbitmap_premul(&malformed).is_null());
        assert!(create_hbitmap_flattened(&malformed, 0).is_null());
        assert!(create_hicon_from_rgba(&malformed, false).is_null());
        assert!(create_region_from_image(&malformed, CLR_DEFAULT).is_null());
    }
}
