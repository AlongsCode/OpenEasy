//! `demo_rs` — Complete dual-mode Rust Easy Language support library showcase.
//!
//! Builds BOTH:
//! - Dynamic support library: `demo_rs.fne` (exports ONLY undecorated `GetNewInf`)
//! - Static support library: `demo_rs_static.lib` (`--features static-lib`)

use core::ptr;

use edk::abi::{DataTypeState, Lang, LibDataTypeElement, LibDataTypeInfo, SDT_INT, SDT_TEXT};
use edk::{
    cstr, edk_cmd, edk_const_bool, edk_const_num, edk_const_text, edk_enum_item, edk_library,
    edk_struct_field, ArrayRef, ByRef, Bytes, Variadic,
};

pub mod rust_badge;
pub mod rust_edit;

// ============================================================================
// 1. Showcase Commands (8 Global Commands Covering Every EDK Feature)
// ============================================================================

/// [0] Basic integer arithmetic (`i32 + i32 -> i32`).
#[edk_cmd(
    name = "两数相加",
    eg = "add",
    category = 1,
    explain = "返回两个 32 位整数之和",
    symbol = "demo_rs_fnAdd"
)]
pub fn add(
    #[arg(name = "数值甲", explain = "第一个整数")] a: i32,
    #[arg(name = "数值乙", explain = "第二个整数")] b: i32,
) -> i32 {
    a.wrapping_add(b)
}

/// [1] UTF-8 + Emoji text with optional flag (`Option<bool>` -> `AS_DEFAULT_VALUE_IS_EMPTY`).
#[edk_cmd(
    name = "Rust问候",
    eg = "greet",
    category = 2,
    explain = "返回原生 UTF-8 + Emoji 的 Rust 问候文本",
    symbol = "demo_rs_fnGreet"
)]
pub fn greet(
    #[arg(name = "称呼", explain = "UTF-8 文本称呼")] name: &str,
    #[arg(name = "热情模式", explain = "可空；为真时追加感叹号与星光")] excited: Option<bool>,
) -> String {
    if excited.unwrap_or(false) {
        format!("你好，{name}！！🦀✨")
    } else {
        format!("你好，{name}！🦀")
    }
}

/// [2] Reference parameter write-back (`ByRef<'_, i32>` -> `AS_RECEIVE_VAR`).
#[edk_cmd(
    name = "交换整数",
    eg = "swap_i32",
    category = 3,
    explain = "通过参考参数就地交换两个整数变量的值",
    symbol = "demo_rs_fnSwapI32"
)]
pub fn swap_i32(
    #[arg(name = "变量甲", explain = "第一个整数变量（参考）")] a: ByRef<'_, i32>,
    #[arg(name = "变量乙", explain = "第二个整数变量（参考）")] b: ByRef<'_, i32>,
) {
    let va = a.get();
    let vb = b.get();
    a.set(vb);
    b.set(va);
}

/// [3] Binary slice in & `Bytes` out (`[1i32, len_i32, payload...]`).
#[edk_cmd(
    name = "字节集异或",
    eg = "xor_bytes",
    category = 2,
    explain = "对字节集中的每个字节与指定密钥执行按位异或并返回新字节集",
    symbol = "demo_rs_fnXorBytes"
)]
pub fn xor_bytes(
    #[arg(name = "源数据", explain = "待处理的字节集")] data: &[u8],
    #[arg(name = "密钥", explain = "单字节异或密钥")] key: u8,
) -> Bytes {
    Bytes(data.iter().map(|&b| b ^ key).collect())
}

/// [4] Variadic integer sum (`Variadic<'_, i32>` -> `CT_ALLOW_APPEND_NEW_ARG`).
#[edk_cmd(
    name = "变长求和",
    eg = "sum_variadic",
    category = 1,
    explain = "对任意个 32 位整数求和并返回 64 位长整数结果",
    symbol = "demo_rs_fnSumVariadic"
)]
pub fn sum_variadic(
    #[arg(name = "数值", explain = "待累加的整数，可任意追加参数")] nums: Variadic<'_, i32>,
) -> i64 {
    nums.iter().map(i64::from).sum()
}

