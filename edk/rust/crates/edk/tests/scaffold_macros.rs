//! End-to-end tests for all concise scaffold macros & enhanced `#[edk_cmd]`
//! from an external crate's perspective (matching generated `ert` usage).

#![allow(unexpected_cfgs)]

use core::ffi::{c_char, CStr};
use core::ptr;

use edk::abi::{
    notify_result, ArgState, CommandLevel, CommandState, ConstType, DataTypeState, ElementState,
    EventArgInfo2, EventArgState, EventInfo2, EventState, InterfaceId, Lang, LibConstInfo,
    LibDataTypeElement, LibDataTypeInfo, LibState, MDataInf, NotifyLib, OsFlag, PfnCreateUnit,
    PfnGetAllPropertyData, PfnGetPropertyData, PfnLangCnv, PfnNotifyPropertyChanged,
    PfnPropertyUpdateUi, PropertyKind, PropertyState, UnitProperty, UnitPropertyValue, SDT_ALL,
    SDT_BOOL, SDT_INT, SDT_NULL, SDT_TEXT,
};
use edk::{
    edk_arg, edk_cmd, edk_const, edk_const_bool, edk_const_null, edk_const_num, edk_const_text,
    edk_enum_item, edk_event2, edk_event_arg2, edk_host_public_props, edk_raw_cmd,
    edk_scaffold_library, edk_struct_field, edk_unit_prop, edk_unit_stubs, opt_cstr, CmdEntry,
    SyncTable, HOST_PUBLIC_PROPS,
};

unsafe fn cstr_opt(p: *const c_char) -> Option<&'static str> {
    if p.is_null() {
        None
    } else {
        Some(CStr::from_ptr(p).to_str().unwrap())
    }
}

// ============================================================================
// 1. Commands Module (Enhanced #[edk_cmd] + edk_raw_cmd! + text_defaults)
// ============================================================================

pub mod commands {
    use super::*;

    pub mod typed_stub {
        use super::*;

        #[edk_cmd(
            name = "增强命令",
            eg = "",
            explain = "",
            category = 2,
            state = CommandState::OS_LINUX,
            level = medium,
            reserved = 7,
            bitmap = (3, 1),
            symbol = "test_fnTypedStub",
            const_name = CMD
        )]
        pub fn implement(
            #[arg(name = "数值", explain = "", state = ArgState::RECEIVE_VAR_OR_OTHER, bitmap = (2, 1))]
            x: i32,
            #[arg(name = "可选", explain = "可省略参数")] y: Option<i32>,
        ) -> i32 {
            // Leave `x` and `y` completely untouched to prove 0 unused_variables warnings!
            Default::default()
        }
    }

    pub mod no_os_cmd {
        use super::*;

        #[edk_cmd(
            name = "隐藏无OS命令",
            eg = "HiddenNoOs",
            os = OsFlag::NONE,
            state = CommandState::HIDDEN,
            symbol = "test_fnHiddenNoOs",
            const_name = CMD
        )]
        pub fn implement() {}
    }

    pub mod default_os_hidden {
        use super::*;

        #[edk_cmd(
            name = "默认Win隐藏",
            state = CommandState::HIDDEN,
            level = CommandLevel::HIGH,
            symbol = "test_fnDefaultWinHidden",
            const_name = CMD
        )]
        pub fn implement(a: i32) -> i32 {
            a + 1
        }
    }

    pub mod raw_with_text_default {
        use super::*;

        edk_raw_cmd! {
            name: "原始带文本默认",
            eg: "",
            explain: "测试文本默认值回填",
            category: 1,
            state: CommandState::OS_ALL,
            ret: SDT_INT,
            reserved: 11,
            level: CommandLevel::MEDIUM,
            bitmap: (4, 2),
            symbol: "test_fnRawTextDefault",
            args: [
                edk_arg!("万能", SDT_ALL),
                edk_arg!("可选整", SDT_INT, ArgState::OPTIONAL, "整数说明"),
                edk_arg!("默认文本", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "", 0, (1, 1)),
            ],
            text_defaults: [
                (2, "默认UTF8🦀"),
            ],
            fn: implement,
        }

        fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
            if !ret.is_null() {
                unsafe {
                    (*ret).value.int_val = args.len() as i32;
                }
            }
        }
    }

    pub mod raw_inline_and_member {
        use super::*;

        edk_raw_cmd! {
            name: "内联零参",
            eg: "InlineZero",
            symbol: "test_fnInlineZero",
            const_name: CMD_ZERO,
            entry_name: entry_zero,
            body: |ret, args| {
                if !ret.is_null() {
                    unsafe {
                        (*ret).value.int_val = 99 + args.len() as i32;
                    }
                }
            },
        }

        edk_raw_cmd! {
            name: "成员方法",
            eg: "MemberOp",
            symbol: "test_fnMemberOp",
            owner_type: 0,
            const_name: CMD_MEMBER,
            entry_name: entry_member,
            args: [
                edk_arg!("参数甲", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "默认值42", 42),
            ],
            fn: member_impl,
        }

        #[allow(unused_variables)]
        fn member_impl(ret: *mut MDataInf, args: &[MDataInf]) {}
    }

    pub const COMMANDS: [CmdEntry; 6] = [
        typed_stub::CMD,
        no_os_cmd::CMD,
        default_os_hidden::CMD,
        raw_with_text_default::CMD,
        raw_inline_and_member::CMD_ZERO,
        raw_inline_and_member::CMD_MEMBER,
    ];

    pub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {
        raw_with_text_default::init_text_defaults(&mut table[3]);
    }
}

