//! 数据类型 21「影像框」 (AnimateBox)
//! component (`type_id = 21 / 0x00010016`, `kind_tag = 0x4B00_0015`):
//!   image fallback (`PNG`/`BMP`/`JPG`/`ICO`/`CUR`/`PCX`) with `SetTimer` &
//!   dynamic `GdiAlphaBlend`

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::image::{self, ImageFormat, ImageRgba};
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_lang_cnv_string, create_hbitmap_premul, cstr_to_string,
    draw_image_mode, ensure_common_controls, write_cstring_cache, w32, PropReader, PropWriter,
    ScopedHBitmap, ScopedHDC,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 13] = edk::edk_host_public_props![
    edk::edk_unit_prop!("文件名", "file", PropertyKind::FILE_NAME, PropertyState::OS_WINDOWS, "本属性指定欲播放影像文件的名称", "请输入影像文件的名称：\0影像文件 (*.avi)|*.avi\0avi\00"),
    edk::edk_unit_prop!("居中播放", "center", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("透明背景", "transparent", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("播放", "play", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "如果指定了有效的影像文件，通过改变此属性可控制其播放或停止。如在设计时置本属性为真，运行时影像文件在影像框被创建后即自动开始播放"),
    edk::edk_unit_prop!("播放次数", "PlayCount", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定影像的播放次数。如为 -1，则无限次地循环播放"),
];

#[cfg(windows)]
const ANIMATE_BOX_KIND_TAG: u32 = 0x4B00_0015;
#[cfg(windows)]
const ANIM_TIMER_ID: usize = 1021;

// 1. Private Win32 `SysAnimate32` / Timer / Resource-Bitmap FFI

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod anim_w32 {
    use super::w32;
    use core::ffi::c_void;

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

// 2. Exact `CPIAnimate` v1 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct AnimateProps {
    file: String,
    center: i32,
    transparent: i32,
    play: i32,
    play_count: i32,
}

#[cfg(windows)]
impl Default for AnimateProps {
    fn default() -> Self {
        Self {
            file: String::new(),
            center: 1,
            transparent: 1,
            play: 1,
            play_count: -1,
        }
    }
}

#[cfg(windows)]
impl AnimateProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.center = v;
        }
        if let Some(v) = rd.read_i32() {
            self.transparent = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play = v;
        }
        if let Some(v) = rd.read_i32() {
            self.play_count = v;
        }
        if let Some(s) = rd.read_string(false) {
            self.file = s;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.center);
        wr.write_i32(self.transparent);
        wr.write_i32(self.play);
        wr.write_i32(self.play_count);
        wr.write_string(&self.file);
    }
}

// 3. Pure-Rust Multi-Frame GIF87a/GIF89a Decoder & Design-Mode Bitmap Painter

#[cfg(windows)]
struct DecodedAnimFrame {
    rgba: Vec<u8>,
    delay_ms: u32,
    has_alpha: bool,
}

#[cfg(windows)]
struct DecodedAnimation {
    width: u32,
    height: u32,
    frames: Vec<DecodedAnimFrame>,
}

