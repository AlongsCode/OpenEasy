//! 组件属性值的 Win32 / 易语言类型转换与字体结构体编解码。

use crate::runtime::core_app::*;

/// Easy Language `字体` compound value (`ert/src/types/font.rs`, 7 fields:
/// 角度/加粗/倾斜/删除线/下划线/字体大小/字体名称).
#[repr(C)]
pub(super) struct EasyFontValue {
    pub(super) angle: i32,
    pub(super) bold: i32,
    pub(super) italic: i32,
    pub(super) strike_out: i32,
    pub(super) underline: i32,
    pub(super) point: i32,
    pub(super) face_name: *mut c_char,
}

pub(super) fn get_font_point(lf: &win_sys::LogFontA) -> i32 {
    let dc = unsafe { w32::GetDC(ptr::null_mut()) };
    let log_y = if !dc.is_null() {
        let v = unsafe { win_sys::GetDeviceCaps(dc, 90) }; // LOGPIXELSY
        unsafe { w32::ReleaseDC(ptr::null_mut(), dc) };
        if v > 0 { v } else { 96 }
    } else {
        96
    };
    let h = lf.height.unsigned_abs() as i32;
    (h * 72 + log_y / 2) / log_y
}

pub(super) fn set_font_point(lf: &mut win_sys::LogFontA, pt: i32) {
    let dc = unsafe { w32::GetDC(ptr::null_mut()) };
    let log_y = if !dc.is_null() {
        let v = unsafe { win_sys::GetDeviceCaps(dc, 90) };
        unsafe { w32::ReleaseDC(ptr::null_mut(), dc) };
        if v > 0 { v } else { 96 }
    } else {
        96
    };
    lf.height = -((pt * log_y + 36) / 72);
}

pub(in crate::runtime::core_app) fn default_logfont_a() -> win_sys::LogFontA {
    let mut lf = win_sys::LogFontA::default();
    let hfont = unsafe { w32::GetStockObject(w32::DEFAULT_GUI_FONT) };
    if !hfont.is_null() {
        let mut lfw: w32::LOGFONTW = unsafe { core::mem::zeroed() };
        let got = unsafe {
            win_sys::GetObjectW(
                hfont,
                size_of::<w32::LOGFONTW>() as i32,
                &mut lfw as *mut _ as *mut c_void,
            )
        };
        if got > 0 {
            lf.height = lfw.lfHeight;
            lf.width = lfw.lfWidth;
            lf.escapement = lfw.lfEscapement;
            lf.orientation = lfw.lfOrientation;
            lf.weight = lfw.lfWeight;
            lf.italic = lfw.lfItalic;
            lf.underline = lfw.lfUnderline;
            lf.strike_out = lfw.lfStrikeOut;
            lf.char_set = lfw.lfCharSet;
            lf.out_precision = lfw.lfOutPrecision;
            lf.clip_precision = lfw.lfClipPrecision;
            lf.quality = lfw.lfQuality;
            lf.pitch_and_family = lfw.lfPitchAndFamily;
            let wlen = lfw.lfFaceName.iter().position(|&c| c == 0).unwrap_or(lfw.lfFaceName.len());
            let face = String::from_utf16_lossy(&lfw.lfFaceName[..wlen]);
            let mut end = face.len().min(lf.face_name.len().saturating_sub(1));
            while end > 0 && !face.is_char_boundary(end) {
                end -= 1;
            }
            write_cstr_to_fixed(&mut lf.face_name, &face.as_bytes()[..end]);
        }
    }
    lf
}

pub(in crate::runtime::core_app) fn read_cstr_from_fixed(buf: &[u8]) -> &[u8] {
    let len = buf.iter().position(|&b| b == 0).unwrap_or(buf.len());
    &buf[..len]
}

pub(in crate::runtime::core_app) fn write_cstr_to_fixed(dst: &mut [u8], src: &[u8]) {
    for b in dst.iter_mut() {
        *b = 0;
    }
    let n = src.len().min(dst.len().saturating_sub(1));
    dst[..n].copy_from_slice(&src[..n]);
}