// ============================================================================
// 2. Constants Module (edk_const_*! with empty "" -> null() & custom layout)
// ============================================================================

pub mod constants {
    use super::*;

    pub static CONSTANTS: [LibConstInfo; 5] = [
        edk_const_num!("整数常量", "", 42, ""),
        edk_const_num!("布局二常量", "LAYOUT2", 3.5, "说明", 2),
        edk_const_bool!("布尔真", "BOOL_TRUE", true, ""),
        edk_const_text!("空文本常量", "", "", ""),
        edk_const_null!("空占位", "", "", 3),
    ];
}

// ============================================================================
// 3. Data Types Module (SyncTable TYPES, edk_host_public_props!, edk_unit_stubs!)
// ============================================================================

pub mod types {
    use super::*;

    pub mod test_button {
        use super::*;

        static PROPERTIES: [UnitProperty; 11] = edk_host_public_props![
            edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, ""),
            edk_unit_prop!(
                "对齐",
                "align",
                PropertyKind::PICK_INT,
                PropertyState::OS_WINDOWS,
                "对齐方式",
                "左\0中\0右\0"
            ),
            edk_unit_prop!("兼容属性", "LegacyProp", "旧4参写法", PropertyKind::BOOL),
        ];

        static STATIC_EV_ARGS: [EventArgInfo2; 1] = [edk_event_arg2!("位置", SDT_INT)];

