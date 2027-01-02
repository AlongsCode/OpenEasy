//! `SysAnimate32` / 定时器 Win32 声明与 `AnimateBoxState` 双引擎播放状态管理。

use core::ptr;

use edk::abi::Handle;

use crate::runtime::image::{self, ImageFormat, ImageRgba};
use crate::runtime::ui_common::{
    create_hbitmap_premul, draw_image_mode, w32, ScopedHBitmap, ScopedHDC,
};

use super::gif::decode_gif_animation;
use super::props::AnimateProps;

pub(super) const ANIM_TIMER_ID: usize = 1021;

#[allow(dead_code, non_camel_case_types, non_snake_case)]
pub(super) mod anim_w32 {
    use core::ffi::c_void;

    use crate::runtime::ui_common::w32;

    pub const ACS_CENTER: u32 = 0x0001;
    pub const ACS_TRANSPARENT: u32 = 0x0002;

    pub const WM_TIMER: u32 = 0x0113;
    pub const WM_USER: u32 = 0x0400;
    pub const ACM_PLAY: u32 = WM_USER + 101;
    pub const ACM_STOP: u32 = WM_USER + 102;
    pub const ACM_OPENW: u32 = WM_USER + 103;

    pub const SRCAND: u32 = 0x0088_00C6;
    pub const SRCPAINT: u32 = 0x00EE_0086;
    pub const ROP_DSNA: u32 = 0x0022_0326;

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct BITMAP {
        pub bmType: i32,
        pub bmWidth: i32,
        pub bmHeight: i32,
        pub bmWidthBytes: i32,
        pub bmPlanes: u16,
        pub bmBitsPixel: u16,
        pub bmBits: *mut c_void,
    }

    impl Default for BITMAP {
        fn default() -> Self {
            Self {
                bmType: 0,
                bmWidth: 0,
                bmHeight: 0,
                bmWidthBytes: 0,
                bmPlanes: 0,
                bmBitsPixel: 0,
                bmBits: core::ptr::null_mut(),
            }
        }
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn SetTimer(
            hwnd: w32::HWND,
            n_id_event: w32::UINT_PTR,
            u_elapse: w32::UINT,
            lp_timer_func: *const c_void,
        ) -> w32::UINT_PTR;
        pub fn KillTimer(hwnd: w32::HWND, u_id_event: w32::UINT_PTR) -> w32::BOOL;
        pub fn LoadImageW(
            hinst: w32::HINSTANCE,
            name: *const u16,
            img_type: w32::UINT,
            cx: i32,
            cy: i32,
            fu_load: w32::UINT,
        ) -> *mut c_void;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
        pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
        pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> w32::COLORREF;
    }
}

pub(super) struct DecodedFrameGdi {
    bmp: ScopedHBitmap,
    delay_ms: u32,
    has_alpha: bool,
}

pub(super) struct AnimateBoxState {
    pub(super) hwnd: Handle,
    pub(super) in_design_mode: bool,
    pub(super) props: AnimateProps,
    pub(super) file_cache: Vec<u8>,
    pub(super) image_mode: bool,
    img_w: i32,
    img_h: i32,
    pub(super) frames: Vec<DecodedFrameGdi>,
    pub(super) cur_frame: usize,
    pub(super) loops_completed: i32,
    timer_active: bool,
}

