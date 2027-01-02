use core::ffi::{c_char, CStr};
use core::ptr;
use std::sync::atomic::{AtomicI32, Ordering};

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, PropWriter, K_MSG_DIALOG_KEY, K_MSG_TRAY_CALLBACK};
use crate::runtime::ui_host;

use super::props::WinFormProps;
use super::unit::{
    create_winform, get_all_property_data_winform, get_property_data_winform,
    notify_property_changed_winform, property_update_ui_winform,
};

static VETO_CLOSE: AtomicI32 = AtomicI32::new(1);
static DESTROY_EVENT_COUNT: AtomicI32 = AtomicI32::new(0);
static UNIT_DESTROYED_COUNT: AtomicI32 = AtomicI32::new(0);
static LAST_TRAY_ACTION: AtomicI32 = AtomicI32::new(0);

unsafe extern "system" fn mock_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    _p2: NotifyParam,
) -> NotifyRet {
    match msg {
        NotifySys::NRS_EVENT_NOTIFY => {
            if p1 != 0 {
                let ev = &mut *(p1 as *mut EventNotify);
                match ev.event_index {
                    12 => {
                        ev.has_ret_val = 1;
                        ev.ret_val = VETO_CLOSE.load(Ordering::SeqCst);
                        return 1;
                    }
                    2 => {
                        DESTROY_EVENT_COUNT.fetch_add(1, Ordering::SeqCst);
                        return 1;
                    }
                    9 => {
                        LAST_TRAY_ACTION.store(ev.arg_value[0], Ordering::SeqCst);
                        return 1;
                    }
                    _ => return 1,
                }
            }
            0
        }
        NotifySys::NRS_UNIT_DESTROIED => {
            UNIT_DESTROYED_COUNT.fetch_add(1, Ordering::SeqCst);
            1
        }
        _ => 0,
    }
}