        static EVENTS: [EventInfo2; 4] = [
            edk_event2!("被单击", ""),
            edk_event2!(
                "鼠标移动",
                "移动事件",
                EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
                [
                    edk_event_arg2!("横向", "X坐标", EventArgState::NONE, SDT_INT),
                    edk_event_arg2!("纵向", SDT_INT, EventArgState::BY_REF),
                ],
                SDT_BOOL
            ),
            edk_event2!(
                "滚动",
                "",
                EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
                &STATIC_EV_ARGS,
                SDT_NULL
            ),
            edk_event2!(
                "空参带返回",
                "无参",
                EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()),
                [],
                SDT_INT
            ),
        ];

        edk_unit_stubs!(test_lib, TestButton, get_interface);

        pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
            name: edk::cstr!("测试按钮"),
            eg_name: edk::cstr!("TestButton"),
            explain: opt_cstr!(""),
            cmd_count: 0,
            cmds_index: ptr::null(),
            state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::WINDOW_UNIT.raw()),
            unit_bmp_id: 101,
            event_count: EVENTS.len() as i32,
            event_begin: EVENTS.as_ptr(),
            property_count: PROPERTIES.len() as i32,
            property_begin: PROPERTIES.as_ptr(),
            get_interface: Some(get_interface),
            element_count: 0,
            element_begin: ptr::null(),
        };
    }

    pub mod test_struct {
        use super::*;

        static ARY_SPEC_2X3: [u8; 9] = [2, 2, 0, 0, 0, 3, 0, 0, 0];

        static ELEMENTS: SyncTable<[LibDataTypeElement; 3]> = SyncTable::new([
            edk_enum_item!("枚举项", "", 10, "", ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw())),
            edk_struct_field!("文本字段", "text_field", SDT_TEXT, "", ElementState::HAS_DEFAULT_VALUE, 0),
            edk_struct_field!("数组字段", "", SDT_INT, "二维数组", ElementState::NONE, 0, ARY_SPEC_2X3.as_ptr()),
        ]);

        pub fn init_text_defaults(info: &mut LibDataTypeInfo) {
            unsafe {
                let elems = &mut *ELEMENTS.get();
                elems[1].default_value = edk::cstr!("字段默认文本") as isize;
                info.element_begin = elems.as_ptr();
            }
        }

        pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
            name: edk::cstr!("测试结构"),
            eg_name: opt_cstr!(""),
            explain: opt_cstr!(""),
            cmd_count: 0,
            cmds_index: ptr::null(),
            state: DataTypeState::OS_WIN,
            unit_bmp_id: 0,
            event_count: 0,
            event_begin: ptr::null(),
            property_count: 0,
            property_begin: ptr::null(),
            get_interface: None,
            element_count: 3,
            element_begin: ptr::null(),
        };
    }

    pub static TYPES: SyncTable<[LibDataTypeInfo; 2]> =
        SyncTable::new([test_button::TYPE_INFO, test_struct::TYPE_INFO]);

    pub fn init_text_defaults() {
        unsafe {
            let table = &mut *TYPES.get();
            test_struct::init_text_defaults(&mut table[1]);
        }
    }
}

// ============================================================================
// 4. Scaffold Library Registration (`edk_scaffold_library!`)
// ============================================================================

edk_scaffold_library! {
    notify_name: "test_lib_ProcessNotifyLib",
    guid: "{11223344-5566-7788-99AA-BBCCDDEEFF00}",
    name: "宏集成测试库",
    version: (2, 3, 4),
    rq_sys_ver: (3, 0),
    rq_krnl_ver: (3, 1),
    language: Lang::UTF8,
    explain: "测试 edk_scaffold_library!",
    state: LibState(LibState::OS_WIN.raw() | LibState::OS_LINUX.raw()),
    author: "OpenEasyCore",
    zip_code: "100000",
    email: "",
    depend_libs: ["user32.lib", "gdi32.lib"],
    depend_files: "helper.dll\0",
    categories: (2, "0001系统\00002文本\0"),
    commands: commands::COMMANDS,
    init_commands: commands::init_text_defaults,
    constants: constants::CONSTANTS,
    data_types: types::TYPES,
    init_types: types::init_text_defaults,
}

// ============================================================================
// 5. Verification Tests
// ============================================================================

#[test]
fn opt_cstr_direct_and_nested_expr() {
    macro_rules! forward_expr {
        ($s:expr) => {
            opt_cstr!($s)
        };
    }
    assert!(opt_cstr!("").is_null());
    assert!(opt_cstr!(None).is_null());
    assert!(forward_expr!("").is_null());
    assert_eq!(unsafe { cstr_opt(opt_cstr!("hello")) }, Some("hello"));
    assert_eq!(unsafe { cstr_opt(forward_expr!("世界")) }, Some("世界"));
}