/// [5] 1D E-array in & 1D E-array out (`ArrayRef<'_, i32>` + `Vec<i32>` -> `CT_RETURN_ARRAY`).
#[edk_cmd(
    name = "数组翻倍",
    eg = "double_array",
    category = 3,
    explain = "接收一个整数数组，返回每个元素乘以 2 后的新整数数组",
    symbol = "demo_rs_fnDoubleArray"
)]
pub fn double_array(
    #[arg(name = "源数组", explain = "待翻倍的整数数组")] arr: ArrayRef<'_, i32>,
) -> Vec<i32> {
    arr.iter().map(|x| x.wrapping_mul(2)).collect()
}

/// [6] Fallible command (`Result<i32, String>` -> reports `NRS_RUNTIME_ERR` cleanly on error).
#[edk_cmd(
    name = "安全除法",
    eg = "checked_div",
    category = 1,
    explain = "执行带零除检查的整数除法；除数为 0 时通过 NRS_RUNTIME_ERR 安全报错",
    symbol = "demo_rs_fnCheckedDiv"
)]
pub fn checked_div(
    #[arg(name = "被除数", explain = "分子整数")] a: i32,
    #[arg(name = "除数", explain = "分母整数，不能为 0")] b: i32,
) -> Result<i32, String> {
    if b == 0 {
        Err("除数不能为零".to_string())
    } else {
        Ok(a.wrapping_div(b))
    }
}

/// [7] Intentional Rust panic proving `catch_unwind` protects the C/IDE host process.
#[edk_cmd(
    name = "触发安全Panic",
    eg = "trigger_panic",
    category = 3,
    explain = "故意在 Rust 内部触发 panic，验证 edk-rs 自动 catch_unwind 并转为 NRS_RUNTIME_ERR 而不崩溃宿主",
    symbol = "demo_rs_fnTriggerPanic"
)]
pub fn trigger_panic() -> i32 {
    panic!("intentional Rust panic caught by edk-rs")
}

// ============================================================================
// 2. Custom Data Types: [0] Enum, [1] Struct, [2] Win32 UI Component
// ============================================================================

static RUST_LEVEL_ITEMS: [LibDataTypeElement; 3] = [
    edk_enum_item!("调试", "Debug", 1, "调试级别"),
    edk_enum_item!("信息", "Info", 2, "普通信息级别"),
    edk_enum_item!("警告", "Warn", 3, "警告级别"),
];

const RUST_LEVEL_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: cstr!("Rust级别"),
    eg_name: cstr!("RustLevel"),
    explain: cstr!("Rust 示例枚举数据类型"),
    cmd_count: 0,
    cmds_index: ptr::null(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::ENUM.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: RUST_LEVEL_ITEMS.len() as i32,
    element_begin: RUST_LEVEL_ITEMS.as_ptr(),
};

static RUST_POINT_FIELDS: [LibDataTypeElement; 3] = [
    edk_struct_field!("x", "x", SDT_INT, "横坐标 X"),
    edk_struct_field!("y", "y", SDT_INT, "纵坐标 Y"),
    edk_struct_field!("标签", "label", SDT_TEXT, "坐标点 UTF-8 标签"),
];

const RUST_POINT_TYPE: LibDataTypeInfo = LibDataTypeInfo {
    name: cstr!("Rust坐标"),
    eg_name: cstr!("RustPoint"),
    explain: cstr!("Rust 示例自定义结构体数据类型"),
    cmd_count: 0,
    cmds_index: ptr::null(),
    state: DataTypeState::OS_WIN,
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: RUST_POINT_FIELDS.len() as i32,
    element_begin: RUST_POINT_FIELDS.as_ptr(),
};

// ============================================================================
// 3. Support Library Registration & Export (`GetNewInf` + `demo_rs_ProcessNotifyLib`)
// ============================================================================

