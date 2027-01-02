use super::*;
use core::ffi::{c_char, c_void};
#[cfg(windows)]
use core::ffi::CStr;
use core::ptr;
use core::sync::atomic::{AtomicI32, Ordering};
use edk::abi::{
    MDataInf, NotifyParam, NotifyRet, NotifySys, DT_IS_ARY, SDT_BOOL, SDT_DOUBLE, SDT_INT,
    SDT_PTR, SDT_TEXT,
};
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

static ERR_COUNT: AtomicI32 = AtomicI32::new(0);

fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
    static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
    MAP.get_or_init(|| Mutex::new(HashMap::new()))
}

unsafe extern "system" fn mock_notify(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    match msg {
        NotifySys::NRS_MALLOC => {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                alloc_map().lock().unwrap().insert(ptr as usize, layout);
            }
            ptr as usize
        }
        NotifySys::NRS_MREALLOC => {
            let new_sz = p2.max(1);
            let new_layout = Layout::from_size_align(new_sz, 8).unwrap();
            let new_ptr = alloc_zeroed(new_layout);
            if new_ptr.is_null() {
                return 0;
            }
            if p1 != 0 {
                if let Some(old_layout) = alloc_map().lock().unwrap().remove(&p1) {
                    let copy_n = old_layout.size().min(new_sz);
                    ptr::copy_nonoverlapping(p1 as *const u8, new_ptr, copy_n);
                    dealloc(p1 as *mut u8, old_layout);
                }
            }
            alloc_map().lock().unwrap().insert(new_ptr as usize, new_layout);
            new_ptr as usize
        }
        NotifySys::NRS_MFREE => {
            if p1 != 0 {
                if let Some(layout) = alloc_map().lock().unwrap().remove(&p1) {
                    dealloc(p1 as *mut u8, layout);
                }
            }
            0
        }
        NotifySys::NRS_RUNTIME_ERR => {
            ERR_COUNT.fetch_add(1, Ordering::SeqCst);
            0
        }
        _ => 0,
    }
}

fn call_cmd(slot: usize, args: &mut [MDataInf]) -> MDataInf {
    let info = unsafe { &*crate::edk_lib_info() };
    let fns = unsafe { core::slice::from_raw_parts(info.cmds_func, info.cmd_count as usize) };
    let mut ret = MDataInf::zeroed();
    unsafe {
        fns[slot](&mut ret, args.len() as i32, args.as_mut_ptr());
    }
    ret
}

fn mk_i32(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

fn mk_f64(v: f64) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_DOUBLE;
    m.value.double_val = v;
    m
}

fn mk_bool(v: bool) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_BOOL;
    m.value.bool_val = if v { 1 } else { 0 };
    m
}

fn mk_text(buf: &mut Vec<u8>, s: &str) -> MDataInf {
    buf.clear();
    buf.extend_from_slice(s.as_bytes());
    buf.push(0);
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = buf.as_mut_ptr() as *mut c_char;
    m
}

