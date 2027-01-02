//! Win32 `CreateDIBSection` HBITMAP bridge, `NotifyLib 1003 / 1030..1032` service,
//! and `载入图片` / `卸载图片` picture handle cache.

#[cfg(windows)]
use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::{Mutex, OnceLock};

#[cfg(windows)]
use edk::abi::Handle;
use edk::abi::{DecodedImageRgba, ImageDecodeRequest, NotifyLib, NotifyParam, NotifyRet};

#[cfg(windows)]
use super::bmp::rgba_to_bgra_flatten;
use super::{decode, sniff_format, ImageFormat, ImageRgba};

#[cfg(windows)]
mod win_gdi {
    use super::*;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct BitmapInfoHeader {
        bi_size: u32,
        bi_width: i32,
        bi_height: i32,
        bi_planes: u16,
        bi_bit_count: u16,
        bi_compression: u32,
        bi_size_image: u32,
        bi_x_pels_per_meter: i32,
        bi_y_pels_per_meter: i32,
        bi_clr_used: u32,
        bi_clr_important: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct BitmapInfo {
        bmi_header: BitmapInfoHeader,
        bmi_colors: [u32; 1],
    }

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateDIBSection(
            hdc: Handle,
            pbmi: *const BitmapInfo,
            usage: u32,
            ppv_bits: *mut *mut c_void,
            h_section: Handle,
            offset: u32,
        ) -> Handle;
        fn DeleteObject(ho: Handle) -> i32;
    }

    pub fn create_hbitmap_flattened(img: &ImageRgba, bg_r: u8, bg_g: u8, bg_b: u8) -> Handle {
        if img.is_empty() {
            return ptr::null_mut();
        }
        let Some(byte_len) = (img.width as usize)
            .checked_mul(img.height as usize)
            .and_then(|p| p.checked_mul(4))
        else {
            return ptr::null_mut();
        };
        if img.rgba.len() < byte_len {
            return ptr::null_mut();
        }
        let bmi = BitmapInfo {
            bmi_header: BitmapInfoHeader {
                bi_size: core::mem::size_of::<BitmapInfoHeader>() as u32,
                bi_width: img.width as i32,
                bi_height: -(img.height as i32), // top-down
                bi_planes: 1,
                bi_bit_count: 32,
                bi_compression: 0, // BI_RGB
                ..Default::default()
            },
            bmi_colors: [0],
        };
        let mut bits: *mut c_void = ptr::null_mut();
        let hbmp = unsafe {
            CreateDIBSection(ptr::null_mut(), &bmi, 0, &mut bits, ptr::null_mut(), 0)
        };
        if hbmp.is_null() || bits.is_null() {
            if !hbmp.is_null() {
                unsafe { DeleteObject(hbmp) };
            }
            return ptr::null_mut();
        }
        let dst = unsafe { core::slice::from_raw_parts_mut(bits as *mut u8, byte_len) };
        rgba_to_bgra_flatten(&img.rgba, dst, bg_r, bg_g, bg_b);
        hbmp
    }
}

#[cfg(windows)]
pub fn create_hbitmap_flattened(img: &ImageRgba, bg_r: u8, bg_g: u8, bg_b: u8) -> Handle {
    win_gdi::create_hbitmap_flattened(img, bg_r, bg_g, bg_b)
}

struct OwnedRgbaBuf(*mut u8, usize);
unsafe impl Send for OwnedRgbaBuf {}

impl Drop for OwnedRgbaBuf {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                drop(Box::from_raw(core::ptr::slice_from_raw_parts_mut(
                    self.0, self.1,
                )));
            }
            self.0 = ptr::null_mut();
        }
    }
}

fn decoded_allocs() -> &'static Mutex<HashMap<usize, OwnedRgbaBuf>> {
    static MAP: OnceLock<Mutex<HashMap<usize, OwnedRgbaBuf>>> = OnceLock::new();
    MAP.get_or_init(|| Mutex::new(HashMap::new()))
}

fn pic_cache() -> &'static Mutex<HashMap<i32, ImageRgba>> {
    static CACHE: OnceLock<Mutex<HashMap<i32, ImageRgba>>> = OnceLock::new();
    CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

static NEXT_PIC_ID: AtomicI32 = AtomicI32::new(1);

/// Loads an image from raw bytes into the runtime picture cache (`载入图片`).
/// Returns handle ID `>= 1`, or `0` on decode failure.
pub fn load_picture_bytes(data: &[u8]) -> i32 {
    let Some(img) = decode(data, 32) else {
        return 0;
    };
    let id = NEXT_PIC_ID.fetch_add(1, Ordering::Relaxed).max(1);
    let mut g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.insert(id, img);
    id
}

