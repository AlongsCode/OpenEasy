//! 数据类型 53「定时器」 (Timer, `0x0001_0036`) — 跨平台非界面定时器类（RAII 自动析构停止）。
//! 1 个隐藏指针宽度成员（`usize` 定时器槽位句柄），零 Win32/UI 控件依赖，
//! 可在全局变量、程序集变量、局部变量或类成员中使用，不会出现在界面工具箱中。
//! 界面与后台线程安全调度：

use core::ptr;
use edk::abi::*;

use crate::runtime::value;

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "句柄",
    "handle",
    SDT_PTR,
    "内部跨平台定时器句柄",
    ElementState::HIDDEN,
    0
)];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(53);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("定时器"),
    eg_name: edk::cstr!("EasyTimer"),
    explain: edk::cstr!(
        "跨平台非界面定时器对象（核心库固定类型 0x00010036），可用于全局/程序集/局部/类成员作用域；支持周期与单次触发、动态调整周期与作用域退出 RAII 自动停止。在全平台界面程序中默认于 UI 线程安全触发，控制台/服务端或启用后台模式时于后台调度器触发。"
    ),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::OS_WIN.raw()
            | DataTypeState::OS_LINUX.raw()
            | DataTypeState::OS_UNIX.raw(),
    ),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};

pub(crate) const TIMER_CMD_OS: CommandState = CommandState(
    CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw() | CommandState::OS_UNIX.raw(),
);

#[inline]
pub(crate) unsafe fn extract_slot(arg: &MDataInf) -> *mut usize {
    let slot = value::copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    box_ptr as *mut usize
}

#[inline]
pub(crate) unsafe fn extract_handle(arg: &MDataInf) -> usize {
    let p = extract_slot(arg);
    if p.is_null() {
        0
    } else {
        *p
    }
}

#[inline]
pub(crate) unsafe fn arg_sub_addr(arg: &MDataInf) -> usize {
    let slot = value::copy_slot(arg);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    match base {
        SDT_SUB_PTR | SDT_PTR | SDT_INT_PTR => {
            if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            }
        }
        SDT_INT64 | SDT_UINT64 => {
            (if is_var && !slot.value.p_uint64.is_null() {
                *slot.value.p_uint64
            } else {
                slot.value.uint64_val
            }) as usize
        }
        SDT_INT | SDT_UINT32 => {
            (if is_var && !slot.value.p_uint.is_null() {
                *slot.value.p_uint
            } else {
                slot.value.uint_val
            }) as usize
        }
        _ => 0,
    }
}

#[inline]
pub(crate) unsafe fn arg_i64(arg: &MDataInf, def: i64) -> i64 {
    let slot = value::copy_slot(arg);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    match base {
        SDT_INT => (if is_var && !slot.value.p_int.is_null() { *slot.value.p_int } else { slot.value.int_val }) as i64,
        SDT_INT64 => if is_var && !slot.value.p_int64.is_null() { *slot.value.p_int64 } else { slot.value.int64_val },
        SDT_UINT32 => (if is_var && !slot.value.p_uint.is_null() { *slot.value.p_uint } else { slot.value.uint_val }) as i64,
        SDT_UINT64 => (if is_var && !slot.value.p_uint64.is_null() { *slot.value.p_uint64 } else { slot.value.uint64_val }) as i64,
        SDT_SHORT => (if is_var && !slot.value.p_short.is_null() { *slot.value.p_short } else { slot.value.short_val }) as i64,
        SDT_BYTE => (if is_var && !slot.value.p_byte.is_null() { *slot.value.p_byte } else { slot.value.byte_val }) as i64,
        SDT_INT_PTR => (if is_var && !slot.value.p_intptr.is_null() { *slot.value.p_intptr } else { slot.value.intptr_val }) as i64,
        SDT_PTR => (if is_var && !slot.value.p_uintptr.is_null() { *slot.value.p_uintptr } else { slot.value.uintptr_val }) as i64,
        _ => def,
    }
}

#[inline]
pub(crate) unsafe fn arg_bool(arg: &MDataInf, def: bool) -> bool {
    let slot = value::copy_slot(arg);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_BOOL {
        let v = if is_var && !slot.value.p_bool.is_null() {
            *slot.value.p_bool
        } else {
            slot.value.bool_val
        };
        v != 0
    } else if base == SDT_INT {
        let v = if is_var && !slot.value.p_int.is_null() {
            *slot.value.p_int
        } else {
            slot.value.int_val
        };
        v != 0
    } else {
        def
    }
}