#[cfg(windows)]
#[inline]
fn le16(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

#[cfg(windows)]
fn decode_gif_animation(data: &[u8]) -> Option<DecodedAnimation> {
    if data.len() < 14
        || &data[0..4] != b"GIF8"
        || (data[4] != b'7' && data[4] != b'9')
        || data[5] != b'a'
    {
        return None;
    }
    let width = le16(data, 6) as u32;
    let height = le16(data, 8) as u32;
    if width == 0 || height == 0 || width > 16_384 || height > 16_384 {
        return None;
    }
    let pixels = (width as u64).checked_mul(height as u64)?;
    if pixels > 64 * 1024 * 1024 {
        return None;
    }
    let canvas_bytes = usize::try_from(pixels.checked_mul(4)?).ok()?;
    let packed = data[10];
    let has_gct = (packed & 0x80) != 0;
    let gct_size = if has_gct { 1usize << ((packed & 7) + 1) } else { 0 };
    let mut pos = 13usize;
    let mut gct: Vec<[u8; 3]> = Vec::new();
    if has_gct {
        if pos + gct_size * 3 > data.len() {
            return None;
        }
        for c in data[pos..pos + gct_size * 3].chunks_exact(3) {
            gct.push([c[0], c[1], c[2]]);
        }
        pos += gct_size * 3;
    }

    let wi = width as usize;
    let hi = height as usize;
    let mut canvas = vec![0u8; canvas_bytes];
    let mut frames = Vec::new();
    let mut trans_idx: Option<u8> = None;
    let mut delay_ms: u32 = 100;
    let mut disposal: u8 = 0;

    while pos < data.len() && frames.len() < 1024 {
        let intro = data[pos];
        pos += 1;
        match intro {
            0x3B => break,
            0x21 => {
                if pos >= data.len() {
                    break;
                }
                let label = data[pos];
                pos += 1;
                if label == 0xF9 && pos + 5 <= data.len() && data[pos] == 4 {
                    let gce_packed = data[pos + 1];
                    disposal = (gce_packed >> 2) & 0x07;
                    let delay_cs = le16(data, pos + 2) as u32;
                    delay_ms = if delay_cs >= 2 { delay_cs * 10 } else { 100 };
                    trans_idx = if (gce_packed & 1) != 0 {
                        Some(data[pos + 4])
                    } else {
                        None
                    };
                }
                while pos < data.len() {
                    let sz = data[pos] as usize;
                    pos += 1;
                    if sz == 0 || pos + sz > data.len() {
                        break;
                    }
                    pos += sz;
                }
            }
            0x2C => {
                if pos + 9 > data.len() {
                    break;
                }
                let left = le16(data, pos) as usize;
                let top = le16(data, pos + 2) as usize;
                let fw = le16(data, pos + 4) as usize;
                let fh = le16(data, pos + 6) as usize;
                let fpacked = data[pos + 8];
                pos += 9;

                let has_lct = (fpacked & 0x80) != 0;
                let interlaced = (fpacked & 0x40) != 0;
                let mut lct: Vec<[u8; 3]> = Vec::new();
                if has_lct {
                    let sz = 1usize << ((fpacked & 7) + 1);
                    if pos + sz * 3 > data.len() {
                        break;
                    }
                    for c in data[pos..pos + sz * 3].chunks_exact(3) {
                        lct.push([c[0], c[1], c[2]]);
                    }
                    pos += sz * 3;
                }
                let pal = if has_lct { &lct } else { &gct };
                if pos >= data.len() {
                    break;
                }
                let min_cs = data[pos];
                pos += 1;
                let mut sub = Vec::new();
                while pos < data.len() {
                    let sz = data[pos] as usize;
                    pos += 1;
                    if sz == 0 {
                        break;
                    }
                    if pos + sz > data.len() {
                        break;
                    }
                    sub.extend_from_slice(&data[pos..pos + sz]);
                    pos += sz;
                }
                let Some(expected) = fw.checked_mul(fh) else {
                    break;
                };
                let Some(indices) = image::lzw_decode_gif(min_cs, &sub, expected) else {
                    break;
                };

                let prev_canvas = if disposal == 3 {
                    Some(canvas.clone())
                } else {
                    None
                };

                let mut write_row = |y_in_frame: usize, idx_row: &[u8]| {
                    let dy = top + y_in_frame;
                    if dy >= hi {
                        return;
                    }
                    for (x, &ci) in idx_row.iter().enumerate() {
                        let dx = left + x;
                        if dx >= wi {
                            continue;
                        }
                        if trans_idx == Some(ci) {
                            continue;
                        }
                        let rgb = pal.get(ci as usize).copied().unwrap_or([0, 0, 0]);
                        let off = (dy * wi + dx) * 4;
                        canvas[off] = rgb[0];
                        canvas[off + 1] = rgb[1];
                        canvas[off + 2] = rgb[2];
                        canvas[off + 3] = 255;
                    }
                };

                if !interlaced {
                    for y in 0..fh {
                        let s = y * fw;
                        if s >= indices.len() {
                            break;
                        }
                        let e = (s + fw).min(indices.len());
                        write_row(y, &indices[s..e]);
                    }
                } else {
                    const STARTS: [usize; 4] = [0, 4, 2, 1];
                    const STEPS: [usize; 4] = [8, 8, 4, 2];
                    let mut src_row = 0usize;
                    for p in 0..4 {
                        let mut y = STARTS[p];
                        while y < fh {
                            let s = src_row * fw;
                            if s >= indices.len() {
                                break;
                            }
                            let e = (s + fw).min(indices.len());
                            write_row(y, &indices[s..e]);
                            src_row += 1;
                            y += STEPS[p];
                        }
                    }
                }

                let has_alpha = canvas.chunks_exact(4).any(|px| px[3] != 255);
                frames.push(DecodedAnimFrame {
                    rgba: canvas.clone(),
                    delay_ms,
                    has_alpha,
                });

                if disposal == 2 {
                    let y_end = (top + fh).min(hi);
                    let x_end = (left + fw).min(wi);
                    for y in top..y_end {
                        for x in left..x_end {
                            let off = (y * wi + x) * 4;
                            canvas[off..off + 4].fill(0);
                        }
                    }
                } else if let Some(prev) = prev_canvas {
                    canvas = prev;
                }

                trans_idx = None;
                delay_ms = 100;
                disposal = 0;
            }
            _ => break,
        }
    }

    if frames.is_empty() {
        None
    } else {
        Some(DecodedAnimation {
            width,
            height,
            frames,
        })
    }
}

#[cfg(windows)]
unsafe fn paint_centered_bmp_resource(hdc: Handle, client: w32::RECT, res_id: u32) {
    crate::types::timer::paint_centered_bmp_resource_ex(hdc, client, res_id, false);
}

// 4. `AnimateBoxState` & Dual-Engine Playback

#[cfg(windows)]
struct DecodedFrameGdi {
    bmp: ScopedHBitmap,
    delay_ms: u32,
    has_alpha: bool,
}

#[cfg(windows)]
struct AnimateBoxState {
    hwnd: Handle,
    in_design_mode: bool,
    props: AnimateProps,
    file_cache: Vec<u8>,
    image_mode: bool,
    img_w: i32,
    img_h: i32,
    frames: Vec<DecodedFrameGdi>,
    cur_frame: usize,
    loops_completed: i32,
    timer_active: bool,
}

#[cfg(windows)]
impl AnimateBoxState {
    fn new(props: AnimateProps, in_design_mode: bool) -> Self {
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

    fn stop_image_timer(&mut self) {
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

    fn schedule_next_frame(&mut self) {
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

    unsafe fn start_playback(&mut self) {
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

    unsafe fn open_media(&mut self) {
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

        // Fallback to native Win32 SysAnimate32 AVI engine (*W).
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

    unsafe fn paint_image_frame(&self, hdc: Handle, client: w32::RECT) {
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

#[cfg(windows)]
impl Drop for AnimateBoxState {
    fn drop(&mut self) {
        self.stop_image_timer();
    }
}

// 5. Subclass Message Handler

#[cfg(windows)]
unsafe fn animate_box_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }
    let st = &mut *(state_raw as *mut AnimateBoxState);

    if st.image_mode {
        match msg {
            w32::WM_ERASEBKGND => return Some(1),
            w32::WM_PAINT => {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    st.paint_image_frame(hdc, rc);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            w32::WM_PRINTCLIENT if wparam != 0 => {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_image_frame(wparam as Handle, rc);
                return Some(0);
            }
            anim_w32::WM_TIMER if wparam == ANIM_TIMER_ID => {
                if st.frames.len() > 1 && st.props.play != 0 {
                    st.cur_frame += 1;
                    if st.cur_frame >= st.frames.len() {
                        st.cur_frame = 0;
                        st.loops_completed += 1;
                        if st.props.play_count > 0 && st.loops_completed >= st.props.play_count {
                            st.cur_frame = st.frames.len() - 1;
                            st.stop_image_timer();
                            w32::InvalidateRect(hwnd, ptr::null(), 0);
                            return Some(0);
                        }
                    }
                    st.schedule_next_frame();
                    w32::InvalidateRect(hwnd, ptr::null(), 0);
                } else {
                    st.stop_image_timer();
                }
                return Some(0);
            }
            _ => {}
        }
    } else if st.in_design_mode {
        if msg == w32::WM_PAINT {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_centered_bmp_resource(hdc, rc, 1014);
                w32::DrawEdge(hdc, &mut rc, w32::EDGE_SUNKEN, w32::BF_RECT);
            }
            w32::EndPaint(hwnd, &ps);
            return Some(0);
        }
        if msg == w32::WM_PRINTCLIENT && wparam != 0 {
            let mut rc = w32::RECT::default();
            w32::GetClientRect(hwnd, &mut rc);
            paint_centered_bmp_resource(wparam as Handle, rc, 1014);
            w32::DrawEdge(wparam as Handle, &mut rc, w32::EDGE_SUNKEN, w32::BF_RECT);
            return Some(0);
        }
    }

    if msg == w32::WM_DESTROY {
        st.stop_image_timer();
    }
    None
}

#[cfg(windows)]
unsafe fn animate_box_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut AnimateBoxState);
        st.stop_image_timer();
        st.hwnd = ptr::null_mut();
    }
}

// 6. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_animate_box(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    ensure_common_controls();

    let mut props = AnimateProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    if props.center != 0 {
        style |= anim_w32::ACS_CENTER;
    }
    if props.transparent != 0 {
        style |= anim_w32::ACS_TRANSPARENT;
    }

    let hwnd = crate::runtime::ui_common::create_window_utf8(
        0,
        "SysAnimate32",
        "",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(AnimateBoxState::new(props, in_design));
    state.hwnd = hwnd;
    if !in_design && !state.props.file.is_empty() {
        state.open_media();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        ANIMATE_BOX_KIND_TAG,
        state,
        Some(animate_box_msg_handler),
        None,
        Some(animate_box_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_animate_box(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    ui_host::with_unit_state::<AnimateBoxState, Bool>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
        match index {
            0 => {
                st.props.file = cstr_to_string(val.file_name);
                if !st.in_design_mode {
                    st.open_media();
                }
                0
            }
            1 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.center != nv {
                    st.props.center = nv;
                    return 1; // ACS_CENTER change requires control recreation
                }
                0
            }
            2 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.transparent != nv {
                    st.props.transparent = nv;
                    return 1; // ACS_TRANSPARENT change requires control recreation
                }
                0
            }
            3 => {
                st.props.play = if val.bool_val != 0 { 1 } else { 0 };
                st.start_playback();
                0
            }
            4 => {
                st.props.play_count = val.int_val;
                if !st.in_design_mode && st.props.play != 0 {
                    st.start_playback();
                }
                0
            }
            _ => 0,
        }
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_animate_box(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<AnimateBoxState, Bool>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
        match index {
            0 => out_ref.file_name = write_cstring_cache(&mut st.file_cache, &st.props.file),
            1 => out_ref.bool_val = st.props.center,
            2 => out_ref.bool_val = st.props.transparent,
            3 => out_ref.bool_val = st.props.play,
            4 => out_ref.int_val = st.props.play_count,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_animate_box(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<AnimateBoxState, Handle>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(32 + st.props.file.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_animate_box(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = AnimateProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.file, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(32 + p.file.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = AnimateBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_animate_box))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_animate_box,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_animate_box,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_animate_box,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_animate_box))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(21);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("影像框"),
    eg_name: edk::cstr!("AnimateBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 1014,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 13,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use core::mem::size_of;

    fn build_two_frame_gif89a() -> Vec<u8> {
        // Minimal valid 2x2 2-frame GIF89a (2 colors: red=0, green=1).
        // min_code_size=2 -> clear=4, eoi=5, initial 3-bit codes (bumping to 4 bits at next_code=8):
        // Frame 1: clear(4:3b), 0(3b), 0(3b), 0(3b), 0(4b), eoi(5:4b) -> [0x04, 0x00, 0x05]
        // Frame 2: clear(4:3b), 1(3b), 1(3b), 1(3b), 1(4b), eoi(5:4b) -> [0x4C, 0x12, 0x05]
        vec![
            b'G', b'I', b'F', b'8', b'9', b'a', // Header
            2, 0, 2, 0, // 2x2
            0x80, 0, 0, // GCT flag, 2 colors
            255, 0, 0, // color 0: red
            0, 255, 0, // color 1: green
            // GCE 1: delay 5cs (50ms)
            0x21, 0xF9, 4, 0x00, 5, 0, 0, 0,
            // Image 1
            0x2C, 0, 0, 0, 0, 2, 0, 2, 0, 0x00,
            2, 3, 0x04, 0x00, 0x05, 0,
            // GCE 2: delay 8cs (80ms)
            0x21, 0xF9, 4, 0x00, 8, 0, 0, 0,
            // Image 2
            0x2C, 0, 0, 0, 0, 2, 0, 2, 0, 0x00,
            2, 3, 0x4C, 0x12, 0x05, 0,
            0x3B, // Trailer
        ]
    }

    #[test]
    fn animate_box_wire_and_gif_animation_decoder() {
        #[cfg(target_pointer_width = "32")]
        assert_eq!(size_of::<anim_w32::BITMAP>(), 24);
        #[cfg(target_pointer_width = "64")]
        assert_eq!(size_of::<anim_w32::BITMAP>(), 32);

        let mut p = AnimateProps::default();
        p.center = 0;
        p.transparent = 0;
        p.play = 0;
        p.play_count = 3;
        p.file = "C:\\media\\demo_测试.avi".to_owned();

        let mut wr = PropWriter::new();
        p.save(&mut wr);
        let bytes = wr.bytes();

        let mut p2 = AnimateProps::default();
        assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
        assert_eq!(p, p2);

        // Reject unsupported version
        let bad = [2u8, 0, 0, 0];
        assert!(!p2.load(bad.as_ptr(), bad.len() as i32));

        // Multi-frame GIF decoder check
        let gif = build_two_frame_gif89a();
        let anim = decode_gif_animation(&gif).expect("2-frame gif must decode");
        assert_eq!((anim.width, anim.height), (2, 2));
        assert_eq!(anim.frames.len(), 2);
        assert_eq!(anim.frames[0].delay_ms, 50);
        assert_eq!(&anim.frames[0].rgba[0..4], &[255, 0, 0, 255]);
        assert_eq!(anim.frames[1].delay_ms, 80);
        assert_eq!(&anim.frames[1].rgba[0..4], &[0, 255, 0, 255]);
    }

}