edk_library! {
    stem: demo_rs,
    name: "Rust EDK 示例支持库",
    guid: "{A7E2F901-8D4B-4E12-9C3A-2026EDKRUST1}",
    version: (1, 0, 1),
    language: Lang::UTF8,
    explain: "Rust 易语言支持库示例：UTF-8 原生、动态 .fne 与静态 _static.lib 同源编译、含 Win32 可视化组件 Rust徽章 与 Rust编辑框。",
    author: "OpenEasyCore",
    depend_libs: concat!(
        "user32.lib\0",
        "gdi32.lib\0",
        "comctl32.lib\0",
        "ws2_32.lib\0",
        "userenv.lib\0",
        "bcrypt.lib\0",
        "ntdll.lib\0",
        "synchronization.lib\0",
        "advapi32.lib\0",
        "\0"
    ).as_ptr() as *const core::ffi::c_char,
    categories: ["数学运算", "文本与字节", "数组与高级", "对象与组件"],
    commands: [
        add_edk_cmd,
        greet_edk_cmd,
        swap_i32_edk_cmd,
        xor_bytes_edk_cmd,
        sum_variadic_edk_cmd,
        double_array_edk_cmd,
        checked_div_edk_cmd,
        trigger_panic_edk_cmd,
        rust_edit::edit_append_edk_cmd,
        rust_edit::edit_clear_edk_cmd,
    ],
    constants: [
        edk_const_text!("RS_版本", "RS_VERSION", "1.0.0-rust", "Rust EDK 示例库版本号"),
        edk_const_num!("RS_圆周率", "RS_PI", 3.141_592_653_589_793, "双精度圆周率常量"),
        edk_const_bool!("RS_启用", "RS_ENABLED", true, "标识 Rust 支持库已启用"),
    ],
    data_types: [
        RUST_LEVEL_TYPE,
        RUST_POINT_TYPE,
        rust_badge::RUST_BADGE_TYPE,
        rust_edit::RUST_EDIT_TYPE,
    ],
}