pub(in crate::runtime::core_app) fn process_read_property_value(
    prop: &UnitProperty,
    sub_index: i32,
    value: UnitPropertyValue,
) -> i64 {
    let kind = prop.kind;
    unsafe {
        match kind {
            PropertyKind::PICK_SPEC_INT
            | PropertyKind::INT
            | PropertyKind::PICK_INT
            | PropertyKind::COLOR
            | PropertyKind::COLOR_TRANS
            | PropertyKind::COLOR_BACK => value.int_val as u32 as i64,
            PropertyKind::DOUBLE | PropertyKind::DATE_TIME => value.double_val.to_bits() as i64,
            PropertyKind::BOOL => if value.int_val == 1 { 1 } else { 0 },
            PropertyKind::TEXT
            | PropertyKind::PICK_TEXT
            | PropertyKind::EDIT_PICK_TEXT
            | PropertyKind::FILE_NAME
            | PropertyKind::DATA_SOURCE
            | PropertyKind::DATA_PROVIDER
            | PropertyKind::DATA_COLUMN
            | PropertyKind::QUERY_TEXT
            | PropertyKind::QUERY_SQL => clone_cstr(value.text) as usize as i64,
            PropertyKind::PIC
            | PropertyKind::ICON
            | PropertyKind::MUSIC
            | PropertyKind::IMAGE_LIST
            | PropertyKind::CUSTOMIZE => {
                if value.data.data.is_null() || value.data.data_size <= 0 {
                    0
                } else {
                    let sl = core::slice::from_raw_parts(value.data.data, value.data.data_size as usize);
                    clone_bin_bytes(sl) as usize as i64
                }
            }
            PropertyKind::CURSOR => {
                if value.data.data.is_null() || value.data.data_size <= 0 {
                    0
                } else {
                    let mut buf = core::slice::from_raw_parts(
                        value.data.data,
                        value.data.data_size as usize,
                    )
                    .to_vec();
                    if buf.len() >= 4 {
                        let raw = i32::from_le_bytes([buf[0], buf[1], buf[2], buf[3]]);
                        buf[..4].copy_from_slice(&form_archive::win_id_to_cursor_index(raw).to_le_bytes());
                    }
                    clone_bin_bytes(&buf) as usize as i64
                }
            }
            PropertyKind::FONT => {
                let lf = if !value.data.data.is_null()
                    && value.data.data_size == size_of::<win_sys::LogFontA>() as i32
                {
                    *(value.data.data as *const win_sys::LogFontA)
                } else {
                    default_logfont_a()
                };
                match sub_index {
                    -1 => {
                        let out = krnl_malloc(size_of::<EasyFontValue>() as u32) as *mut EasyFontValue;
                        if !out.is_null() {
                            (*out).angle = lf.orientation;
                            (*out).bold = if lf.weight >= 700 { 1 } else { 0 };
                            (*out).italic = if lf.italic != 0 { 1 } else { 0 };
                            (*out).strike_out = if lf.strike_out != 0 { 1 } else { 0 };
                            (*out).underline = if lf.underline != 0 { 1 } else { 0 };
                            (*out).point = get_font_point(&lf);
                            let face = ui_common::decode_utf8_or_gbk(read_cstr_from_fixed(&lf.face_name));
                            (*out).face_name = clone_text_bytes(face.as_bytes());
                        }
                        out as usize as i64
                    }
                    0 => lf.orientation as u32 as i64,
                    1 => if lf.weight >= 700 { 1 } else { 0 },
                    2 => if lf.italic != 0 { 1 } else { 0 },
                    3 => if lf.strike_out != 0 { 1 } else { 0 },
                    4 => if lf.underline != 0 { 1 } else { 0 },
                    5 => get_font_point(&lf) as u32 as i64,
                    6 => {
                        let face = ui_common::decode_utf8_or_gbk(read_cstr_from_fixed(&lf.face_name));
                        clone_text_bytes(face.as_bytes()) as usize as i64
                    }
                    _ => 0,
                }
            }
            _ => 0,
        }
    }
}

