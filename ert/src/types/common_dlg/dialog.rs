//! 模态对话框执行（打开/保存文件、字体选择、帮助）与设计期图标绘制辅助函数。

use core::ffi::c_char;
use core::mem::{size_of, zeroed};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{cstr_to_string, w32};

use super::cdlg_w32;
use super::props::CommonDlgProps;

unsafe fn screen_dpi_y() -> i32 {
    let mut dpi = 96i32;
    let hdc = w32::GetDC(ptr::null_mut());
    if !hdc.is_null() {
        let d = cdlg_w32::GetDeviceCaps(hdc, cdlg_w32::LOGPIXELSY);
        if d > 0 {
            dpi = d;
        }
        w32::ReleaseDC(ptr::null_mut(), hdc);
    }
    dpi
}

/// Formats Easy Language `"desc|pattern|..."` filter text into Win32 double-NUL UTF-16 filter buffer.
fn build_ofn_filter(mut utf8_filter: &str) -> Vec<u16> {
    utf8_filter = utf8_filter.trim_end_matches([' ', '\t', '\r', '\n']);
    utf8_filter = utf8_filter.trim_end_matches('|');
    if utf8_filter.trim().is_empty() {
        return Vec::new();
    }
    let mut out = Vec::with_capacity(utf8_filter.len() + 6);
    let mut bars = 0usize;
    for ch in utf8_filter.encode_utf16() {
        if ch == (b'|' as u16) {
            out.push(0);
            bars += 1;
        } else {
            out.push(ch);
        }
    }
    out.push(0);
    // Ensure even number of filter segments (description + pattern pair).
    if (bars & 1) == 0 {
        out.push(b'*' as u16);
        out.push(b'.' as u16);
        out.push(b'*' as u16);
        out.push(0);
    }
    out.push(0);
    out
}

pub(super) unsafe fn paint_centered_bmp_resource(hdc: Handle, client: &w32::RECT, res_id: u32) {
    crate::types::timer::paint_centered_bmp_resource_ex(hdc, *client, res_id, true);
}