// ============================================================================
// 4. Comprehensive Unit & ABI Integration Tests (x86 & x64)
// ============================================================================

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    #[cfg(windows)]
    use edk::abi::{
        InterfaceId, PfnCreateUnit, PfnGetAllPropertyData, PfnGetPropertyData, PfnLangCnv,
        PfnNotifyPropertyChanged, UnitPropertyValue,
    };
    use edk::abi::{
        ArgState, CommandState, MDataInf, NotifyLib, NotifySys, DT_IS_ARY, SDT_BOOL, SDT_INT,
        SDT_NULL, SDT_TEXT,
    };
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::Mutex;

    static HOST_LOCK: Mutex<()> = Mutex::new(());
    static HOST_ALLOCS: Mutex<Option<HashMap<usize, Layout>>> = Mutex::new(None);
    static LAST_ERR: Mutex<Option<String>> = Mutex::new(None);
    static EVENTS_FIRED: Mutex<Vec<(u32, u32, i32)>> = Mutex::new(Vec::new());

    unsafe extern "system" fn test_notify_sys(
        msg: NotifySys,
        p1: usize,
        _p2: usize,
    ) -> usize {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc_zeroed(layout);
                HOST_ALLOCS
                    .lock()
                    .unwrap()
                    .get_or_insert_with(HashMap::new)
                    .insert(ptr as usize, layout);
                ptr as usize
            }
            NotifySys::NRS_MFREE => {
                if let Some(layout) = HOST_ALLOCS
                    .lock()
                    .unwrap()
                    .get_or_insert_with(HashMap::new)
                    .remove(&p1)
                {
                    dealloc(p1 as *mut u8, layout);
                }
                0
            }
            NotifySys::NRS_RUNTIME_ERR => {
                if p1 != 0 {
                    let s = CStr::from_ptr(p1 as *const c_char)
                        .to_string_lossy()
                        .into_owned();
                    *LAST_ERR.lock().unwrap() = Some(s);
                }
                0
            }
            NotifySys::NRS_EVENT_NOTIFY => {
                if p1 != 0 {
                    let ev = &*(p1 as *const edk::abi::EventNotify);
                    EVENTS_FIRED
                        .lock()
                        .unwrap()
                        .push((ev.form_id, ev.unit_id, ev.event_index));
                }
                1
            }
            _ => 0,
        }
    }

    fn init_mock_host() {
        let info = unsafe { &*edk_lib_info() };
        let notify = info.notify.expect("notify fn present");
        unsafe {
            notify(
                NotifyLib::SYS_NOTIFY_FUNCTION,
                test_notify_sys as *const () as usize,
                0,
            );
        }
        *LAST_ERR.lock().unwrap() = None;
        EVENTS_FIRED.lock().unwrap().clear();
    }

    #[test]
    fn metadata_and_static_link_protocol() {
        let _lock = HOST_LOCK.lock().unwrap();
        init_mock_host();

        let info = unsafe { &*edk_lib_info() };
        let notify = info.notify.unwrap();
        #[cfg(not(feature = "static-lib"))]
        {
            let syms_ptr =
                unsafe { notify(NotifyLib::GET_CMD_FUNC_NAMES, 0, 0) } as *const *const c_char;
            assert_eq!(unsafe { CStr::from_ptr(*syms_ptr).to_str().unwrap() }, "demo_rs_fnAdd");
            assert_eq!(
                unsafe { CStr::from_ptr(*syms_ptr.add(9)).to_str().unwrap() },
                "demo_rs_fnEditClear"
            );
        }
        #[cfg(feature = "static-lib")]
        assert_eq!(
            unsafe { notify(NotifyLib::GET_CMD_FUNC_NAMES, 0, 0) },
            edk::abi::notify_result::ERR
        );

        let notify_name_ptr =
            unsafe { notify(NotifyLib::GET_NOTIFY_LIB_FUNC_NAME, 0, 0) } as *const c_char;
        assert_eq!(unsafe { CStr::from_ptr(notify_name_ptr).to_str().unwrap() }, "demo_rs_ProcessNotifyLib");

        // 自动推导的命令/参数标志与成员方法索引
        let cmds = unsafe { core::slice::from_raw_parts(info.begin_cmd_info, info.cmd_count as usize) };
        let greet_args = unsafe { core::slice::from_raw_parts(cmds[1].begin_arg_info, 2) };
        assert!(greet_args[1].state.contains(ArgState::DEFAULT_VALUE_EMPTY));
        let swap_args = unsafe { core::slice::from_raw_parts(cmds[2].begin_arg_info, 2) };
        assert!(swap_args[0].state.contains(ArgState::RECEIVE_VAR));
        assert!(cmds[4].state.contains(CommandState::ALLOW_APPEND_NEW_ARG));
        assert!(cmds[5].state.contains(CommandState::RETURN_ARRAY));
        let dbl_args = unsafe { core::slice::from_raw_parts(cmds[5].begin_arg_info, 1) };
        assert!(dbl_args[0].state.contains(ArgState::RECEIVE_ARRAY_DATA));
        assert_eq!((cmds[8].category, cmds[8].arg_count), (-1, 1));
        assert_eq!((cmds[9].category, cmds[9].arg_count), (-1, 0));

        let types = unsafe { core::slice::from_raw_parts(info.data_type, 4) };
        let edit_cmds = unsafe { core::slice::from_raw_parts(types[3].cmds_index, 2) };
        assert_eq!(edit_cmds, &[8, 9]);
    }

    #[test]
    fn invoke_all_eight_commands_via_abi() {
        let _lock = HOST_LOCK.lock().unwrap();
        init_mock_host();

        let info = unsafe { &*edk_lib_info() };
        let funcs = unsafe { core::slice::from_raw_parts(info.cmds_func, 8) };

        // [0] add(19, 23) == 42
        unsafe {
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = SDT_INT;
            args[0].value.int_val = 19;
            args[1].dt_data_type = SDT_INT;
            args[1].value.int_val = 23;
            funcs[0](&mut ret, 2, args.as_mut_ptr());
            let sum_val = ret.value.int_val;
            assert_eq!(sum_val, 42);
        }

        // [1] greet("世界", omitted) & greet("世界", true)
        unsafe {
            let name = std::ffi::CString::new("世界").unwrap();
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = SDT_TEXT;
            args[0].value.text_ptr = name.as_ptr() as *mut c_char;
            args[1].dt_data_type = SDT_NULL;
            funcs[1](&mut ret, 2, args.as_mut_ptr());
            let p = ret.value.text_ptr;
            assert_eq!(CStr::from_ptr(p).to_str().unwrap(), "你好，世界！🦀");
            edk::host::free(p as *mut c_void);

            args[1].dt_data_type = SDT_BOOL;
            args[1].value.bool_val = 1;
            funcs[1](&mut ret, 2, args.as_mut_ptr());
            let p2 = ret.value.text_ptr;
            assert_eq!(CStr::from_ptr(p2).to_str().unwrap(), "你好，世界！！🦀✨");
            edk::host::free(p2 as *mut c_void);
        }

        // [2] swap_i32(&mut a, &mut b)
        unsafe {
            let mut a = 11i32;
            let mut b = 99i32;
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = SDT_INT;
            args[0].value.p_int = &mut a;
            args[1].dt_data_type = SDT_INT;
            args[1].value.p_int = &mut b;
            funcs[2](&mut ret, 2, args.as_mut_ptr());
            assert_eq!((a, b), (99, 11));
        }

        // [3] xor_bytes([0x10, 0x20, 0x30], 0xFF)
        unsafe {
            let mut bin_in = Vec::new();
            bin_in.extend_from_slice(&1i32.to_ne_bytes());
            bin_in.extend_from_slice(&3i32.to_ne_bytes());
            bin_in.extend_from_slice(&[0x10u8, 0x20, 0x30]);
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = edk::abi::SDT_BIN;
            args[0].value.bin_ptr = bin_in.as_mut_ptr();
            args[1].dt_data_type = edk::abi::SDT_BYTE;
            args[1].value.byte_val = 0xFF;
            funcs[3](&mut ret, 2, args.as_mut_ptr());
            let out_ptr = ret.value.bin_ptr;
            assert_eq!(edk::marshal::bin_to_slice(out_ptr), &[0xEF, 0xDF, 0xCF]);
            edk::host::free(out_ptr as *mut c_void);
        }

        // [4] sum_variadic(10, 20, 30, 40) == 100
        unsafe {
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 4];
            for (i, v) in [10i32, 20, 30, 40].into_iter().enumerate() {
                args[i].dt_data_type = SDT_INT;
                args[i].value.int_val = v;
            }
            funcs[4](&mut ret, 4, args.as_mut_ptr());
            let total_val = ret.value.int64_val;
            assert_eq!(total_val, 100);
        }

        // [5] double_array([3, 7, -5]) == [6, 14, -10]
        unsafe {
            let mut ary_in: [i32; 5] = [1, 3, 3, 7, -5];
            let mut ret = MDataInf::zeroed();
            let mut arg = MDataInf::zeroed();
            arg.dt_data_type = SDT_INT | DT_IS_ARY;
            arg.value.ary_data = ary_in.as_mut_ptr() as *mut c_void;
            funcs[5](&mut ret, 1, &mut arg);
            let out_ary = ret.value.ary_data as *const i32;
            assert!(!out_ary.is_null());
            assert_eq!(*out_ary, 1);
            assert_eq!(*out_ary.add(1), 3);
            assert_eq!(*out_ary.add(2), 6);
            assert_eq!(*out_ary.add(3), 14);
            assert_eq!(*out_ary.add(4), -10);
            edk::host::free(out_ary as *mut c_void);
        }

        // [6] checked_div(20, 4) == 5, checked_div(20, 0) -> NRS_RUNTIME_ERR
        unsafe {
            let mut ret = MDataInf::zeroed();
            let mut args = [MDataInf::zeroed(); 2];
            args[0].dt_data_type = SDT_INT;
            args[0].value.int_val = 20;
            args[1].dt_data_type = SDT_INT;
            args[1].value.int_val = 4;
            funcs[6](&mut ret, 2, args.as_mut_ptr());
            let div_val = ret.value.int_val;
            assert_eq!(div_val, 5);
            assert!(LAST_ERR.lock().unwrap().is_none());

            args[1].value.int_val = 0;
            funcs[6](&mut ret, 2, args.as_mut_ptr());
            assert_eq!(LAST_ERR.lock().unwrap().as_deref(), Some("除数不能为零"));
        }

        // [7] trigger_panic() -> cleanly caught by catch_unwind, reports NRS_RUNTIME_ERR
        unsafe {
            *LAST_ERR.lock().unwrap() = None;
            let mut ret = MDataInf::zeroed();
            funcs[7](&mut ret, 0, ptr::null_mut());
            let err = LAST_ERR.lock().unwrap().clone().unwrap_or_default();
            assert!(err.contains("intentional Rust panic"));
        }
    }

    #[cfg(windows)]
    #[test]
    fn rust_badge_win32_lifecycle_and_props() {
        let _lock = HOST_LOCK.lock().unwrap();
        init_mock_host();

        let info = unsafe { &*edk_lib_info() };
        let types = unsafe { core::slice::from_raw_parts(info.data_type, 3) };
        let badge = &types[2];
        assert_eq!(badge.unit_bmp_id, 1001);
        assert_eq!(badge.property_count, 12);
        assert_eq!(badge.event_count, 1);

        let get_itf = badge.get_interface.expect("GetInterface present");
        let create_fn: PfnCreateUnit =
            unsafe { core::mem::transmute(get_itf(InterfaceId::CREATE_UNIT).unwrap()) };
        let get_prop: PfnGetPropertyData =
            unsafe { core::mem::transmute(get_itf(InterfaceId::GET_PROPERTY_DATA).unwrap()) };
        let set_prop: PfnNotifyPropertyChanged = unsafe {
            core::mem::transmute(get_itf(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap())
        };
        let get_all: PfnGetAllPropertyData =
            unsafe { core::mem::transmute(get_itf(InterfaceId::GET_ALL_PROPERTY_DATA).unwrap()) };
        let lang_cnv: PfnLangCnv =
            unsafe { core::mem::transmute(get_itf(InterfaceId::LANG_CNV).unwrap()) };

        unsafe {
            let static_cls = edk::ui::to_wide_nul("STATIC");
            let empty_w = edk::ui::to_wide_nul("");
            let parent = edk::ui::win32::CreateWindowExW(
                0,
                static_cls.as_ptr(),
                empty_w.as_ptr(),
                0x8000_0000, // WS_POPUP
                0,
                0,
                200,
                100,
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
                ptr::null_mut(),
            );
            assert!(!parent.is_null());

            let hunit = create_fn(
                ptr::null_mut(),
                0,
                0,
                parent,
                101,
                ptr::null_mut(),
                10,
                10,
                120,
                36,
                1,
                2,
                parent,
                1,
            );
            assert_ne!(hunit, 0);

            let hwnd = edk::ui::default_registry().find_hwnd(hunit);
            assert!(!hwnd.is_null());
            assert_ne!(edk::ui::win32::IsWindow(hwnd), 0);

            // Read default caption
            let mut val = UnitPropertyValue::zeroed();
            assert_eq!(get_prop(hunit, 0, &mut val), 1);
            assert_eq!(CStr::from_ptr(val.text).to_str().unwrap(), "Rust徽章 🦀");

            // Mutate caption & corner radius
            let new_cap = std::ffi::CString::new("Rust组件OK🚀").unwrap();
            let mut set_val = UnitPropertyValue::zeroed();
            set_val.text = new_cap.as_ptr() as *mut c_char;
            let mut tip: *mut c_char = ptr::null_mut();
            assert_eq!(set_prop(hunit, 0, &mut set_val, &mut tip), 0);

            let mut rad_val = UnitPropertyValue::zeroed();
            rad_val.int_val = 16;
            assert_eq!(set_prop(hunit, 3, &mut rad_val, &mut tip), 0);

            // Serialize via GetAllPropertyData -> roundtrip LangCnv -> reload
            let hg = get_all(hunit);
            assert!(!hg.is_null());
            let sz = edk::ui::win32::GlobalSize(hg);
            let locked = edk::ui::win32::GlobalLock(hg) as *const u8;
            let blob = core::slice::from_raw_parts(locked, sz).to_vec();
            edk::ui::win32::GlobalUnlock(hg);
            edk::ui::win32::GlobalFree(hg);

            let mut cnv_sz = blob.len() as i32;
            let mut blob_mut = blob.clone();
            let hg2 = lang_cnv(blob_mut.as_mut_ptr(), &mut cnv_sz, None, 0);
            assert!(!hg2.is_null());
            assert_eq!(cnv_sz as usize, blob.len());
            edk::ui::win32::GlobalFree(hg2);

            let parsed = rust_badge::RustBadgeProps::from_bytes(&blob);
            assert_eq!(parsed.caption, "Rust组件OK🚀");
            assert_eq!(parsed.corner_radius, 16);

            // Destroy parent (triggers WM_NCDESTROY on child and cleans up registry)
            edk::ui::win32::DestroyWindow(parent);
            assert!(edk::ui::default_registry().find_unit(hunit).is_null());
        }
    }

    #[cfg(windows)]
    #[test]
    fn rust_edit_win32_props_events_methods_and_reflection() {
        use edk::abi::{PfnIsNeedThisKey, UnitRef};
        use edk::ui::win32::*;

        let _lock = HOST_LOCK.lock().unwrap();
        init_mock_host();

        let info = unsafe { &*edk_lib_info() };
        let types = unsafe { core::slice::from_raw_parts(info.data_type, 4) };
        let funcs = unsafe { core::slice::from_raw_parts(info.cmds_func, 10) };
        let edit_type = &types[3];
        assert_eq!(edit_type.unit_bmp_id, 1002);
        assert_eq!(edit_type.property_count, 16);
        assert_eq!(edit_type.event_count, 2);
        assert_eq!(edit_type.cmd_count, 2);

        let get_itf = edit_type.get_interface.expect("GetInterface present");
        let create_fn: PfnCreateUnit =
            unsafe { core::mem::transmute(get_itf(InterfaceId::CREATE_UNIT).unwrap()) };
        let get_prop: PfnGetPropertyData =
            unsafe { core::mem::transmute(get_itf(InterfaceId::GET_PROPERTY_DATA).unwrap()) };
        let set_prop: PfnNotifyPropertyChanged = unsafe {
            core::mem::transmute(get_itf(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap())
        };
        let get_all: PfnGetAllPropertyData =
            unsafe { core::mem::transmute(get_itf(InterfaceId::GET_ALL_PROPERTY_DATA).unwrap()) };
        let is_need_key: PfnIsNeedThisKey =
            unsafe { core::mem::transmute(get_itf(InterfaceId::IS_NEED_THIS_KEY).unwrap()) };
        let lang_cnv: PfnLangCnv =
            unsafe { core::mem::transmute(get_itf(InterfaceId::LANG_CNV).unwrap()) };

        unsafe {
            // Plain Win32 STATIC parent -> exercises Fallback Path parent reflector!
            let static_cls = edk::ui::to_wide_nul("STATIC");
            let empty_w = edk::ui::to_wide_nul("");
            let parent = CreateWindowExW(
                0, static_cls.as_ptr(), empty_w.as_ptr(), 0x8000_0000,
                0, 0, 260, 120, ptr::null_mut(), ptr::null_mut(), ptr::null_mut(), ptr::null_mut(),
            );
            assert!(!parent.is_null());

            let form_id = 0x1001u32;
            let unit_id = 0x2002u32;
            let hunit = create_fn(
                ptr::null_mut(), 0, 0, parent, 202, ptr::null_mut(),
                8, 8, 220, 28, form_id, unit_id, ptr::null_mut(), 0, // runtime mode
            );
            assert_ne!(hunit, 0);
            assert_eq!(parent_reflector_refcount(parent), 1);

            let hwnd = edk::ui::default_registry().find_hwnd(hunit);
            assert!(!hwnd.is_null());
            assert_ne!(IsWindow(hwnd), 0);

            // Test custom props: 0 内容, 1 提示文本, 2 文本颜色, 3 背景颜色, 4 只读, 5 密码模式, 6 最大长度
            let mut tip: *mut c_char = ptr::null_mut();
            let txt = std::ffi::CString::new("初始Rust🦀").unwrap();
            let mut v = UnitPropertyValue::zeroed();
            v.text = txt.as_ptr() as *mut c_char;
            assert_eq!(set_prop(hunit, 0, &mut v, &mut tip), 0);

            let ph = std::ffi::CString::new("输入提示✨").unwrap();
            v.text = ph.as_ptr() as *mut c_char;
            assert_eq!(set_prop(hunit, 1, &mut v, &mut tip), 0);

            v.color = 0x0010_2030;
            assert_eq!(set_prop(hunit, 2, &mut v, &mut tip), 0);
            v.color = 0x00FA_F0E6;
            assert_eq!(set_prop(hunit, 3, &mut v, &mut tip), 0);

            // Password mode -> EM_GETPASSWORDCHAR == 0x25CF ('●')
            v.bool_val = 1;
            assert_eq!(set_prop(hunit, 5, &mut v, &mut tip), 0);
            assert_eq!(SendMessageW(hwnd, EM_GETPASSWORDCHAR, 0, 0), 0x25CF);
            v.bool_val = 0;
            assert_eq!(set_prop(hunit, 5, &mut v, &mut tip), 0);
            assert_eq!(SendMessageW(hwnd, EM_GETPASSWORDCHAR, 0, 0), 0);

            // Max length
            v.int_val = 128;
            assert_eq!(set_prop(hunit, 6, &mut v, &mut tip), 0);

            // Member method [8] 追加文本 (demo_rs_fnEditAppend) -> appends & fires Event[0] EN_CHANGE
            EVENTS_FIRED.lock().unwrap().clear();
            let app = std::ffi::CString::new("+追加🚀").unwrap();
            let mut ret = MDataInf::zeroed();
            let mut margs = [MDataInf::zeroed(); 2];
            margs[0].value.unit = UnitRef { form_id, unit_id };
            margs[1].dt_data_type = SDT_TEXT;
            margs[1].value.text_ptr = app.as_ptr() as *mut c_char;
            funcs[8](&mut ret, 2, margs.as_mut_ptr());

            let mut read_v = UnitPropertyValue::zeroed();
            assert_eq!(get_prop(hunit, 0, &mut read_v), 1);
            assert_eq!(CStr::from_ptr(read_v.text).to_str().unwrap(), "初始Rust🦀+追加🚀");
            assert!(EVENTS_FIRED.lock().unwrap().contains(&(form_id, unit_id, 0)));

            // Single-line VK_RETURN -> fires Event[1] 回车被按下
            EVENTS_FIRED.lock().unwrap().clear();
            let _ = SendMessageW(hwnd, WM_KEYDOWN, VK_RETURN, 0);
            assert!(EVENTS_FIRED.lock().unwrap().contains(&(form_id, unit_id, 1)));
            assert_eq!(is_need_key(hunit, VK_RETURN as u16), 0);

            // Toggle multiline -> requests recreate (returns 1) & IsNeedThisKey(VK_RETURN) == 1
            v.bool_val = 1;
            assert_eq!(set_prop(hunit, 7, &mut v, &mut tip), 1);
            assert_eq!(is_need_key(hunit, VK_RETURN as u16), 1);

            // Serialize & LangCnv round-trip
            let hg = get_all(hunit);
            assert!(!hg.is_null());
            let sz = GlobalSize(hg);
            let locked = GlobalLock(hg) as *const u8;
            let blob = core::slice::from_raw_parts(locked, sz).to_vec();
            GlobalUnlock(hg);
            GlobalFree(hg);

            let mut cnv_sz = blob.len() as i32;
            let mut blob_mut = blob.clone();
            let hg2 = lang_cnv(blob_mut.as_mut_ptr(), &mut cnv_sz, None, 0);
            assert!(!hg2.is_null());
            GlobalFree(hg2);

            let parsed = rust_edit::RustEditProps::from_bytes(&blob);
            assert_eq!(parsed.text, "初始Rust🦀+追加🚀");
            assert_eq!(parsed.placeholder, "输入提示✨");
            assert_eq!(parsed.text_color, 0x0010_2030);
            assert_eq!(parsed.bg_color, 0x00FA_F0E6);
            assert_eq!(parsed.max_length, 128);
            assert!(parsed.multiline);

            // Member method [9] 清空内容 (demo_rs_fnEditClear)
            funcs[9](&mut ret, 1, margs.as_mut_ptr());
            assert_eq!(get_prop(hunit, 0, &mut read_v), 1);
            assert_eq!(CStr::from_ptr(read_v.text).to_str().unwrap(), "");

            // Destroy cleans up registry & fallback parent reflector refcount -> 0
            DestroyWindow(parent);
            assert!(edk::ui::default_registry().find_unit(hunit).is_null());
            assert_eq!(parent_reflector_refcount(parent), 0);
        }
    }
}
