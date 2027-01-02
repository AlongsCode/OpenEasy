//! 支持库入口与元数据注册（构建动态 .fne 与静态 _static.lib）。

pub mod commands;
pub mod constants;
pub mod runtime;
#[cfg(not(feature = "ert"))]
pub mod types;
#[cfg(feature = "ert")]
#[path = "ert/types.rs"]
pub mod types;
#[cfg(feature = "ert")]
mod ert;

#[cfg(any(feature = "ert", feature = "win32-provider"))]
mod reserved;
#[cfg(any(feature = "ert", feature = "win32-provider"))]
mod window_service_abi;
#[cfg(feature = "win32-provider")]
#[path = "../../thirdrt/win32/src/registry.rs"]
mod win32_registry;
#[cfg(feature = "win32-provider")]
pub use win32_registry::*;

#[cfg(not(any(feature = "ert", feature = "win32-provider")))]
fn krnln_on_notify(
    msg: edk::abi::NotifyLib,
    p1: edk::abi::NotifyParam,
    p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_GUI_VTABLE {
        return runtime::gui::query();
    }
    if msg == edk::abi::NotifyLib::NAS_GET_JSON_VTABLE {
        return edk::abi::notify_ptr(runtime::json::vtable());
    }
    if msg == edk::abi::NotifyLib::NAS_GET_ASYNC_VTABLE {
        return edk::abi::notify_ptr(runtime::async_rt::vtable());
    }
    if let Some(ret) = runtime::ui_host::try_dispatch_notify_lib(msg, p1, p2) {
        return ret;
    }
    if let Some(ret) = runtime::image::try_dispatch_notify_image(msg, p1, p2) {
        return ret;
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        runtime::timer_rt::shutdown_all();
        runtime::ui_host::shutdown();
        runtime::image::clear_all();
        runtime::file_io::close_all();
        runtime::edb::close_all();
        commands::fn_load_epk_file::unload_all();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

/// The Linux IDE links this trusted core directly. Its metadata and command
/// pointers have static lifetime, just like GetNewInf in the Windows FNE.
#[cfg(all(target_os = "linux", feature = "static-lib", not(feature = "ert")))]
#[no_mangle]
pub extern "C" fn krnln_static_lib_info() -> *const edk::abi::LibInfo {
    edk_lib_info()
}

#[cfg(not(any(feature = "ert", feature = "win32-provider")))]
edk::edk_scaffold_library! {
    notify_name: "krnln_ProcessNotifyLib",
    guid: "d09f2340818511d396f6aaf844c7e325",
    name: "系统核心支持库",
    version: (6, 0, 1),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本支持库是 OpenEasy 的核心库，为系统本身和每个易程序提供必需的功能支持",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | 0x1u32),
    author: "OpenEasy contributors",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "shell32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "ole32.lib", "oleaut32.lib", "uuid.lib"],
    categories: (23, "0001流程控制\00014算术运算\00005逻辑比较\00015位运算\00002变量操作\00000数组操作\00000环境存取\00000拼音处理\00000文本操作\00000字节集操作\00000数值转换\00000时间操作\00000磁盘操作\00000文件读写\00000系统处理\00000媒体播放\00000程序调试\00000其他\00021数据库\00000网络通信\00000易向导\00000控制台操作\00000易包\0"),
    commands: commands::COMMANDS,
    constants: constants::CONSTANTS,
    data_types: types::TYPES,
    init_types: types::init_text_defaults,
    on_notify: krnln_on_notify,
}

#[cfg(feature = "ert")]
#[path = "ert/registry.rs"]
mod ert_registry;
#[cfg(feature = "ert")]
pub use ert_registry::*;
#[cfg(all(feature = "ert", test))]
pub(crate) use ert_registry::ANDROID_EXCLUDED_SLOTS;

#[cfg(test)]
pub(crate) static TEST_HOST_LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());

#[cfg(all(test, not(any(feature = "ert", feature = "win32-provider"))))]
mod tests {
    use super::*;
    use core::ptr;
    use edk::abi::{DecodedImageRgba, ImageDecodeRequest, NotifyLib};

    #[test]
    fn runtime_value_and_datetime_roundtrip() {
        assert_eq!(runtime::value::to_halfwidth("１２３．４５　Ａ"), "123.45 A");
        assert!((runtime::value::parse_text_to_f64("  －１２．５abc") + 12.5).abs() < 1e-12);
        assert_eq!(runtime::value::parse_text_to_i64("＋４２xyz"), 42);
        assert_eq!(runtime::value::double_to_text(123.45), "123.45");
        assert_eq!(runtime::value::double_to_text(-0.0), "0");
        assert_eq!(runtime::value::round_double(123.456, 2), 123.46);
        assert_eq!(runtime::value::round_double(1254.0, -2), 1300.0);
        assert_eq!(runtime::value::num_to_chinese_text(12.5, true), "十二点五");
        assert_eq!(runtime::value::num_to_rmb_text(100.05, false), "壹佰元零伍分");

        runtime::value::seed_random(Some(42));
        let r1 = runtime::value::next_random_range(10, 20);
        runtime::value::seed_random(Some(42));
        let r2 = runtime::value::next_random_range(10, 20);
        assert!((10..=20).contains(&r1));
        assert_eq!(r1, r2);

        let d = runtime::datetime::ymd_hms_to_date(2026, 12, 8, 14, 30, 5);
        let p = runtime::datetime::date_to_ymd_hms(d);
        assert_eq!((p.year, p.month, p.day, p.hour, p.minute, p.second), (2026, 12, 8, 14, 30, 5));
        assert_eq!(runtime::datetime::format_datetime_utf8(d, 1), "2026年12月8日14时30分5秒");
        assert_eq!(runtime::datetime::format_datetime_utf8(d, 2), "2026年12月8日");
        assert_eq!(runtime::datetime::format_datetime_utf8(d, 3), "14时30分5秒");
        let parsed = runtime::datetime::parse_datetime_utf8("2026年12月8日14时30分5秒").unwrap();
        assert!((parsed - d).abs() < 1e-6);
        let d2 = runtime::datetime::time_add(d, 5, 10);
        assert_eq!(runtime::datetime::time_diff(d2, d, 5), 10.0);
        assert!(runtime::datetime::now_local() > 40_000.0);
    }

    #[test]
    fn runtime_image_bmp_png_gif_pcx_cur_and_notify_1003_1030_1032() {
        let info = unsafe { &*edk_lib_info() };
        let notify = info.notify.unwrap();

        // 1. BMP32 alpha roundtrip + NotifyLib 1030 / 1031 / 1032 / 1003
        let src = runtime::image::ImageRgba {
            width: 2,
            height: 2,
            format: runtime::image::ImageFormat::Bmp,
            has_alpha: true,
            hotspot_x: 0,
            hotspot_y: 0,
            rgba: vec![
                255, 0, 0, 255,   0, 255, 0, 128,
                0, 0, 255, 0,     255, 255, 0, 255,
            ],
        };
        let bmp32 = runtime::image::encode_bmp32(&src);
        assert_eq!(
            unsafe { notify(NotifyLib::NAS_GET_PIC_DATA_TYPE, bmp32.as_ptr() as usize, bmp32.len()) },
            runtime::image::ImageFormat::Bmp as usize
        );

        let req = ImageDecodeRequest {
            data: bmp32.as_ptr(),
            size: bmp32.len() as u32,
            desired_icon_size: 32,
        };
        let mut out = DecodedImageRgba::zeroed();
        assert_eq!(
            unsafe {
                notify(
                    NotifyLib::NAS_DECODE_IMAGE_RGBA,
                    &req as *const _ as usize,
                    &mut out as *mut _ as usize,
                )
            },
            1
        );
        assert_eq!((out.width, out.height, out.format, out.has_alpha), (2, 2, 2, 1));
        let dec_px = unsafe { core::slice::from_raw_parts(out.rgba, 16) };
        assert_eq!(dec_px, &src.rgba[..]);
        assert_eq!(
            unsafe { notify(NotifyLib::NAS_FREE_DECODED_IMAGE, &mut out as *mut _ as usize, 0) },
            1
        );
        assert!(out.rgba.is_null());

        #[cfg(windows)]
        {
            let hbmp = unsafe {
                notify(NotifyLib::NAS_GET_HBITMAP, bmp32.as_ptr() as usize, bmp32.len())
            };
            assert_ne!(hbmp, 0);
            unsafe { edk::ui::win32::DeleteObject(hbmp as edk::abi::Handle) };
        }

        // 2. Minimal valid 1x1 RGBA PNG (stored zlib block, alpha=128)
        fn crc32(bytes: &[u8]) -> u32 {
            let mut crc = 0xFFFF_FFFFu32;
            for &b in bytes {
                crc ^= b as u32;
                for _ in 0..8 {
                    crc = if (crc & 1) != 0 {
                        (crc >> 1) ^ 0xEDB8_8320
                    } else {
                        crc >> 1
                    };
                }
            }
            !crc
        }
        fn push_chunk(dst: &mut Vec<u8>, tag: &[u8; 4], payload: &[u8]) {
            dst.extend_from_slice(&(payload.len() as u32).to_be_bytes());
            let start = dst.len();
            dst.extend_from_slice(tag);
            dst.extend_from_slice(payload);
            let c = crc32(&dst[start..]);
            dst.extend_from_slice(&c.to_be_bytes());
        }
        let mut png = b"\x89PNG\r\n\x1A\n".to_vec();
        push_chunk(&mut png, b"IHDR", &[0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0]);
        // zlib stored block for filter=0 + RGBA(10, 20, 30, 128)
        let raw_scan = [0u8, 10, 20, 30, 128];
        let mut adler_a = 1u32;
        let mut adler_b = 0u32;
        for &b in &raw_scan {
            adler_a = (adler_a + b as u32) % 65521;
            adler_b = (adler_b + adler_a) % 65521;
        }
        let adler = (adler_b << 16) | adler_a;
        let mut z = vec![0x78, 0x01, 0x01, 5, 0, 0xFA, 0xFF];
        z.extend_from_slice(&raw_scan);
        z.extend_from_slice(&adler.to_be_bytes());
        push_chunk(&mut png, b"IDAT", &z);
        push_chunk(&mut png, b"IEND", &[]);
        let png_img = runtime::image::decode(&png, 32).expect("PNG decode");
        assert_eq!((png_img.width, png_img.height, png_img.format, png_img.has_alpha), (1, 1, runtime::image::ImageFormat::Png, true));
        assert_eq!(png_img.rgba, vec![10, 20, 30, 128]);

        // 3. CUR wrapping the PNG with hotspot (3, 7)
        let mut cur = vec![0, 0, 2, 0, 1, 0];
        cur.extend_from_slice(&[1, 1, 0, 0, 3, 0, 7, 0]);
        cur.extend_from_slice(&(png.len() as u32).to_le_bytes());
        cur.extend_from_slice(&22u32.to_le_bytes());
        cur.extend_from_slice(&png);
        let cur_img = runtime::image::decode(&cur, 32).expect("CUR decode");
        assert_eq!((cur_img.format, cur_img.hotspot_x, cur_img.hotspot_y), (runtime::image::ImageFormat::Cur, 3, 7));

        // 4. Minimal 1x1 GIF89a (red pixel)
        let gif: [u8; 35] = [
            b'G', b'I', b'F', b'8', b'9', b'a', 1, 0, 1, 0, 0x80, 0, 0,
            255, 0, 0, 0, 0, 0,
            0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0,
            2, 2, 0x44, 0x01, 0, 0x3B,
        ];
        let gif_img = runtime::image::decode(&gif, 32).expect("GIF decode");
        assert_eq!((gif_img.width, gif_img.height, gif_img.format), (1, 1, runtime::image::ImageFormat::Gif));
        assert_eq!(gif_img.rgba, vec![255, 0, 0, 255]);

        // 5. Minimal 2x1 PCX-1 monochrome
        let mut pcx1 = vec![0u8; 129];
        pcx1[0] = 10;
        pcx1[1] = 3;
        pcx1[2] = 1;
        pcx1[3] = 1;
        pcx1[8] = 1; // xmax=1 -> w=2
        pcx1[65] = 1; // 1 plane
        pcx1[66] = 1; // 1 byte/line
        pcx1[128] = 0x80; // pixel0=white, pixel1=black
        let pcx_img = runtime::image::decode(&pcx1, 32).expect("PCX1 decode");
        assert_eq!((pcx_img.width, pcx_img.height, pcx_img.format), (2, 1, runtime::image::ImageFormat::Pcx1));
        assert_eq!(pcx_img.rgba, vec![255, 255, 255, 255, 0, 0, 0, 255]);

        // 6. Picture cache load/unload
        let pid = runtime::image::load_picture_bytes(&png);
        assert!(pid > 0);
        assert!(runtime::image::get_picture(pid).is_some());
        assert!(runtime::image::unload_picture(pid));
        assert!(runtime::image::get_picture(pid).is_none());
    }

    #[cfg(windows)]
    #[test]
    fn runtime_ui_host_1007_to_1011_and_foreign_common_events() {
        let _host_lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        use core::sync::atomic::{AtomicPtr, Ordering};
        use std::sync::Mutex;
        static CAPTURED_EV: Mutex<Vec<(u32, u32, i32, i32)>> = Mutex::new(Vec::new());
        static PREV_FN: AtomicPtr<core::ffi::c_void> = AtomicPtr::new(ptr::null_mut());

        unsafe extern "system" fn mock_ev_notify(
            msg: edk::abi::NotifySys,
            p1: edk::abi::NotifyParam,
            p2: edk::abi::NotifyParam,
        ) -> edk::abi::NotifyRet {
            if msg == edk::abi::NotifySys::NRS_EVENT_NOTIFY && p1 != 0 {
                let ev = &*(p1 as *const edk::abi::EventNotify);
                CAPTURED_EV
                    .lock()
                    .unwrap()
                    .push((ev.form_id, ev.unit_id, ev.event_index, ev.arg_value[0]));
                return 1;
            }
            let prev = PREV_FN.load(Ordering::Acquire);
            if !prev.is_null() {
                let f: edk::abi::PfnNotifySys = core::mem::transmute(prev);
                return f(msg, p1, p2);
            }
            0
        }

        let info = unsafe { &*edk_lib_info() };
        let notify = info.notify.unwrap();
        let prev_notify = edk::host::get_notify_sys();
        PREV_FN.store(
            prev_notify.map_or(ptr::null_mut(), |f| f as *mut core::ffi::c_void),
            Ordering::Release,
        );
        edk::host::set_notify_sys(Some(mock_ev_notify));
        CAPTURED_EV.lock().unwrap().clear();

        let cls = edk::ui::to_wide_nul("STATIC");
        let empty = edk::ui::to_wide_nul("");
        let hwnd = unsafe {
            edk::ui::win32::CreateWindowExW(
                0,
                cls.as_ptr(),
                empty.as_ptr(),
                0x8000_0000,
                0,
                0,
                40,
                40,
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
            )
        };
        assert!(!hwnd.is_null());

        // 1007: create opaque HUNIT wrapper + install common-event hook; reject duplicate
        let hunit = unsafe { notify(NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND, hwnd as usize, 0) };
        assert_ne!(hunit, 0);
        assert_eq!(unsafe { notify(NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND, hwnd as usize, 0) }, 0);

        // 1010: get hwnd
        assert_eq!(unsafe { notify(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0) }, hwnd as usize);

        // 1015: bind foreign (form_id, unit_id) -> verify common events (-1, -9, -11, -12) fire!
        let meta = runtime::ui_host::ForeignUnitMeta {
            form_id: 0x7001,
            unit_id: 0x8002,
            in_design_mode: 0,
        };
        assert_eq!(
            unsafe {
                notify(
                    NotifyLib(runtime::ui_host::NAS_BIND_UNIT_META),
                    hunit,
                    (&meta as *const runtime::ui_host::ForeignUnitMeta) as usize,
                )
            },
            1
        );
        unsafe {
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_LBUTTONDOWN, 0, (12 << 16) | 7);
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_KEYDOWN, 0x41, 0);
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_CHAR, b'A' as usize, 0);
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_MOUSEWHEEL, (120usize) << 16, 0);
        }
        {
            let evs = CAPTURED_EV.lock().unwrap();
            assert!(evs.contains(&(0x7001, 0x8002, -1, 7)));
            assert!(evs.contains(&(0x7001, 0x8002, -9, 0x41)));
            assert!(evs.contains(&(0x7001, 0x8002, -11, b'A' as i32)));
            assert!(evs.contains(&(0x7001, 0x8002, -12, 1)));
        }

        // 1009: detach unhooks common events cleanly without destroying HWND
        assert_eq!(unsafe { notify(NotifyLib::NAS_DETACH_CWND_OBJECT, hunit, 0) }, hwnd as usize);
        assert_eq!(unsafe { notify(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0) }, 0);
        CAPTURED_EV.lock().unwrap().clear();
        unsafe {
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_LBUTTONDOWN, 0, 0);
        }
        assert!(CAPTURED_EV.lock().unwrap().is_empty());

        // 1011: re-attach (wire order: p1 = HWND, p2 = HUNIT) re-hooks common events
        assert_eq!(unsafe { notify(NotifyLib::NAS_ATTACH_CWND_OBJECT, hwnd as usize, hunit) }, 1);
        assert_eq!(unsafe { notify(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0) }, hwnd as usize);
        unsafe {
            edk::ui::win32::SendMessageW(hwnd, runtime::ui_common::w32::WM_RBUTTONUP, 0, (5 << 16) | 3);
        }
        assert!(CAPTURED_EV.lock().unwrap().contains(&(0x7001, 0x8002, -5, 3)));

        // 1008 with flags=0 destroys HWND and wrapper
        assert_eq!(unsafe { notify(NotifyLib::NAS_DELETE_CWND_OBJECT, hunit, 0) }, 1);
        assert_eq!(unsafe { edk::ui::win32::IsWindow(hwnd) }, 0);
        assert_eq!(unsafe { notify(NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0) }, 0);
        edk::host::set_notify_sys(prev_notify);
    }

    #[test]
    fn sdt_int_ptr_load_unload_pic_accepts_dirty_legacy_int() {
        use edk::abi::{MDataInf, MDataValue, SDT_BIN, SDT_INT, SDT_INT_PTR};

        let gif: [u8; 35] = [
            b'G', b'I', b'F', b'8', b'9', b'a', 1, 0, 1, 0, 0x80, 0, 0,
            255, 0, 0, 0, 0, 0,
            0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0,
            2, 2, 0x44, 0x01, 0, 0x3B,
        ];
        let mut bin_buf = Vec::with_capacity(8 + gif.len());
        bin_buf.extend_from_slice(&1i32.to_ne_bytes());
        bin_buf.extend_from_slice(&(gif.len() as i32).to_ne_bytes());
        bin_buf.extend_from_slice(&gif);

        let mut bin_val = MDataValue::zeroed();
        bin_val.bin_ptr = bin_buf.as_mut_ptr();
        let mut load_args = [MDataInf {
            value: bin_val,
            dt_data_type: SDT_BIN,
        }];
        let mut ret_pic = MDataInf::zeroed();
        unsafe {
            (commands::win32_sys::FN_LOAD_PIC.func)(&mut ret_pic, 1, load_args.as_mut_ptr());
        }
        let pic_dt = ret_pic.dt_data_type;
        let pic_id = unsafe { ret_pic.value.intptr_val };
        assert_eq!(pic_dt, SDT_INT_PTR);
        assert!(pic_id > 0);
        assert!(runtime::image::get_picture(pic_id as i32).is_some());

        // Pass legacy SDT_INT with dirty upper bits into fn_unload_pic (which takes edk::IntPtr)
        let mut legacy_val = MDataValue::zeroed();
        legacy_val.uint64_val = 0xDEAD_BEEF_0000_0000u64;
        legacy_val.int_val = pic_id as i32;
        let mut unload_args = [MDataInf {
            value: legacy_val,
            dt_data_type: SDT_INT,
        }];
        let mut ret_unload = MDataInf::zeroed();
        unsafe {
            (commands::win32_sys::FN_UNLOAD_PIC.func)(&mut ret_unload, 1, unload_args.as_mut_ptr());
        }
        assert!(runtime::image::get_picture(pic_id as i32).is_none());
    }
}