pub(super) fn prepare_write_property_value(
    info: &LibDataTypeInfo,
    prop: &UnitProperty,
    hunit: HUnit,
    prop_index: i32,
    arg: i32,
    bits: u64,
    val: &mut UnitPropertyValue,
    tmp_buf: &mut Vec<u8>,
    lf_storage: &mut win_sys::LogFontA,
) {
    let val1 = bits as usize;
    match prop.kind {
        PropertyKind::PICK_SPEC_INT
        | PropertyKind::INT
        | PropertyKind::COLOR
        | PropertyKind::COLOR_TRANS
        | PropertyKind::COLOR_BACK => {
            val.int_val = val1 as i32;
        }
        PropertyKind::PICK_INT => {
            val.int_val = (val1 as i32).max(0);
        }
        PropertyKind::DOUBLE | PropertyKind::DATE_TIME => {
            val.double_val = f64::from_bits(bits);
        }
        PropertyKind::BOOL => {
            val.bool_val = if val1 != 0 { 1 } else { 0 };
        }
        PropertyKind::TEXT
        | PropertyKind::PICK_TEXT
        | PropertyKind::EDIT_PICK_TEXT
        | PropertyKind::FILE_NAME
        | PropertyKind::DATA_SOURCE
        | PropertyKind::DATA_PROVIDER
        | PropertyKind::DATA_COLUMN
        | PropertyKind::QUERY_TEXT
        | PropertyKind::QUERY_SQL => {
            val.text = if val1 != 0 {
                val1 as *mut c_char
            } else {
                b"\0".as_ptr() as *mut c_char
            };
        }
        PropertyKind::PIC
        | PropertyKind::ICON
        | PropertyKind::CURSOR
        | PropertyKind::MUSIC
        | PropertyKind::IMAGE_LIST
        | PropertyKind::CUSTOMIZE => {
            if val1 != 0 {
                let hdr = val1 as *const u32;
                let sz = unsafe { *hdr.add(1) as usize };
                if sz > 0 {
                    let src = unsafe {
                        core::slice::from_raw_parts((val1 as *const u8).add(8), sz)
                    };
                    if prop.kind == PropertyKind::CURSOR && sz >= 4 {
                        tmp_buf.extend_from_slice(src);
                        let idx = i32::from_le_bytes([
                            tmp_buf[0],
                            tmp_buf[1],
                            tmp_buf[2],
                            tmp_buf[3],
                        ]);
                        tmp_buf[..4].copy_from_slice(
                            &form_archive::cursor_index_to_win_id(idx).to_le_bytes(),
                        );
                        val.data = UnitPropertyBinary {
                            data: tmp_buf.as_mut_ptr(),
                            data_size: tmp_buf.len() as i32,
                        };
                    } else {
                        val.data = UnitPropertyBinary {
                            data: (val1 as *mut u8).wrapping_add(8),
                            data_size: sz as i32,
                        };
                    }
                }
            }
        }
        PropertyKind::FONT => {
            if arg == -1 {
                if val1 != 0 {
                    let fv = unsafe { &*(val1 as *const EasyFontValue) };
                    lf_storage.escapement = fv.angle;
                    lf_storage.orientation = fv.angle;
                    lf_storage.weight = if fv.bold != 0 { 700 } else { 0 };
                    lf_storage.italic = if fv.italic != 0 { 1 } else { 0 };
                    lf_storage.strike_out = if fv.strike_out != 0 { 1 } else { 0 };
                    lf_storage.underline = if fv.underline != 0 { 1 } else { 0 };
                    set_font_point(lf_storage, fv.point);
                    let name_bytes = if !fv.face_name.is_null() {
                        unsafe { CStr::from_ptr(fv.face_name).to_bytes() }
                    } else {
                        b""
                    };
                    if !name_bytes.is_empty() && name_bytes.len() < 32 {
                        write_cstr_to_fixed(&mut lf_storage.face_name, name_bytes);
                    } else {
                        write_cstr_to_fixed(&mut lf_storage.face_name, "宋体".as_bytes());
                    }
                    val.data = UnitPropertyBinary {
                        data: lf_storage as *mut _ as *mut u8,
                        data_size: size_of::<win_sys::LogFontA>() as i32,
                    };
                }
            } else {
                let mut got = false;
                if let Some(get_if) = info.get_interface {
                    if let Some(raw_get) = unsafe { get_if(InterfaceId::GET_PROPERTY_DATA) } {
                        let pfn: PfnGetPropertyData = unsafe { core::mem::transmute(raw_get) };
                        let mut cur = UnitPropertyValue::zeroed();
                        if unsafe { pfn(hunit, prop_index - 8, &mut cur) != 0 } {
                            unsafe {
                                if !cur.data.data.is_null()
                                    && cur.data.data_size == size_of::<win_sys::LogFontA>() as i32
                                {
                                    *lf_storage = *(cur.data.data as *const win_sys::LogFontA);
                                    got = true;
                                }
                            }
                        }
                    }
                }
                if !got {
                    *lf_storage = default_logfont_a();
                }
                match arg {
                    0 => {
                        let mut ang = (val1 as i32) % 3600;
                        if ang < 0 {
                            ang += 3600;
                        }
                        lf_storage.escapement = ang;
                        lf_storage.orientation = ang;
                    }
                    1 => lf_storage.weight = if val1 != 0 { 700 } else { 0 },
                    2 => lf_storage.italic = if val1 != 0 { 1 } else { 0 },
                    3 => lf_storage.strike_out = if val1 != 0 { 1 } else { 0 },
                    4 => lf_storage.underline = if val1 != 0 { 1 } else { 0 },
                    5 => set_font_point(lf_storage, val1 as i32),
                    6 => {
                        let nb = if val1 != 0 {
                            unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                        } else {
                            b""
                        };
                        if !nb.is_empty() && nb.len() < 32 {
                            write_cstr_to_fixed(&mut lf_storage.face_name, nb);
                        } else {
                            write_cstr_to_fixed(&mut lf_storage.face_name, "宋体".as_bytes());
                        }
                    }
                    _ => {}
                }
                val.data = UnitPropertyBinary {
                    data: lf_storage as *mut _ as *mut u8,
                    data_size: size_of::<win_sys::LogFontA>() as i32,
                };
            }
        }
        _ => {}
    }
}
