//! 8-direction multi-stop tiled gradient rendering.

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::abi::Handle;

use crate::runtime::ui_common::{w32, ScopedHBitmap, ScopedHDC};

use super::gdi;

#[inline]
fn sample_gradient_color(pos: i32, extent: i32, colors: &[u32]) -> (u8, u8, u8) {
    if colors.is_empty() {
        return (0, 0, 0);
    }
    let rgb = |c: u32| -> (u8, u8, u8) {
        (
            (c & 0xFF) as u8,
            ((c >> 8) & 0xFF) as u8,
            ((c >> 16) & 0xFF) as u8,
        )
    };
    if colors.len() == 1 || extent <= 0 || pos <= 0 {
        return rgb(colors[0]);
    }
    let segs = (colors.len() - 1) as i32;
    let scaled = ((pos as f64) * (segs as f64)) / (extent as f64);
    let seg = scaled as i32;
    if seg >= segs {
        return rgb(colors[colors.len() - 1]);
    }
    let frac = (scaled - (seg as f64)).clamp(0.0, 1.0);
    let (r0, g0, b0) = rgb(colors[seg as usize]);
    let (r1, g1, b1) = rgb(colors[(seg + 1) as usize]);
    let lerp = |a: u8, b: u8| -> u8 {
        ((a as i32) + (((b as i32) - (a as i32)) as f64 * frac) as i32).clamp(0, 255) as u8
    };
    (lerp(r0, r1), lerp(g0, g1), lerp(b0, b1))
}

pub(crate) unsafe fn fill_gradient_rect(
    hdc: Handle,
    bounds: w32::RECT,
    clip: Option<w32::RECT>,
    mode: i32,
    colors: &[u32],
    rop: u32,
) -> bool {
    if hdc.is_null() || colors.len() < 2 {
        return false;
    }
    if bounds.right <= bounds.left || bounds.bottom <= bounds.top {
        return false;
    }
    let mode = mode.clamp(1, 8);
    let mut area = bounds;
    if let Some(c) = clip {
        if gdi::IntersectRect(&mut area, &bounds, &c) == 0 {
            return true;
        }
    }
    let total_w = bounds.right - bounds.left;
    let total_h = bounds.bottom - bounds.top;
    let draw_w = area.right - area.left;
    let draw_h = area.bottom - area.top;
    if draw_w <= 0 || draw_h <= 0 {
        return false;
    }

    const TILE: i32 = 256;
    let off_x0 = area.left - bounds.left;
    let off_y0 = area.top - bounds.top;

    let mem_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
    if !mem_dc.is_valid() {
        return false;
    }

    let mut ty = 0i32;
    while ty < draw_h {
        let th = TILE.min(draw_h - ty);
        let mut tx = 0i32;
        while tx < draw_w {
            let tw = TILE.min(draw_w - tx);
            let bmi = w32::BITMAPINFO {
                bmiHeader: w32::BITMAPINFOHEADER {
                    biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
                    biWidth: tw,
                    biHeight: -th,
                    biPlanes: 1,
                    biBitCount: 32,
                    biCompression: w32::BI_RGB,
                    ..Default::default()
                },
                bmiColors: [w32::RGBQUAD::default()],
            };
            let mut bits: *mut c_void = ptr::null_mut();
            let dib = ScopedHBitmap::new(w32::CreateDIBSection(
                hdc,
                &bmi,
                w32::DIB_RGB_COLORS,
                &mut bits,
                ptr::null_mut(),
                0,
            ));
            if !dib.is_valid() || bits.is_null() {
                return false;
            }
            let px = core::slice::from_raw_parts_mut(
                bits as *mut u32,
                (tw as usize) * (th as usize),
            );
            let gx0 = off_x0 + tx;
            let gy0 = off_y0 + ty;

            if mode == 1 || mode == 5 {
                for y in 0..th {
                    let pos = if mode == 1 {
                        gy0 + y
                    } else {
                        total_h - 1 - (gy0 + y)
                    };
                    let (r, g, b) = sample_gradient_color(pos, total_h, colors);
                    let v = (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                    let start = (y as usize) * (tw as usize);
                    px[start..start + (tw as usize)].fill(v);
                }
            } else if mode == 2 || mode == 6 {
                let mut row_vals = vec![0u32; tw as usize];
                for x in 0..tw {
                    let pos = if mode == 2 {
                        gx0 + x
                    } else {
                        total_w - 1 - (gx0 + x)
                    };
                    let (r, g, b) = sample_gradient_color(pos, total_w, colors);
                    row_vals[x as usize] =
                        (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                }
                for y in 0..th {
                    let start = (y as usize) * (tw as usize);
                    px[start..start + (tw as usize)].copy_from_slice(&row_vals);
                }
            } else {
                let extent = 2 * total_w.min(total_h);
                let rev_x = mode == 4 || mode == 7;
                let rev_y = mode == 7 || mode == 8;
                for y in 0..th {
                    let sy = if rev_y {
                        total_h - 1 - (gy0 + y)
                    } else {
                        gy0 + y
                    };
                    let start = (y as usize) * (tw as usize);
                    for x in 0..tw {
                        let sx = if rev_x {
                            total_w - 1 - (gx0 + x)
                        } else {
                            gx0 + x
                        };
                        let (r, g, b) = sample_gradient_color(sx + sy, extent, colors);
                        px[start + (x as usize)] =
                            (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                    }
                }
            }

            let old = w32::SelectObject(mem_dc.get(), dib.get());
            w32::BitBlt(hdc, area.left + tx, area.top + ty, tw, th, mem_dc.get(), 0, 0, rop);
            w32::SelectObject(mem_dc.get(), old);
            tx += TILE;
        }
        ty += TILE;
    }
    true
}
