use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use core::sync::atomic::{AtomicI32, Ordering};
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::ffi::CString;
use std::sync::{Mutex, OnceLock};

use edk::abi::*;

use crate::runtime::value;

use super::string_sink;

static ERR_COUNT: AtomicI32 = AtomicI32::new(0);

fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
    static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
    MAP.get_or_init(|| Mutex::new(HashMap::new()))
}

unsafe extern "system" fn mock_notify_sys(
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
        NotifySys::NAS_GET_JSON_VTABLE => {
            let info = &*crate::edk_lib_info();
            if let Some(n) = info.notify {
                n(NotifyLib::NAS_GET_JSON_VTABLE, p1, p2)
            } else {
                0
            }
        }
        _ => 0,
    }
}

struct TestJsonBox {
    slot: *mut JsonHandle,
}

impl TestJsonBox {
    fn new() -> Self {
        let mut b = Self {
            slot: ptr::null_mut(),
        };
        call_cmd(694, &mut [b.arg()]);
        b
    }

    fn arg(&mut self) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = JSON_DATA_TYPE;
        m.value.compound_data = (&mut self.slot as *mut *mut JsonHandle) as *mut c_void;
        m
    }
}

impl Drop for TestJsonBox {
    fn drop(&mut self) {
        call_cmd(696, &mut [self.arg()]);
    }
}

fn call_cmd(slot: usize, args: &mut [MDataInf]) -> MDataInf {
    let info = unsafe { &*crate::edk_lib_info() };
    let fns = unsafe { slice::from_raw_parts(info.cmds_func, info.cmd_count as usize) };
    let mut r = MDataInf::zeroed();
    unsafe {
        fns[slot](
            &mut r,
            args.len() as i32,
            if args.is_empty() {
                ptr::null_mut()
            } else {
                args.as_mut_ptr()
            },
        );
    }
    r
}

fn free_returned_json(r: &mut MDataInf) {
    let copy = value::copy_slot(r);
    let box_ptr = unsafe { copy.value.compound_data };
    if !box_ptr.is_null() {
        let mut a = MDataInf::zeroed();
        a.dt_data_type = JSON_DATA_TYPE;
        a.value.compound_data = box_ptr;
        call_cmd(696, &mut [a]);
        edk::host::free(box_ptr);
    }
}

fn mk_text(cs: &CString) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = cs.as_ptr() as *mut c_char;
    m
}

fn mk_i32(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

fn mk_bool(v: bool) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_BOOL;
    m.value.bool_val = if v { 1 } else { 0 };
    m
}

