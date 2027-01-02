//! 数据类型 38「端口」 (SerialPort) — Pure-Win32 Overlapped COM Port (`type_id = 38 / 0x00010027`).

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod props;
#[cfg(windows)]
mod state;
#[cfg(all(test, windows))]
mod tests;
#[cfg(windows)]
mod unit;
#[cfg(windows)]
pub(crate) mod win32;

#[cfg(windows)]
pub(crate) use state::SerialPortState;
#[cfg(windows)]
pub(crate) use win32 as ser_w32;

/// Unique `kind_tag` for `[38] 端口` (`0x4B00_0000 | 38`).
#[cfg(windows)]
pub(crate) const SERIAL_PORT_KIND_TAG: u32 = 0x4B00_0026;

static PROPERTIES: [UnitProperty; 20] = edk::edk_host_public_props![
    edk::edk_unit_prop!("端口号", "port", PropertyKind::INT, PropertyState::OS_WINDOWS, "端口号从 1 开始"),
    edk::edk_unit_prop!("波特率", "band", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定通信端口所使用的波特率，比较常用的波特率有：110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200, 38400, 56000, 57600, 115200, 128000, 256000"),
    edk::edk_unit_prop!("数据位数", "databits", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("停止位数", "stopbits", PropertyKind::INT, PropertyState::OS_WINDOWS, "可以为以下值之一：1: 1位;  2: 1.5位;  3: 2位"),
    edk::edk_unit_prop!("奇偶校验", "parity", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定通信时对数据是否进行奇偶校验"),
    edk::edk_unit_prop!("事件字符", "EventChar", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "指定用作触发事件的字符。只使用文本的首字符，为空表示不支持事件字符"),
    edk::edk_unit_prop!("等待时间", "WaitTimeout", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定在进行端口读写操作时最长等待时间。单位毫秒"),
    edk::edk_unit_prop!("自动启动", "AutoStart", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "在对端口进行操作之前必须首先启动，本属性指定当组件被载入时是否自动启动"),
    edk::edk_unit_prop!("奇偶校验方案", "ParityScheme", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时所使用的具体奇偶校验位方案", "无\0奇校验\0偶校验\0标志校验\0空白校验\0"),
    edk::edk_unit_prop!("流控制方案", "FlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时所使用的流控制方案", "无\0CtsRts\0CtsDtr\0DsrRts\0DsrDtr\0XonXoff\0"),
    edk::edk_unit_prop!("Rts流控制", "RtsFlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时是否启用Rts流控制", "默认\0禁止\0启用\0"),
    edk::edk_unit_prop!("Dtr流控制", "DtrFlowCtrl", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "指定通信时是否启用Dtr流控制", "默认\0禁止\0启用\0"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("收到信号", "当通信端口的信号状态发生改变时，会产生本事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("信号类型", "指示具体检测到信号状态的类型，为以下值之一： 1：BREAK 信号； 2：CTS 上升沿信号； 3：DSR 上升沿信号； 4：ERR 信号； 5：RING 信号； 6：RLSD 上升沿信号； 7：事件字符到达； 8：CTS 下降沿信号； 9：DSR 下降沿信号； 10：RLSD 下降沿信号", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
    edk::edk_event2!("数据到达", "每当通信端口接收到一个数据字节，就会产生本事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("数据字节值", "指示所接收到的数据字节值", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = SerialPort,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(unit::create_unit))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data,
                    ))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(38);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("端口"),
    eg_name: edk::cstr!("SerialPort"),
    explain: edk::cstr!("端口组件提供对端口的直接读写操作"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(
        DataTypeState::WINDOW_UNIT.raw()
            | DataTypeState::FUNCTION_PROVIDER.raw()
            | DataTypeState::OS_WIN.raw(),
    ),
    unit_bmp_id: 1083,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 20,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