#[test]
fn scaffold_library_metadata_and_once_text_defaults() {
    #[cfg(not(feature = "static-lib"))]
    let info = unsafe { &*GetNewInf() };
    #[cfg(feature = "static-lib")]
    let info = unsafe { &*edk_lib_info() };
    assert_eq!(info.lib_format_ver, edk::abi::LIB_FORMAT_VER);
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (3, 0));
    assert_eq!((info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver), (3, 1));
    assert!(info.email.is_null());
    assert!(info.address.is_null());
    let cat0 = unsafe { CStr::from_ptr(info.category).to_str().unwrap() };
    let cat1 = unsafe { CStr::from_ptr(info.category.add(cat0.len() + 1)).to_str().unwrap() };
    assert_eq!((cat0, cat1), ("0001系统", "0002文本"));

    // ProcessNotifyLib 静态链接协议
    let notify = info.notify.unwrap();
    let nname = unsafe { notify(NotifyLib::GET_NOTIFY_LIB_FUNC_NAME, 0, 0) } as *const c_char;
    assert_eq!(unsafe { cstr_opt(nname) }, Some("test_lib_ProcessNotifyLib"));

    let deps = unsafe { notify(NotifyLib::GET_DEPENDENT_LIBS, 0, 0) } as *const c_char;
    let dep0 = unsafe { CStr::from_ptr(deps).to_str().unwrap() };
    let dep1 = unsafe { CStr::from_ptr(deps.add(dep0.len() + 1)).to_str().unwrap() };
    assert_eq!((dep0, dep1), ("user32.lib", "gdi32.lib"));

    #[cfg(not(feature = "static-lib"))]
    {
        let syms = unsafe { notify(NotifyLib::GET_CMD_FUNC_NAMES, 0, 0) } as *const *const c_char;
        assert_eq!(unsafe { cstr_opt(*syms.add(0)) }, Some("test_fnTypedStub"));
        assert_eq!(unsafe { cstr_opt(*syms.add(3)) }, Some("test_fnRawTextDefault"));
    }
    #[cfg(feature = "static-lib")]
    assert_eq!(
        unsafe { notify(NotifyLib::GET_CMD_FUNC_NAMES, 0, 0) },
        notify_result::ERR
    );
    assert_eq!(unsafe { notify(NotifyLib::IDE_READY, 0, 0) }, notify_result::ERR);

    // 命令元数据：空串转 NULL、OS 位保留规则、Once 回填文本默认值
    assert_eq!(info.cmd_count, 6);
    let cmds = unsafe { core::slice::from_raw_parts(info.begin_cmd_info, 6) };
    assert!(cmds[0].eg_name.is_null() && cmds[0].explain.is_null());
    assert_eq!(cmds[0].state, CommandState::OS_LINUX);
    let c0_args = unsafe { core::slice::from_raw_parts(cmds[0].begin_arg_info, 2) };
    assert!(c0_args[0].explain.is_null());
    assert_eq!(c0_args[0].state, ArgState::RECEIVE_VAR_OR_OTHER);
    assert_eq!(c0_args[1].state, ArgState::OPTIONAL);

    // os = NONE 时不强塞 OS_WIN；未指定 os 且 state 无 OS 位时默认补 OS_WIN
    assert_eq!(cmds[1].state, CommandState::HIDDEN);
    assert_eq!(cmds[2].state, CommandState(CommandState::OS_WIN.raw() | CommandState::HIDDEN.raw()));

    let c3_args = unsafe { core::slice::from_raw_parts(cmds[3].begin_arg_info, 3) };
    assert_eq!(unsafe { cstr_opt(c3_args[2].default_value as *const c_char) }, Some("默认UTF8🦀"));
    assert!(cmds[4].begin_arg_info.is_null());
    assert_eq!(cmds[5].category, -1);
    assert_eq!(commands::raw_inline_and_member::CMD_MEMBER.owner_type, Some(0));

    // 命令运行时调用
    let funcs = unsafe { core::slice::from_raw_parts(info.cmds_func, 6) };
    unsafe {
        let mut ret = MDataInf::zeroed();
        let mut arg = MDataInf::zeroed();
        arg.dt_data_type = SDT_INT;
        arg.value.int_val = 41;
        funcs[2](&mut ret, 1, &mut arg);
        assert_eq!({ ret.value.int_val }, 42);

        let mut ret_raw = MDataInf::zeroed();
        let mut raw_args = [MDataInf::zeroed(); 3];
        funcs[3](&mut ret_raw, 3, raw_args.as_mut_ptr());
        assert_eq!({ ret_raw.value.int_val }, 3);

        let mut ret_zero = MDataInf::zeroed();
        funcs[4](&mut ret_zero, 0, ptr::null_mut());
        assert_eq!({ ret_zero.value.int_val }, 99);
    }

    // 常量：空 eg/explain 转 NULL，但空文本常量的 text 保持非空 ""
    let consts = unsafe { core::slice::from_raw_parts(info.lib_const, 5) };
    assert!(consts[0].eg_name.is_null() && consts[0].explain.is_null());
    assert_eq!(consts[1].layout, 2);
    assert_eq!(consts[2].const_type, ConstType::BOOL);
    assert!(!consts[3].text.is_null());
    assert_eq!(unsafe { cstr_opt(consts[3].text) }, Some(""));
    assert_eq!(consts[4].const_type, ConstType::NULL);
    assert!(consts[4].text.is_null());
    let c_unified = edk_const!(num: "U", "", 9, "", 4);
    assert_eq!(c_unified.layout, 4);
    assert!(c_unified.eg_name.is_null());

    // 数据类型：宿主公共属性展开 + 事件 + edk_unit_stubs! + SyncTable 文本默认回填
    let dts = unsafe { core::slice::from_raw_parts(info.data_type, 2) };
    assert_eq!(dts[0].property_count, 11);
    let props = unsafe { core::slice::from_raw_parts(dts[0].property_begin, 11) };
    for i in 0..8 {
        assert_eq!(props[i].kind, HOST_PUBLIC_PROPS[i].kind);
    }
    assert!(props[8].explain.is_null() && props[8].pick_str.is_null());
    assert_eq!(unsafe { cstr_opt(props[9].pick_str) }, Some("左"));
    assert_eq!(props[10].kind, PropertyKind::BOOL);

    let evs = unsafe { core::slice::from_raw_parts(dts[0].event_begin, 4) };
    let ev1_args = unsafe { core::slice::from_raw_parts(evs[1].event_arg_info, 2) };
    assert_eq!(ev1_args[1].state, EventArgState::BY_REF);
    assert!(evs[3].event_arg_info.is_null() && evs[3].ret_data_type == SDT_INT);

    let get_itf = dts[0].get_interface.expect("get_interface present");
    unsafe {
        let create_fn: PfnCreateUnit = core::mem::transmute(get_itf(InterfaceId::CREATE_UNIT).unwrap());
        let upd_fn: PfnPropertyUpdateUi = core::mem::transmute(get_itf(InterfaceId::PROPERTY_UPDATE_UI).unwrap());
        let chg_fn: PfnNotifyPropertyChanged = core::mem::transmute(get_itf(InterfaceId::NOTIFY_PROPERTY_CHANGED).unwrap());
        let get_fn: PfnGetPropertyData = core::mem::transmute(get_itf(InterfaceId::GET_PROPERTY_DATA).unwrap());
        let all_fn: PfnGetAllPropertyData = core::mem::transmute(get_itf(InterfaceId::GET_ALL_PROPERTY_DATA).unwrap());
        let cnv_fn: PfnLangCnv = core::mem::transmute(get_itf(InterfaceId::LANG_CNV).unwrap());
        assert!(get_itf(InterfaceId::IS_NEED_THIS_KEY).is_none());

        assert_eq!(create_fn(ptr::null_mut(), 0, 0, ptr::null_mut(), 0, ptr::null_mut(), 0, 0, 0, 0, 0, 0, ptr::null_mut(), 0), 0);
        assert_eq!(upd_fn(0, 0), 1);
        let mut pv = UnitPropertyValue::zeroed();
        let mut tip: *mut c_char = ptr::null_mut();
        assert_eq!(chg_fn(0, 0, &mut pv, &mut tip), 0);
        assert_eq!(get_fn(0, 0, &mut pv), 0);
        assert!(all_fn(0).is_null());
        let mut sz = 0i32;
        assert!(cnv_fn(ptr::null_mut(), &mut sz, None, 0).is_null());
    }

    let elems = unsafe { core::slice::from_raw_parts(dts[1].element_begin, 3) };
    assert!(elems[0].state.contains(ElementState::HIDDEN));
    assert_eq!(unsafe { cstr_opt(elems[1].default_value as *const c_char) }, Some("字段默认文本"));
    assert_eq!(unsafe { *elems[2].ary_spec }, 2);

    static ONLY_HOST: [UnitProperty; 8] = edk_host_public_props![];
    assert_eq!(ONLY_HOST[7].kind, PropertyKind::CURSOR);
}