#[test]
fn group1_math_logic_bitwise_convert_array_and_other() {
    let _host_lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    let prev_notify = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_notify));

    // 1. Math & Bitwise
    let r = call_cmd(17, &mut [mk_f64(100.0), mk_f64(3.0), mk_f64(4.0)]);
    assert_eq!(unsafe { r.value.double_val }, 8.0);
    let r = call_cmd(18, &mut [mk_f64(100.0), mk_f64(7.0), mk_f64(2.0)]);
    assert_eq!(unsafe { r.value.double_val }, 0.0);
    let r = call_cmd(24, &mut [mk_f64(-2.3)]);
    assert_eq!(unsafe { r.value.int_val }, -3);
    let r = call_cmd(25, &mut [mk_f64(-2.3)]);
    assert_eq!(unsafe { r.value.int_val }, -2);
    for command in [24, 25] {
        let r = call_cmd(command, &mut [mk_f64(-1.0 + f64::EPSILON)]);
        assert_eq!(unsafe { r.value.int_val }, -1);
    }
    let r = call_cmd(26, &mut [mk_f64(123.456), mk_i32(2)]);
    assert!((unsafe { r.value.double_val } - 123.46).abs() < 1e-9);
    let r = call_cmd(48, &mut [mk_i32(0x0F)]);
    assert_eq!(unsafe { r.value.int_val }, !0x0F);
    let r = call_cmd(49, &mut [mk_i32(0xFF), mk_i32(0x3C), mk_i32(0x0F)]);
    assert_eq!(unsafe { r.value.int_val }, 0x0C);
    let r = call_cmd(638, &mut [mk_i32(1), mk_i32(8)]);
    assert_eq!(unsafe { r.value.int_val }, 256);
    let r = call_cmd(640, &mut [mk_i32(0x1234), mk_i32(0x5678)]);
    assert_eq!(unsafe { r.value.int_val }, 0x5678_1234);

    // 2. Add text + Logic compare + TextLikeEqu
    let (mut b1, mut b2) = (Vec::new(), Vec::new());
    for (position, expected) in [(None, 65), (Some(0), 0), (Some(-1), 0), (Some(4), 0)] {
        let p = position.map_or_else(MDataInf::zeroed, mk_i32);
        let r = call_cmd(81, &mut [mk_text(&mut b1, "ABC"), p]);
        assert_eq!(unsafe { r.value.int_val }, expected);
    }
    let r = call_cmd(19, &mut [mk_text(&mut b1, "你好"), mk_text(&mut b2, "世界")]);
    assert_eq!(read_text_lossy(&r), "你好世界");
    edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);

    let r = call_cmd(44, &mut [mk_text(&mut b1, "你好世界"), mk_text(&mut b2, "你好")]);
    assert_eq!(unsafe { r.value.bool_val }, 1);
    let r = call_cmd(38, &mut [mk_text(&mut b1, "中文"), mk_text(&mut b2, "中文")]);
    assert_eq!(unsafe { r.value.bool_val }, 1);
    let r = call_cmd(40, &mut [mk_i32(3), mk_i32(5)]);
    assert_eq!(unsafe { r.value.bool_val }, 1);

    // 3. Multi-D Array lifecycle
    let mut ary_ptr: *mut c_void = ptr::null_mut();
    let mk_ary_var = |p: &mut *mut c_void| {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT | DT_IS_ARY;
        m.value.pp_ary_data = p as *mut *mut c_void;
        m
    };
    call_cmd(55, &mut [mk_ary_var(&mut ary_ptr), mk_bool(false), mk_i32(2), mk_i32(3)]);
    let r = call_cmd(56, &mut [mk_ary_var(&mut ary_ptr)]);
    assert_eq!(unsafe { r.value.int_val }, 6);
    let r = call_cmd(57, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2)]);
    assert_eq!(unsafe { r.value.int_val }, 3);

    // RemoveAll -> Add -> Ins -> Sort -> Remove -> Zero
    call_cmd(62, &mut [mk_ary_var(&mut ary_ptr)]);
    assert_eq!(unsafe { call_cmd(56, &mut [mk_ary_var(&mut ary_ptr)]).value.int_val }, 0);
    call_cmd(59, &mut [mk_ary_var(&mut ary_ptr), mk_i32(30)]);
    call_cmd(59, &mut [mk_ary_var(&mut ary_ptr), mk_i32(10)]);
    call_cmd(60, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2), mk_i32(20)]);
    call_cmd(63, &mut [mk_ary_var(&mut ary_ptr), mk_bool(true)]);
    unsafe {
        let hdr = parse_array_header(ary_ptr).unwrap();
        assert_eq!(hdr.total_elems, 3);
        let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 3);
        assert_eq!(s, &[10, 20, 30]);
    }
    let r = call_cmd(61, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2), mk_i32(1)]);
    assert_eq!(unsafe { r.value.int_val }, 1);
    call_cmd(561, &mut [mk_ary_var(&mut ary_ptr)]);
    unsafe {
        let hdr = parse_array_header(ary_ptr).unwrap();
        let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 2);
        assert_eq!(s, &[0, 0]);
        free_array_and_elements(ary_ptr, SDT_INT);
    }

    // 3b. Easy Language ABI: AS_RECEIVE_VAR_ARRAY / AS_RECEIVE_ARRAY_DATA pass element type without DT_IS_ARY
    let mut raw_ary_ptr: *mut c_void = ptr::null_mut();
    let mk_raw_ary_var = |p: &mut *mut c_void| {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.pp_ary_data = p as *mut *mut c_void;
        m
    };
    call_cmd(55, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_bool(false), mk_i32(0)]);
    call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(42)]);
    call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(7)]);
    call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(19)]);
    call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(3)]);
    call_cmd(63, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_bool(true)]);
    unsafe {
        let hdr = parse_array_header(raw_ary_ptr).unwrap();
        assert_eq!(hdr.total_elems, 4);
        let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
        assert_eq!(s, &[3, 7, 19, 42]);
    }
    let mut copy_dst_ptr: *mut c_void = ptr::null_mut();
    let mut src_ary_data = MDataInf::zeroed();
    src_ary_data.dt_data_type = SDT_INT;
    src_ary_data.value.ary_data = raw_ary_ptr;
    call_cmd(58, &mut [mk_raw_ary_var(&mut copy_dst_ptr), src_ary_data]);
    unsafe {
        let hdr = parse_array_header(copy_dst_ptr).unwrap();
        let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
        assert_eq!(s, &[3, 7, 19, 42]);
        free_array_and_elements(copy_dst_ptr, SDT_INT);
    }
    call_cmd(561, &mut [mk_raw_ary_var(&mut raw_ary_ptr)]);
    unsafe {
        let hdr = parse_array_header(raw_ary_ptr).unwrap();
        let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
        assert_eq!(s, &[0, 0, 0, 0]);
    }
    call_cmd(62, &mut [mk_raw_ary_var(&mut raw_ary_ptr)]);
    unsafe {
        let hdr = parse_array_header(raw_ary_ptr).unwrap();
        assert_eq!(hdr.total_elems, 0);
        free_array_and_elements(raw_ary_ptr, SDT_INT);
    }

    // 4. Conversions
    let r = call_cmd(89, &mut [mk_text(&mut b1, "－１２３．４５")]);
    assert!((unsafe { r.value.double_val } - (-123.45)).abs() < 1e-9);
    let r = call_cmd(114, &mut [mk_f64(1205.34), mk_bool(false)]);
    assert_eq!(read_text_lossy(&r), "壹仟贰佰零伍点叁肆");
    edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
    let r = call_cmd(115, &mut [mk_f64(12345.67), mk_bool(false)]);
    assert_eq!(read_text_lossy(&r), "壹万贰仟叁佰肆拾伍元陆角柒分");
    edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
    let r = call_cmd(116, &mut [mk_f64(1234567.895), mk_i32(2), mk_bool(true)]);
    assert_eq!(read_text_lossy(&r), "1,234,567.90");
    edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
    let r = call_cmd(666, &mut [mk_text(&mut b1, "0x1A2B")]);
    assert_eq!(unsafe { r.value.int_val }, 0x1A2B);
    let r = call_cmd(667, &mut [mk_text(&mut b1, "0b1010_0101")]);
    assert_eq!(unsafe { r.value.int_val }, 0b1010_0101);
    let r = call_cmd(684, &mut [mk_i32(0x1234_5678)]);
    assert_eq!(unsafe { r.value.int_val }, 0x7856_3412);
    let target: usize = 0x1357_2468;
    let mut p_arg = MDataInf::zeroed();
    p_arg.dt_data_type = SDT_PTR;
    p_arg.value.uintptr_val = (&target as *const usize) as usize;
    let r = call_cmd(693, &mut [p_arg]);
    assert_eq!(unsafe { r.value.intptr_val } as usize, target);

    // 5. Debug & Other
    let before = ERR_COUNT.load(Ordering::SeqCst);
    call_cmd(199, &mut [mk_bool(false)]);
    assert_eq!(ERR_COUNT.load(Ordering::SeqCst), before + 1);

    let r = call_cmd(201, &mut [mk_bool(false), mk_i32(11), mk_i32(22)]);
    assert_eq!(unsafe { r.value.int_val }, 22);
    let r = call_cmd(202, &mut [mk_i32(2), mk_i32(10), mk_i32(20), mk_i32(30)]);
    assert_eq!(unsafe { r.value.int_val }, 20);
    let r = call_cmd(206, &mut [mk_i32(0x11), mk_i32(0x22), mk_i32(0x33)]);
    assert_eq!(unsafe { r.value.int_val }, 0x0033_2211);
    let r = call_cmd(572, &mut []);
    assert_eq!(unsafe { r.value.int_val }, 1);
    let r = call_cmd(679, &mut []);
    let expected = if cfg!(feature = "ert") { 1.0 } else { 5.7 };
    assert!((unsafe { r.value.double_val } - expected).abs() < 1e-9);

    let mut dst_u32: u32 = 0;
    let mut dst_arg = MDataInf::zeroed();
    dst_arg.dt_data_type = SDT_INT;
    dst_arg.value.uintptr_val = (&mut dst_u32 as *mut u32) as usize;
    call_cmd(581, &mut [mk_i32(0xCAFE_BABEu32 as i32), dst_arg, MDataInf::zeroed()]);
    assert_eq!(dst_u32, 0xCAFE_BABE);

    #[cfg(windows)]
    {
        let mut out_ptr: *mut c_char = ptr::null_mut();
        let mut err_ptr: *mut c_char = ptr::null_mut();
        let mut code: i32 = -1;
        let mut a_out = MDataInf::zeroed();
        a_out.dt_data_type = SDT_TEXT;
        a_out.value.pp_text = &mut out_ptr;
        let mut a_err = MDataInf::zeroed();
        a_err.dt_data_type = SDT_TEXT;
        a_err.value.pp_text = &mut err_ptr;
        let mut a_code = MDataInf::zeroed();
        a_code.dt_data_type = SDT_INT;
        a_code.value.p_int = &mut code;
        let r = call_cmd(
            678,
            &mut [
                mk_text(&mut b1, "cmd.exe /c echo HELLO_KRNLN_RS"),
                a_out,
                a_err,
                a_code,
            ],
        );
        assert_eq!(unsafe { r.value.bool_val }, 1);
        assert_eq!(code, 0);
        assert!(!out_ptr.is_null());
        let out_s = unsafe { CStr::from_ptr(out_ptr).to_string_lossy().into_owned() };
        assert!(out_s.contains("HELLO_KRNLN_RS"), "got stdout={out_s:?}");
        edk::host::free(out_ptr as *mut c_void);
        edk::host::free(err_ptr as *mut c_void);
    }
    edk::host::set_notify_sys(prev_notify);
}