fn make_2x2_png_alpha() -> Vec<u8> {
    // Minimal valid 1x1 semi-transparent red RGBA PNG (68 bytes).
    // Generated via standard PNG + zlib stored block (CRC32 & Adler32 verified).
    fn crc32(data: &[u8]) -> u32 {
        let mut c = 0xFFFF_FFFFu32;
        for &b in data {
            c ^= b as u32;
            for _ in 0..8 {
                c = if (c & 1) != 0 {
                    0xEDB8_8320 ^ (c >> 1)
                } else {
                    c >> 1
                };
            }
        }
        !c
    }
    fn push_chunk(out: &mut Vec<u8>, tag: &[u8; 4], payload: &[u8]) {
        out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
        let start = out.len();
        out.extend_from_slice(tag);
        out.extend_from_slice(payload);
        let crc = crc32(&out[start..]);
        out.extend_from_slice(&crc.to_be_bytes());
    }
    let mut png = Vec::new();
    png.extend_from_slice(&[137, 80, 78, 71, 13, 10, 26, 10]);
    let mut ihdr = Vec::new();
    ihdr.extend_from_slice(&1u32.to_be_bytes());
    ihdr.extend_from_slice(&1u32.to_be_bytes());
    ihdr.extend_from_slice(&[8, 6, 0, 0, 0]); // 8-bit RGBA
    push_chunk(&mut png, b"IHDR", &ihdr);
    // Raw scanline: filter=0, R=255, G=0, B=0, A=128
    let raw = [0u8, 255, 0, 0, 128];
    let mut s1 = 1u32;
    let mut s2 = 0u32;
    for &b in &raw {
        s1 = (s1 + b as u32) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    let adler = (s2 << 16) | s1;
    let mut z = vec![0x78, 0x01, 0x01, 0x05, 0x00, 0xFA, 0xFF];
    z.extend_from_slice(&raw);
    z.extend_from_slice(&adler.to_be_bytes());
    push_chunk(&mut png, b"IDAT", &z);
    push_chunk(&mut png, b"IEND", &[]);
    png
}

#[test]
fn winform_props_v1_to_v6_roundtrip() {
    let mut p = WinFormProps::default();
    p.title = "Rust纯Win32主窗口".to_owned();
    p.border = 1;
    p.back_color = 0x0033_6699;
    p.back_pic = make_2x2_png_alpha();
    p.back_pic_mode = 3;
    p.icon = vec![0x00, 0x00, 0x01, 0x00];
    p.max_btn = 1;
    p.min_btn = 1;
    p.ctrl_btn = 1;
    p.start_pos = 0;
    p.movable = 0;
    p.enter_move_focus = 1;
    p.esc_close = 1;
    p.f1_help = 1;
    p.help_file_name = "demo.hlp".to_owned();
    p.help_flags = 42;
    p.show_in_taskbar = 0;
    p.free_move = 1;
    p.shape = 13; // 五角星
    p.topmost = 1;
    p.keep_title_bar_active = 1;
    p.window_class = "MyCustomWinFormCls".to_owned();

    let mut wr = PropWriter::new();
    p.save(&mut wr);
    let bytes = wr.bytes();

    let mut p2 = WinFormProps::default();
    assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
    assert_eq!(p, p2);
}

#[test]
fn winform_runtime_lifecycle_reflect_props_and_close_veto() {
    let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_notify_sys));
    VETO_CLOSE.store(0, Ordering::SeqCst);
    DESTROY_EVENT_COUNT.store(0, Ordering::SeqCst);
    UNIT_DESTROYED_COUNT.store(0, Ordering::SeqCst);
    LAST_TRAY_ACTION.store(0, Ordering::SeqCst);

    unsafe {
        let hunit = create_winform(
            ptr::null_mut(),
            0,
            0,
            ptr::null_mut(),
            0,
            ptr::null_mut(),
            20,
            20,
            320,
            240,
            0x5001,
            crate::types::DTP_WIN,
            ptr::null_mut(),
            0,
        );
        assert_ne!(hunit, 0);
        let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
        assert!(!hwnd.is_null() && w32::IsWindow(hwnd) != 0);

        // 1. Container reflection query ('EDKR')
        assert_eq!(
            w32::SendMessageW(hwnd, ui_common::WM_EDK_QUERY_REFLECT, 0, 0),
            ui_common::EDK_REFLECT_MAGIC
        );

        // 2. Property updates & reads (title, back_color, PNG-Alpha back_pic, shape, topmost)
        let mut title_buf = b"TestForm\0".to_vec();
        let mut v = UnitPropertyValue::zeroed();
        v.text = title_buf.as_mut_ptr() as *mut c_char;
        notify_property_changed_winform(hunit, 0, &mut v, ptr::null_mut());

        let mut out = UnitPropertyValue::zeroed();
        assert_eq!(get_property_data_winform(hunit, 0, &mut out), 1);
        assert_eq!(CStr::from_ptr(out.text).to_str().unwrap(), "TestForm");

        let mut png = make_2x2_png_alpha();
        v = UnitPropertyValue::zeroed();
        v.data = UnitPropertyBinary {
            data: png.as_mut_ptr(),
            data_size: png.len() as i32,
        };
        notify_property_changed_winform(hunit, 3, &mut v, ptr::null_mut());
        assert_eq!(property_update_ui_winform(hunit, 4), 1); // 底图方式 enabled

        v = UnitPropertyValue::zeroed();
        v.int_val = 13; // 五角星 shape
        notify_property_changed_winform(hunit, 20, &mut v, ptr::null_mut());
        assert_eq!(get_property_data_winform(hunit, 20, &mut out), 1);
        assert_eq!(out.int_val, 13);

        // 3. GetAllPropertyData + LangCnv round-trip
        let hg = get_all_property_data_winform(hunit);
        assert!(!hg.is_null());
        let sz = w32::GlobalSize(hg) as i32;
        let locked = w32::GlobalLock(hg) as *mut u8;
        let mut p_round = WinFormProps::default();
        assert!(p_round.load(locked, sz));
        assert_eq!(p_round.title, "TestForm");
        assert_eq!(p_round.shape, 13);
        assert_eq!(p_round.back_pic, png);
        w32::GlobalUnlock(hg);
        w32::GlobalFree(hg);

        // 4. Tray callback event 9
        w32::SendMessageW(
            hwnd,
            K_MSG_TRAY_CALLBACK,
            100,
            w32::WM_LBUTTONDBLCLK as isize,
        );
        assert_eq!(LAST_TRAY_ACTION.load(Ordering::SeqCst), 2);

        // 5. WM_CLOSE veto (event 12 returns 0 -> stays alive)
        w32::SendMessageW(hwnd, w32::WM_CLOSE, 0, 0);
        assert_ne!(w32::IsWindow(hwnd), 0);

        // 6. Allow close via K_MSG_DIALOG_KEY(VK_ESCAPE) -> destroys form + fires event 2 & NRS_UNIT_DESTROIED
        VETO_CLOSE.store(1, Ordering::SeqCst);
        let handled = w32::SendMessageW(hwnd, K_MSG_DIALOG_KEY, w32::VK_ESCAPE, hwnd as isize);
        assert_eq!(handled, 1);
        assert_eq!(w32::IsWindow(hwnd), 0);
        assert_eq!(DESTROY_EVENT_COUNT.load(Ordering::SeqCst), 1);
        assert_eq!(UNIT_DESTROYED_COUNT.load(Ordering::SeqCst), 1);
        assert!(ui_host::get_hwnd_of_cwnd_object(hunit).is_null());
    }
    edk::host::set_notify_sys(prev_notify);
}