impl AnimateBoxState {
    pub(super) fn new(props: AnimateProps, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            in_design_mode,
            props,
            file_cache: Vec::new(),
            image_mode: false,
            img_w: 0,
            img_h: 0,
            frames: Vec::new(),
            cur_frame: 0,
            loops_completed: 0,
            timer_active: false,
        }
    }

    pub(super) fn stop_image_timer(&mut self) {
        if self.timer_active && !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            unsafe {
                anim_w32::KillTimer(self.hwnd, ANIM_TIMER_ID);
            }
        }
        self.timer_active = false;
    }

    fn clear_image_mode(&mut self) {
        self.stop_image_timer();
        self.frames.clear();
        self.img_w = 0;
        self.img_h = 0;
        self.cur_frame = 0;
        self.loops_completed = 0;
        self.image_mode = false;
    }

    pub(super) fn schedule_next_frame(&mut self) {
        self.stop_image_timer();
        if !self.image_mode
            || self.frames.len() <= 1
            || self.props.play == 0
            || self.props.play_count == 0
        {
            return;
        }
        if self.props.play_count > 0 && self.loops_completed >= self.props.play_count {
            return;
        }
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let delay = self.frames[self.cur_frame].delay_ms.max(20);
        if unsafe { anim_w32::SetTimer(self.hwnd, ANIM_TIMER_ID, delay, ptr::null()) } != 0 {
            self.timer_active = true;
        }
    }

    pub(super) unsafe fn start_playback(&mut self) {
        if self.in_design_mode || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        if self.image_mode {
            self.loops_completed = 0;
            self.cur_frame = 0;
            if self.props.play != 0 {
                self.schedule_next_frame();
            } else {
                self.stop_image_timer();
            }
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
            return;
        }
        if self.props.play != 0 {
            let lparam = ((0xFFFFu32 << 16) as usize) as isize;
            w32::SendMessageW(
                self.hwnd,
                anim_w32::ACM_PLAY,
                (self.props.play_count as u32) as usize,
                lparam,
            );
        } else {
            w32::SendMessageW(self.hwnd, anim_w32::ACM_STOP, 0, 0);
        }
    }

    pub(super) unsafe fn open_media(&mut self) {
        if self.in_design_mode || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        self.clear_image_mode();

        if self.props.file.is_empty() {
            w32::SendMessageW(self.hwnd, anim_w32::ACM_OPENW, 0, 0);
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
            return;
        }

        if let Ok(raw) = std::fs::read(&self.props.file) {
            if !raw.is_empty() && raw.len() <= 64 * 1024 * 1024 {
                let fmt = image::sniff_format(&raw);
                if fmt != ImageFormat::Unknown {
                    w32::SendMessageW(self.hwnd, anim_w32::ACM_OPENW, 0, 0);
                    if fmt == ImageFormat::Gif {
                        if let Some(anim) = decode_gif_animation(&raw) {
                            self.img_w = anim.width as i32;
                            self.img_h = anim.height as i32;
                            self.frames.reserve(anim.frames.len());
                            for f in anim.frames {
                                let tmp = ImageRgba {
                                    width: anim.width,
                                    height: anim.height,
                                    format: ImageFormat::Gif,
                                    has_alpha: f.has_alpha,
                                    hotspot_x: 0,
                                    hotspot_y: 0,
                                    rgba: f.rgba,
                                };
                                let bmp = ScopedHBitmap::new(create_hbitmap_premul(&tmp));
                                if bmp.is_valid() {
                                    self.frames.push(DecodedFrameGdi {
                                        bmp,
                                        delay_ms: f.delay_ms.max(20),
                                        has_alpha: f.has_alpha,
                                    });
                                }
                            }
                        }
                    }
                    if self.frames.is_empty() {
                        if let Some(single) = image::decode(&raw, 32) {
                            if !single.is_empty() {
                                self.img_w = single.width as i32;
                                self.img_h = single.height as i32;
                                let bmp = ScopedHBitmap::new(create_hbitmap_premul(&single));
                                if bmp.is_valid() {
                                    self.frames.push(DecodedFrameGdi {
                                        bmp,
                                        delay_ms: 100,
                                        has_alpha: single.has_alpha,
                                    });
                                }
                            }
                        }
                    }
                    if !self.frames.is_empty() {
                        self.image_mode = true;
                        self.cur_frame = 0;
                        self.loops_completed = 0;
                        if self.props.play != 0 {
                            self.schedule_next_frame();
                        }
                        w32::InvalidateRect(self.hwnd, ptr::null(), 1);
                        return;
                    }
                }
            }
        }

        // Native Win32 SysAnimate32 AVI engine (*W).
        let wpath = edk::ui::to_wide_nul(&self.props.file);
        if w32::SendMessageW(
            self.hwnd,
            anim_w32::ACM_OPENW,
            0,
            wpath.as_ptr() as isize,
        ) != 0
            && self.props.play != 0
        {
            let lparam = ((0xFFFFu32 << 16) as usize) as isize;
            w32::SendMessageW(
                self.hwnd,
                anim_w32::ACM_PLAY,
                (self.props.play_count as u32) as usize,
                lparam,
            );
        }
    }

    pub(super) unsafe fn paint_image_frame(&self, hdc: Handle, client: w32::RECT) {
        let cw = client.right - client.left;
        let ch = client.bottom - client.top;
        if cw <= 0 || ch <= 0 {
            return;
        }

        let mem_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
        let mem_bmp = ScopedHBitmap::new(anim_w32::CreateCompatibleBitmap(hdc, cw, ch));
        let mut target = hdc;
        let mut old_bmp: Handle = ptr::null_mut();
        let mut draw_rc = client;
        if mem_dc.is_valid() && mem_bmp.is_valid() {
            old_bmp = w32::SelectObject(mem_dc.get(), mem_bmp.get());
            target = mem_dc.get();
            draw_rc = w32::RECT {
                left: 0,
                top: 0,
                right: cw,
                bottom: ch,
            };
        }

        let bg = w32::GetSysColor(w32::COLOR_BTNFACE);
        let mode = if self.props.center != 0 { 2 } else { 0 }; // 2=CenterFit, 0=TopLeft

        if let Some(f) = self.frames.get(self.cur_frame) {
            if f.bmp.is_valid() {
                let use_alpha = f.has_alpha && self.props.transparent != 0;
                draw_image_mode(
                    target,
                    f.bmp.get(),
                    self.img_w,
                    self.img_h,
                    use_alpha,
                    draw_rc,
                    Some(draw_rc),
                    mode,
                    bg,
                    true,
                );
            } else {
                w32::FillRect(target, &draw_rc, w32::GetSysColorBrush(w32::COLOR_BTNFACE));
            }
        } else {
            w32::FillRect(target, &draw_rc, w32::GetSysColorBrush(w32::COLOR_BTNFACE));
        }

        if target == mem_dc.get() {
            w32::BitBlt(
                hdc,
                client.left,
                client.top,
                cw,
                ch,
                mem_dc.get(),
                0,
                0,
                w32::SRCCOPY,
            );
            w32::SelectObject(mem_dc.get(), old_bmp);
        }
    }
}

impl Drop for AnimateBoxState {
    fn drop(&mut self) {
        self.stop_image_timer();
    }
}