pub(super) unsafe fn run_common_dlg_modal(owner: Handle, props: &mut CommonDlgProps) -> bool {
    if props.style == 3 {
        // 打开帮助
        if owner.is_null() {
            return false;
        }
        if props.help_command == 4 || props.help_command == 5 {
            let cmd = if props.help_command == 4 {
                cdlg_w32::HELP_HELPONHELP
            } else {
                cdlg_w32::HELP_QUIT
            };
            cdlg_w32::WinHelpW(owner, ptr::null(), cmd, 0);
            return true;
        }
        let whelp: Vec<u16> = if !props.help_file.is_empty() {
            edk::ui::to_wide_nul(&props.help_file)
        } else {
            let raw = edk::host::notify(NotifySys::NRS_GET_EXE_NAME, 0, 0);
            if raw != 0 {
                let mut exe = cstr_to_string(raw as *const c_char);
                let dot = exe.rfind('.');
                let sep = exe.rfind(['\\', '/']);
                if let Some(d) = dot {
                    if sep.map_or(true, |s| d > s) {
                        exe.truncate(d);
                    }
                }
                exe.push_str(".hlp");
                edk::ui::to_wide_nul(&exe)
            } else {
                Vec::new()
            }
        };
        if whelp.len() <= 1
            || cdlg_w32::GetFileAttributesW(whelp.as_ptr()) == cdlg_w32::INVALID_FILE_ATTRIBUTES
        {
            return false;
        }
        if props.help_command == 0 || props.help_command == 3 || props.help_context == 0 {
            let cmd = if props.help_command == 3 {
                cdlg_w32::HELP_FORCEFILE
            } else {
                cdlg_w32::HELP_FINDER
            };
            cdlg_w32::WinHelpW(owner, whelp.as_ptr(), cmd, 0);
        } else if props.help_command <= 3 {
            let cmd = if props.help_command == 1 {
                cdlg_w32::HELP_CONTEXT
            } else {
                cdlg_w32::HELP_CONTEXTPOPUP
            };
            cdlg_w32::WinHelpW(
                owner,
                whelp.as_ptr(),
                cmd,
                (props.help_context as u32) as usize,
            );
        }
        return true;
    }

    if props.style == 2 {
        // 字体选择
        let mut lf: w32::LOGFONTW = zeroed();
        if props.font_bold != 0 {
            lf.lfWeight = cdlg_w32::FW_BOLD;
        }
        lf.lfItalic = if props.font_italic != 0 { 1 } else { 0 };
        lf.lfStrikeOut = if props.strike_out != 0 { 1 } else { 0 };
        lf.lfUnderline = if props.underline != 0 { 1 } else { 0 };
        lf.lfCharSet = w32::DEFAULT_CHARSET;

        if !props.font_name.is_empty() {
            let wface: Vec<u16> = props.font_name.encode_utf16().collect();
            let n = wface.len().min(31);
            lf.lfFaceName[..n].copy_from_slice(&wface[..n]);
            lf.lfFaceName[n] = 0;
        }
        let dpi = screen_dpi_y();
        if props.font_size != 0 {
            lf.lfHeight = -w32::MulDiv(props.font_size, dpi, 72);
        }

        let mut cf: cdlg_w32::CHOOSEFONTW = zeroed();
        cf.lStructSize = size_of::<cdlg_w32::CHOOSEFONTW>() as u32;
        cf.hwndOwner = owner;
        cf.lpLogFont = &mut lf;
        cf.Flags = cdlg_w32::CF_SCREENFONTS
            | cdlg_w32::CF_EFFECTS
            | cdlg_w32::CF_INITTOLOGFONTSTRUCT;
        cf.rgbColors = props.font_color & 0x00FF_FFFF;

        if !cdlg_w32::choose_font_w(&mut cf) {
            return false;
        }

        let rgb = cf.rgbColors;
        props.font_color = rgb & 0x00FF_FFFF;
        props.font_bold = if lf.lfWeight >= cdlg_w32::FW_BOLD {
            1
        } else {
            0
        };
        props.font_italic = if lf.lfItalic != 0 { 1 } else { 0 };
        props.strike_out = if lf.lfStrikeOut != 0 { 1 } else { 0 };
        props.underline = if lf.lfUnderline != 0 { 1 } else { 0 };
        props.font_name = edk::ui::from_wide(&lf.lfFaceName);
        let abs_h = lf.lfHeight.unsigned_abs() as i32;
        props.font_size = w32::MulDiv(abs_h, 72, dpi);
        return true;
    }

    if props.style != 0 && props.style != 1 {
        return false;
    }

    // 打开文件 (0) / 保存文件 (1)
    let flags = props.compute_ofn_flags();
    let wfilter = build_ofn_filter(&props.filter);
    let wcaption = edk::ui::to_wide_nul(&props.caption);
    let winitdir = edk::ui::to_wide_nul(&props.initial_dir);
    let wdefext = edk::ui::to_wide_nul(&props.def_ext);

    let mut file_buf = vec![0u16; 32768];
    if !props.file_name.is_empty() {
        let winitfn: Vec<u16> = props.file_name.encode_utf16().collect();
        let n = winitfn.len().min(file_buf.len() - 1);
        file_buf[..n].copy_from_slice(&winitfn[..n]);
        file_buf[n] = 0;
    }

    let mut ofn: cdlg_w32::OPENFILENAMEW = zeroed();
    ofn.lStructSize = size_of::<cdlg_w32::OPENFILENAMEW>() as u32;
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = if wfilter.is_empty() {
        ptr::null()
    } else {
        wfilter.as_ptr()
    };
    ofn.nFilterIndex = if wfilter.is_empty() {
        0
    } else {
        (props.filter_index.max(0) as u32) + 1
    };
    ofn.lpstrFile = file_buf.as_mut_ptr();
    ofn.nMaxFile = file_buf.len() as u32;
    ofn.lpstrInitialDir = if props.initial_dir.is_empty() {
        ptr::null()
    } else {
        winitdir.as_ptr()
    };
    ofn.lpstrTitle = if props.caption.is_empty() {
        ptr::null()
    } else {
        wcaption.as_ptr()
    };
    ofn.lpstrDefExt = if props.def_ext.is_empty() {
        ptr::null()
    } else {
        wdefext.as_ptr()
    };
    ofn.Flags = flags;

    let ok = if props.style == 0 {
        cdlg_w32::get_open_file_name_w(&mut ofn)
    } else {
        cdlg_w32::get_save_file_name_w(&mut ofn)
    };
    if !ok {
        return false;
    }
    props.file_name = edk::ui::from_wide(&file_buf);
    true
}