#[test]
fn json_metadata_notify_1035_and_all_44_commands() {
    let _lock = crate::TEST_HOST_LOCK
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    let prev = edk::host::get_notify_sys();
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let info = unsafe { &*crate::edk_lib_info() };
    assert!(info.data_type_count >= 54);
    assert_eq!(info.cmd_count, crate::commands::COMMANDS.len() as i32);

    // Type [51] metadata
    let jt = unsafe { &*info.data_type.add(51) };
    assert_eq!(unsafe { CStr::from_ptr(jt.name).to_str().unwrap() }, "JSON");
    assert_eq!(
        unsafe { CStr::from_ptr(jt.eg_name).to_str().unwrap() },
        "Json"
    );
    assert_eq!(jt.cmd_count, 48);
    assert_eq!(jt.element_count, 1);

    // NotifyLib 1035 & edk::host::json_vtable()
    let vt_host = edk::host::json_vtable();
    assert!(!vt_host.is_null());
    assert_eq!(
        vt_host,
        crate::runtime::json::vtable() as *const JsonVTable
    );

    // Parse BOM + UTF-8 + Emoji surrogate pair + 64-bit int
    let mut j = TestJsonBox::new();
    assert_eq!(unsafe { call_cmd(702, &mut [j.arg()]).value.int_val }, 0);
    assert_eq!(unsafe { call_cmd(704, &mut [j.arg()]).value.bool_val }, 1);

    let sample = CString::new("\u{FEFF}{\"name\":\"张三\\uD83D\\uDE00\",\"age\":28,\"big\":9007199254740993,\"pi\":3.14159,\"ok\":true,\"nil\":null,\"tags\":[\"Rust\",\"网络\"]}").unwrap();
    let r = call_cmd(697, &mut [j.arg(), mk_text(&sample)]);
    assert_eq!(unsafe { r.value.bool_val }, 1);
    assert_eq!(unsafe { call_cmd(702, &mut [j.arg()]).value.int_val }, 8);
    assert_eq!(unsafe { call_cmd(703, &mut [j.arg()]).value.int_val }, 7);

    let k_name = CString::new("name").unwrap();
    let k_age = CString::new("age").unwrap();
    let k_big = CString::new("big").unwrap();
    let k_pi = CString::new("pi").unwrap();
    let k_ok = CString::new("ok").unwrap();
    let k_miss = CString::new("missing").unwrap();
    let def_s = CString::new("默认").unwrap();

    let r = call_cmd(707, &mut [j.arg(), mk_text(&k_name), MDataInf::zeroed()]);
    assert_eq!(value::read_text_lossy(&r), "张三😀");
    edk::host::free(unsafe { r.value.text_ptr as *mut c_void });

    let r = call_cmd(708, &mut [j.arg(), mk_text(&k_age), MDataInf::zeroed()]);
    assert_eq!(unsafe { r.value.int_val }, 28);

    let r = call_cmd(709, &mut [j.arg(), mk_text(&k_big), MDataInf::zeroed()]);
    assert_eq!(unsafe { r.value.int64_val }, 9_007_199_254_740_993i64);

    let r = call_cmd(710, &mut [j.arg(), mk_text(&k_pi), MDataInf::zeroed()]);
    assert!((unsafe { r.value.double_val } - 3.14159).abs() < 1e-9);

    let r = call_cmd(711, &mut [j.arg(), mk_text(&k_ok), MDataInf::zeroed()]);
    assert_eq!(unsafe { r.value.bool_val }, 1);

    let r = call_cmd(707, &mut [j.arg(), mk_text(&k_miss), mk_text(&def_s)]);
    assert_eq!(value::read_text_lossy(&r), "默认");
    edk::host::free(unsafe { r.value.text_ptr as *mut c_void });

    // Keys insertion order (715)
    let r = call_cmd(715, &mut [j.arg()]);
    let kary = unsafe { r.value.ary_data };
    assert!(!kary.is_null());
    unsafe {
        let hdr = value::parse_array_header(kary).unwrap();
        assert_eq!(hdr.total_elems, 7);
        let ptrs = hdr.data_ptr as *const *const c_char;
        assert_eq!(CStr::from_ptr(*ptrs.add(0)).to_str().unwrap(), "name");
        assert_eq!(CStr::from_ptr(*ptrs.add(6)).to_str().unwrap(), "tags");
        value::free_array_and_elements(kary, SDT_TEXT);
    }

    // Invalid parse preserves previous object & records GetLastError (733)
    let bad = CString::new("{\"a\":[1,2,}").unwrap();
    assert_eq!(
        unsafe { call_cmd(697, &mut [j.arg(), mk_text(&bad)]).value.bool_val },
        0
    );
    let r = call_cmd(733, &mut [j.arg()]);
    assert!(!value::read_text_lossy(&r).is_empty());
    edk::host::free(unsafe { r.value.text_ptr as *mut c_void });
    assert_eq!(unsafe { call_cmd(703, &mut [j.arg()]).value.int_val }, 7);

    // ToBin(indent=2) -> ParseBin -> Equals (700, 698, 732)
    let r_bin = call_cmd(700, &mut [j.arg(), mk_i32(2)]);
    let mut j2 = TestJsonBox::new();
    let mut bin_arg = MDataInf::zeroed();
    bin_arg.dt_data_type = SDT_BIN;
    bin_arg.value.bin_ptr = unsafe { r_bin.value.bin_ptr };
    assert_eq!(
        unsafe { call_cmd(698, &mut [j2.arg(), bin_arg]).value.bool_val },
        1
    );
    edk::host::free(unsafe { r_bin.value.bin_ptr as *mut c_void });
    assert_eq!(
        unsafe { call_cmd(732, &mut [j.arg(), j2.arg()]).value.bool_val },
        1
    );

    // cmd[90] 到文本(JSON) + file_io::arg_to_text + value::format_mdata_debug
    let r_str = call_cmd(90, &mut [j.arg()]);
    let s90 = value::read_text_lossy(&r_str);
    assert!(s90.contains("\"age\":28"));
    edk::host::free(unsafe { r_str.value.text_ptr as *mut c_void });
    assert!(crate::runtime::file_io::arg_to_text(&j.arg()).contains("\"age\":28"));
    assert!(value::format_mdata_debug(&j.arg()).contains("\"age\":28"));

    // COW Copy (695) + SetPath (730) + GetPath (729) + AsText (728) + RemovePath (731)
    let mut a = TestJsonBox::new();
    let mut b = TestJsonBox::new();
    let p_user = CString::new("user.name").unwrap();
    let v_alice = CString::new("Alice").unwrap();
    let v_bob = CString::new("Bob").unwrap();
    assert_eq!(
        unsafe { call_cmd(730, &mut [a.arg(), mk_text(&p_user), mk_text(&v_alice)]).value.bool_val },
        1
    );
    call_cmd(695, &mut [b.arg(), a.arg()]);
    assert!(!a.slot.is_null());
    assert_eq!(a.slot, b.slot);
    assert_eq!(
        unsafe { call_cmd(730, &mut [b.arg(), mk_text(&p_user), mk_text(&v_bob)]).value.bool_val },
        1
    );
    assert_ne!(a.slot, b.slot);
    let mut ga = call_cmd(729, &mut [a.arg(), mk_text(&p_user)]);
    let ta = call_cmd(728, &mut [ga, MDataInf::zeroed()]);
    assert_eq!(value::read_text_lossy(&ta), "Alice");
    edk::host::free(unsafe { ta.value.text_ptr as *mut c_void });
    free_returned_json(&mut ga);

    // Array methods: SetArray(717), Push(719), InsertAt(722), SetAt(721), RemoveAt(723), At(720)
    let mut arr = TestJsonBox::new();
    call_cmd(717, &mut [arr.arg()]);
    call_cmd(719, &mut [arr.arg(), mk_i32(100)]);
    call_cmd(719, &mut [arr.arg(), mk_i32(300)]);
    call_cmd(722, &mut [arr.arg(), mk_i32(2), mk_i32(200)]);
    let rt = call_cmd(699, &mut [arr.arg(), MDataInf::zeroed()]);
    assert_eq!(value::read_text_lossy(&rt), "[100,200,300]");
    edk::host::free(unsafe { rt.value.text_ptr as *mut c_void });
    call_cmd(721, &mut [arr.arg(), mk_i32(-1), mk_i32(999)]);
    call_cmd(723, &mut [arr.arg(), mk_i32(1)]);
    let rt = call_cmd(699, &mut [arr.arg(), MDataInf::zeroed()]);
    assert_eq!(value::read_text_lossy(&rt), "[200,999]");
    edk::host::free(unsafe { rt.value.text_ptr as *mut c_void });

    // Chain Get/Set (734..737) + strict runtime error check
    let mut ch = TestJsonBox::new();
    let k_users = CString::new("users").unwrap();
    let v_zs = CString::new("张三").unwrap();
    assert_eq!(
        unsafe {
            call_cmd(
                737,
                &mut [
                    ch.arg(),
                    mk_text(&v_zs),
                    mk_text(&k_users),
                    mk_i32(2),
                    mk_text(&k_name),
                ],
            )
            .value
            .bool_val
        },
        1
    );
    let r_ch = call_cmd(
        736,
        &mut [ch.arg(), mk_text(&k_users), mk_i32(2), mk_text(&k_name)],
    );
    let r_ch_dt = r_ch.dt_data_type;
    assert_eq!(r_ch_dt, SDT_TEXT);
    assert_eq!(value::read_text_lossy(&r_ch), "张三");
    edk::host::free(unsafe { r_ch.value.text_ptr as *mut c_void });

    let errs0 = ERR_COUNT.load(Ordering::SeqCst);
    let k_bad = CString::new("no_such_key").unwrap();
    let mut r_err = call_cmd(736, &mut [ch.arg(), mk_text(&k_bad)]);
    assert_eq!(ERR_COUNT.load(Ordering::SeqCst), errs0 + 1);
    free_returned_json(&mut r_err);

    // Non-strict GetAny (734) missing key -> silent null, NO error
    let mut r_ns = call_cmd(734, &mut [ch.arg(), mk_text(&k_bad), mk_bool(false)]);
    assert_eq!(ERR_COUNT.load(Ordering::SeqCst), errs0 + 1);
    let r_ns_dt = r_ns.dt_data_type;
    assert_eq!(r_ns_dt, JSON_DATA_TYPE);
    free_returned_json(&mut r_ns);

    // SetAny (735) & GetAny (734) on array
    let mut lst = TestJsonBox::new();
    assert_eq!(
        unsafe { call_cmd(735, &mut [lst.arg(), mk_i32(1), mk_text(&v_zs)]).value.bool_val },
        1
    );
    let r_lst = call_cmd(734, &mut [lst.arg(), mk_i32(1), MDataInf::zeroed()]);
    assert_eq!(value::read_text_lossy(&r_lst), "张三");
    edk::host::free(unsafe { r_lst.value.text_ptr as *mut c_void });

    // Additional coverage: Set(705), Get(706), GetBin(712), Contains(713), Remove(714),
    // Merge(716), SetObject(718), Clear(701), At(720), AsInt..AsBool(724..727),
    // RemovePath(731), EPL 1D int array -> JSON array, WriteLine(170) & WriteText(168),
    // and cross-library C function-table calls via NotifyLib(1035).
    let mut obj = TestJsonBox::new();
    call_cmd(718, &mut [obj.arg()]);
    let k_a = CString::new("a").unwrap();
    let k_b = CString::new("b").unwrap();
    let k_bin = CString::new("payload").unwrap();
    let k_self = CString::new("self").unwrap();
    let k_nums = CString::new("nums").unwrap();
    assert_eq!(
        unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_a), mk_i32(42)]).value.bool_val },
        1
    );
    assert_eq!(
        unsafe { call_cmd(713, &mut [obj.arg(), mk_text(&k_a)]).value.bool_val },
        1
    );
    let mut got_a = call_cmd(706, &mut [obj.arg(), mk_text(&k_a)]);
    assert_eq!(
        unsafe { call_cmd(724, &mut [got_a, MDataInf::zeroed()]).value.int_val },
        42
    );
    assert_eq!(
        unsafe { call_cmd(725, &mut [got_a, MDataInf::zeroed()]).value.int64_val },
        42
    );
    assert!(
        (unsafe { call_cmd(726, &mut [got_a, MDataInf::zeroed()]).value.double_val } - 42.0).abs()
            < 1e-9
    );
    assert_eq!(
        unsafe { call_cmd(727, &mut [got_a, MDataInf::zeroed()]).value.bool_val },
        1
    );
    free_returned_json(&mut got_a);

    // Merge(716) overwrite=false vs overwrite=true
    let mut src_m = TestJsonBox::new();
    call_cmd(705, &mut [src_m.arg(), mk_text(&k_a), mk_i32(999)]);
    call_cmd(705, &mut [src_m.arg(), mk_text(&k_b), mk_i32(7)]);
    assert_eq!(
        unsafe { call_cmd(716, &mut [obj.arg(), src_m.arg(), mk_bool(false)]).value.bool_val },
        1
    );
    assert_eq!(
        unsafe {
            call_cmd(708, &mut [obj.arg(), mk_text(&k_a), MDataInf::zeroed()])
                .value
                .int_val
        },
        42
    );
    assert_eq!(
        unsafe {
            call_cmd(708, &mut [obj.arg(), mk_text(&k_b), MDataInf::zeroed()])
                .value
                .int_val
        },
        7
    );
    assert_eq!(
        unsafe { call_cmd(716, &mut [obj.arg(), src_m.arg(), mk_bool(true)]).value.bool_val },
        1
    );
    assert_eq!(
        unsafe {
            call_cmd(708, &mut [obj.arg(), mk_text(&k_a), MDataInf::zeroed()])
                .value
                .int_val
        },
        999
    );

    // Self-assignment j.Set("self", j) COW safety + Remove(714) + Clear(701)
    let self_arg = obj.arg();
    assert_eq!(
        unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_self), self_arg]).value.bool_val },
        1
    );
    assert_eq!(
        unsafe { call_cmd(714, &mut [obj.arg(), mk_text(&k_self)]).value.bool_val },
        1
    );

    // Binary payload with embedded NUL roundtrip (705 + 712)
    let raw_payload = b"\x00\x01\x02\xFFhello";
    let ebin_ptr = edk::host::clone_bin(raw_payload);
    let mut ebin_arg = MDataInf::zeroed();
    ebin_arg.dt_data_type = SDT_BIN;
    ebin_arg.value.bin_ptr = ebin_ptr;
    assert_eq!(
        unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_bin), ebin_arg]).value.bool_val },
        1
    );
    edk::host::free(ebin_ptr as *mut c_void);
    let r_got_bin = call_cmd(712, &mut [obj.arg(), mk_text(&k_bin)]);
    assert_eq!(
        unsafe { edk::marshal::bin_to_slice(r_got_bin.value.bin_ptr) },
        raw_payload
    );
    edk::host::free(unsafe { r_got_bin.value.bin_ptr as *mut c_void });

    // EPL 1D int array -> JSON Array + At(-1) + RemovePath(731)
    let int_ary = edk::host::clone_array(&[10i32, 20, 30]);
    let mut ary_arg = MDataInf::zeroed();
    ary_arg.dt_data_type = SDT_INT | DT_IS_ARY;
    ary_arg.value.ary_data = int_ary;
    assert_eq!(
        unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_nums), ary_arg]).value.bool_val },
        1
    );
    edk::host::free(int_ary);
    let mut sub_nums = call_cmd(706, &mut [obj.arg(), mk_text(&k_nums)]);
    let mut last_elem = call_cmd(720, &mut [sub_nums, mk_i32(-1)]);
    assert_eq!(
        unsafe { call_cmd(724, &mut [last_elem, MDataInf::zeroed()]).value.int_val },
        30
    );
    free_returned_json(&mut last_elem);
    free_returned_json(&mut sub_nums);
    let p_rm = CString::new("nums[2]").unwrap();
    assert_eq!(
        unsafe { call_cmd(731, &mut [obj.arg(), mk_text(&p_rm)]).value.bool_val },
        1
    );

    // Quoted dotted key path + 写文本行 (cmd 170) on memory file roundtrip
    let mut doc = TestJsonBox::new();
    let p_dot = CString::new("cfg['api.v1.url']").unwrap();
    let v_url = CString::new("https://example.com").unwrap();
    assert_eq!(
        unsafe { call_cmd(730, &mut [doc.arg(), mk_text(&p_dot), mk_text(&v_url)]).value.bool_val },
        1
    );
    let mf = crate::runtime::file_io::open_memory();
    assert!(mf > 0);
    assert_eq!(
        unsafe { call_cmd(170, &mut [mk_i32(mf), doc.arg()]).value.bool_val },
        1
    );
    assert!(crate::runtime::file_io::seek(mf, 1, 0));
    assert_eq!(
        crate::runtime::file_io::read_line(mf),
        r#"{"cfg":{"api.v1.url":"https://example.com"}}"#
    );
    crate::runtime::file_io::close(mf);

    // Clear(701) resets to Null
    call_cmd(701, &mut [doc.arg()]);
    assert_eq!(unsafe { call_cmd(702, &mut [doc.arg()]).value.int_val }, 0);

    // Direct cross-library C function-table call via NotifyLib(1035)
    unsafe {
        let vt = &*vt_host;
        let mut h = (vt.create_null)();
        (vt.set_empty_object)(&mut h);
        let mut hv = (vt.create_null)();
        (vt.set_i64)(&mut hv, 2026);
        assert_eq!(
            (vt.obj_set)(&mut h, b"year".as_ptr() as *const c_char, 4, hv),
            1
        );
        let mut out = String::new();
        assert_eq!(
            (vt.stringify)(
                h,
                0,
                Some(string_sink),
                &mut out as *mut String as *mut c_void
            ),
            1
        );
        assert_eq!(out, r#"{"year":2026}"#);
        (vt.release)(hv);
        (vt.release)(h);
    }

    edk::host::set_notify_sys(prev);
}