/// Loads an image from a UTF-8 file path into the runtime picture cache (`载入图片`).
pub fn load_picture_file(path: &str) -> i32 {
    if path.is_empty() {
        return 0;
    }
    match std::fs::read(path) {
        Ok(bytes) => load_picture_bytes(&bytes),
        Err(_) => 0,
    }
}

/// Unloads a picture handle previously returned by `载入图片`.
pub fn unload_picture(id: i32) -> bool {
    if id <= 0 {
        return false;
    }
    let mut g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.remove(&id).is_some()
}

/// Retrieves a clone of a cached picture by handle ID.
pub fn get_picture(id: i32) -> Option<ImageRgba> {
    if id <= 0 {
        return None;
    }
    let g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.get(&id).cloned()
}

/// Dispatches `NotifyLib` `1003` (`NAS_GET_HBITMAP`), `1030` (`NAS_GET_PIC_DATA_TYPE`),
/// `1031` (`NAS_DECODE_IMAGE_RGBA`), and `1032` (`NAS_FREE_DECODED_IMAGE`).
pub fn try_dispatch_notify_image(
    msg: NotifyLib,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    match msg {
        NotifyLib::NAS_GET_HBITMAP => {
            #[cfg(windows)]
            {
                let ptr = p1 as *const u8;
                let len = p2;
                if ptr.is_null() || len == 0 {
                    return Some(0);
                }
                let slice = unsafe { core::slice::from_raw_parts(ptr, len) };
                Some(decode(slice, 32).map_or(0, |img| {
                    create_hbitmap_flattened(&img, 255, 255, 255) as NotifyRet
                }))
            }
            #[cfg(not(windows))]
            {
                let _ = (p1, p2);
                Some(0)
            }
        }
        NotifyLib::NAS_GET_PIC_DATA_TYPE => {
            let ptr = p1 as *const u8;
            let len = p2;
            if ptr.is_null() || len == 0 {
                return Some(ImageFormat::Unknown as NotifyRet);
            }
            let slice = unsafe { core::slice::from_raw_parts(ptr, len) };
            Some(sniff_format(slice) as NotifyRet)
        }
        NotifyLib::NAS_DECODE_IMAGE_RGBA => {
            let req_ptr = p1 as *const ImageDecodeRequest;
            let out_ptr = p2 as *mut DecodedImageRgba;
            if req_ptr.is_null() || out_ptr.is_null() {
                return Some(0);
            }
            let req = unsafe { *req_ptr };
            unsafe { *out_ptr = DecodedImageRgba::zeroed() };
            if req.data.is_null() || req.size == 0 {
                return Some(0);
            }
            let slice = unsafe { core::slice::from_raw_parts(req.data, req.size as usize) };
            let icon_sz = if req.desired_icon_size > 0 {
                req.desired_icon_size
            } else {
                32
            };
            let Some(decoded) = decode(slice, icon_sz) else {
                return Some(0);
            };
            let boxed: Box<[u8]> = decoded.rgba.into_boxed_slice();
            let len = boxed.len();
            let raw_ptr = Box::into_raw(boxed) as *mut u8;
            {
                let mut g = decoded_allocs().lock().unwrap_or_else(|e| e.into_inner());
                g.insert(raw_ptr as usize, OwnedRgbaBuf(raw_ptr, len));
            }
            unsafe {
                *out_ptr = DecodedImageRgba {
                    rgba: raw_ptr,
                    width: decoded.width,
                    height: decoded.height,
                    format: decoded.format as i32,
                    has_alpha: u8::from(decoded.has_alpha),
                    reserved: [0; 3],
                    hotspot_x: decoded.hotspot_x,
                    hotspot_y: decoded.hotspot_y,
                };
            }
            Some(1)
        }
        NotifyLib::NAS_FREE_DECODED_IMAGE => {
            let out_ptr = p1 as *mut DecodedImageRgba;
            if out_ptr.is_null() {
                return Some(0);
            }
            let raw_ptr = unsafe { (*out_ptr).rgba };
            if !raw_ptr.is_null() {
                let mut g = decoded_allocs().lock().unwrap_or_else(|e| e.into_inner());
                g.remove(&(raw_ptr as usize));
            }
            unsafe { *out_ptr = DecodedImageRgba::zeroed() };
            Some(1)
        }
        _ => None,
    }
}

/// Releases all tracked decoded RGBA buffers & loaded pictures on `FREE_LIB_DATA`.
pub fn clear_all() {
    decoded_allocs().lock().unwrap_or_else(|e| e.into_inner()).clear();
    pic_cache().lock().unwrap_or_else(|e| e.into_inner()).clear();
}
