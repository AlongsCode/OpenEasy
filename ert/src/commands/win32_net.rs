use crate::types::type_ids::{OWNER_CLIENT, OWNER_SERIAL_PORT, OWNER_SERVER};
use crate::runtime::value;
use edk::abi::*;
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::client::{ClientState, CLIENT_KIND_TAG};
#[cfg(windows)]
use crate::types::serial_port::{ser_w32, SerialPortState, SERIAL_PORT_KIND_TAG};
#[cfg(windows)]
use crate::types::server::{ServerState, SERVER_KIND_TAG};
#[cfg(windows)]
use crate::types::udp2::{extract_sys_arg_bytes, with_udp_state_by_arg};

edk::edk_raw_cmd! {
    const_name: FN_UDP_SEND, entry_name: fn_udp_send, name: "发送数据", eg: "send",
    explain: "发送数据到指定主机上的指定端口。成功返回真，失败返回假",
    category: -1, ret: SDT_BOOL, symbol: "krnln_fnUDPSend",
    args: [
        edk::edk_arg!("接收主机地址", SDT_TEXT, ArgState::OPTIONAL, "可以为主机名、IP地址等。如果省略本参数或者提供空文本，则在指定端口广播欲发送数据"),
        edk::edk_arg!("接收主机端口号", SDT_INT),
        edk::edk_arg!("欲发送数据", SDT_ALL, ArgState::NONE, "欲发送数据必须是系统基本数据类型"),
    ],
    body: |ret, args| {
    let mut ok = false;
        #[cfg(windows)]
        {
            if args.len() >= 4 {
                let host = value::arg_at(args, 1)
                    .filter(|s| s.dt_data_type != SDT_NULL)
                    .map(|s| value::read_text_lossy(&s));
                let port = value::arg_at(args, 2)
                    .map(|s| value::read_i32(&s).max(1))
                    .unwrap_or(1);
                if let Some(payload) = extract_sys_arg_bytes(&args[3]) {
                    ok = unsafe {
                        with_udp_state_by_arg(args, |st| {
                            st.send_datagram(host.as_deref(), port, &payload)
                        })
                    }
                    .unwrap_or(false);
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
        value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_UDP_RECV, entry_name: fn_udp_recv, name: "取回数据", eg: "recv",
    explain: "取回所接收到的数据。本命令必须在“数据到达”事件的处理子程序中使用",
    category: -1, ret: SDT_BIN, symbol: "krnln_fnUDPRecv",
    body: |ret, args| {
    #[cfg(windows)]
        {
            let data = unsafe { with_udp_state_by_arg(args, |st| st.recv_buf.clone()) }
                .unwrap_or_default();
            value::write_bytes(ret, &data);
        }
        #[cfg(not(windows))]
        {
            value::write_bytes(ret, &[]);
        }
    },
}

#[edk::edk_cmd(
    name = "连接", eg = "connect", owner_type = OWNER_CLIENT, symbol = "krnln_fnConnect", const_name = CLASS_CLIENT_FN_CONNECT,
    explain = "连接到指定主机上的指定端口，该主机上的该端口必须已经被某一服务器组件监听。成功返回真，失败返回假"
)]
pub fn class_client_fn_connect(
    unit: edk::UnitRef,
    #[arg(name = "服务器地址", explain = "可以为主机名、IP地址等")] arg1: &str,
    #[arg(name = "服务器端口号", explain = "该端口必须已经被服务器组件监听")] arg2: i32,
) -> bool {
    #[cfg(windows)]
    {
        let port = arg2.max(1);
        unsafe {
            ui_host::with_unit_state_by_id::<ClientState, bool>(
                unit.form_id,
                unit.unit_id,
                CLIENT_KIND_TAG,
                |st| st.connect_server(arg1, port),
            )
        }
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, arg1, arg2);
        false
    }
}

#[edk::edk_cmd(
    name = "断开连接", eg = "CloseConnect", owner_type = OWNER_CLIENT, symbol = "krnln_fnCloseConnect", const_name = CLASS_CLIENT_FN_CLOSE_CONNECT,
    explain = "断开与服务器的已有连接"
)]
pub fn class_client_fn_close_connect(unit: edk::UnitRef) {
    #[cfg(windows)]
    {
        let _ = unsafe {
            ui_host::with_unit_state_by_id::<ClientState, ()>(
                unit.form_id,
                unit.unit_id,
                CLIENT_KIND_TAG,
                |st| st.close_connect(),
            )
        };
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

edk::edk_raw_cmd! {
    const_name: CLASS_CLIENT_FN_CLIENT_SEND, entry_name: class_client_fn_client_send, name: "发送数据", eg: "send",
    explain: "在成功建立与服务器的连接后，发送数据到服务器端组件。成功返回真，失败返回假",
    owner_type: OWNER_CLIENT, ret: SDT_BOOL, symbol: "krnln_fnClientSend",
    args: [edk::edk_arg!("欲发送数据", SDT_ALL, ArgState::NONE, "欲发送数据必须是系统基本数据类型")],
    body: |ret, args| {
    let mut ok = false;
        #[cfg(windows)]
        {
            if args.len() >= 2 {
                if let Some(payload) = extract_sys_arg_bytes(&args[1]) {
                    ok = unsafe {
                        ui_host::with_unit_state_by_arg::<ClientState, bool>(
                            args,
                            0,
                            CLIENT_KIND_TAG,
                            |st| st.send_data(&payload, -1),
                        )
                    }
                    .unwrap_or(false);
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
        value::write_bool(ret, ok);
    },
}

#[edk::edk_cmd(
    name = "取回数据", eg = "recv", owner_type = OWNER_SERVER, symbol = "krnln_fnServerRecv", const_name = CLASS_SERVER_FN_SERVER_RECV,
    explain = "取回所接收到的数据。本命令必须在“数据到达”事件的处理子程序中使用"
)]
pub fn class_server_fn_server_recv(unit: edk::UnitRef) -> edk::Bytes {
    #[cfg(windows)]
    {
        let data = unsafe {
            ui_host::with_unit_state_by_id::<ServerState, Vec<u8>>(
                unit.form_id,
                unit.unit_id,
                SERVER_KIND_TAG,
                |st| st.recv_buf.clone(),
            )
        }
        .unwrap_or_default();
        edk::Bytes(data)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::Bytes::new()
    }
}

#[edk::edk_cmd(
    name = "启动", eg = "start", owner_type = OWNER_SERIAL_PORT, symbol = "krnln_fnSerialPortStart", const_name = CLASS_SERIAL_PORT_FN_SERIAL_PORT_START,
    explain = "启动或重新启动对指定端口的操作。在对端口进行操作之前必须首先启动，如在端口启动后又更改了端口属性必须重新启动。成功返回真，失败返回假"
)]
pub fn class_serial_port_fn_serial_port_start(unit: edk::UnitRef) -> bool {
    #[cfg(windows)]
    {
        unsafe {
            ui_host::with_unit_state_by_id::<SerialPortState, bool>(
                unit.form_id,
                unit.unit_id,
                SERIAL_PORT_KIND_TAG,
                |st| st.start_port(),
            )
        }
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        false
    }
}

#[edk::edk_cmd(
    name = "停止", eg = "stop", owner_type = OWNER_SERIAL_PORT, symbol = "krnln_fnSerialPortStop", const_name = CLASS_SERIAL_PORT_FN_SERIAL_PORT_STOP,
    explain = "关闭已经启动的指定端口"
)]
pub fn class_serial_port_fn_serial_port_stop(unit: edk::UnitRef) {
    #[cfg(windows)]
    {
        let _ = unsafe {
            ui_host::with_unit_state_by_id::<SerialPortState, ()>(
                unit.form_id,
                unit.unit_id,
                SERIAL_PORT_KIND_TAG,
                |st| st.close_port(),
            )
        };
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

edk::edk_raw_cmd! {
    const_name: CLASS_SERIAL_PORT_FN_SERIAL_PORT_SEND, entry_name: class_serial_port_fn_serial_port_send,
    name: "发送数据", eg: "send",
    explain: "从端口发送指定的数据。成功返回真，失败返回假",
    owner_type: OWNER_SERIAL_PORT, ret: SDT_BOOL, symbol: "krnln_fnSerialPortSend",
    args: [edk::edk_arg!("欲发送数据", SDT_ALL, ArgState::NONE, "欲发送数据必须是系统基本数据类型")],
    body: |ret, args| {
    let mut ok = false;
        #[cfg(windows)]
        {
            if args.len() >= 2 {
                if let Some(payload) = extract_sys_arg_bytes(&args[1]) {
                    ok = unsafe {
                        ui_host::with_unit_state_by_arg::<SerialPortState, bool>(
                            args,
                            0,
                            SERIAL_PORT_KIND_TAG,
                            |st| st.write_bytes(&payload),
                        )
                    }
                    .unwrap_or(false);
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
        value::write_bool(ret, ok);
    },
}

#[edk::edk_cmd(
    name = "取回客户", eg = "GetClient", owner_type = OWNER_SERVER, symbol = "krnln_fnGetClient", const_name = CLASS_SERVER_FN_GET_CLIENT,
    explain = "当接收到“客户进入”、“客户离开”或“数据到达”事件时，在该事件的处理子程序中可调用本方法取回对应的客户地址（IP地址 + 端口）"
)]
pub fn class_server_fn_get_client(unit: edk::UnitRef) -> String {
    #[cfg(windows)]
    {
        unsafe {
            ui_host::with_unit_state_by_id::<ServerState, String>(
                unit.form_id,
                unit.unit_id,
                SERVER_KIND_TAG,
                |st| st.cur_client.clone(),
            )
        }
        .unwrap_or_default()
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        String::new()
    }
}

edk::edk_raw_cmd! {
    const_name: CLASS_SERVER_FN_SERVER_SEND, entry_name: class_server_fn_server_send, name: "发送数据", eg: "send",
    explain: "向指定已经连接进来的客户发送数据。成功返回真，失败返回假",
    owner_type: OWNER_SERVER, ret: SDT_BOOL, symbol: "krnln_fnServerSend",
    args: [
        edk::edk_arg!("接收客户", SDT_TEXT, ArgState::NONE, "为调用“取回客户”方法所返回的客户地址文本"),
        edk::edk_arg!("欲发送数据", SDT_ALL, ArgState::NONE, "欲发送数据必须是系统基本数据类型"),
        edk::edk_arg!("最长等待时间", SDT_INT, ArgState::OPTIONAL, "指定等待发送成功的最长时间，单位为秒。如果省略本参数，默认为无限等待"),
    ],
    body: |ret, args| {
    let mut ok = false;
        #[cfg(windows)]
        {
            if args.len() >= 3 {
                let client_name = value::arg_at(args, 1)
                    .map(|s| value::read_text_lossy(&s))
                    .unwrap_or_default();
                let timeout = value::arg_at(args, 3)
                    .filter(|s| s.dt_data_type != SDT_NULL)
                    .map(|s| value::read_i32(&s))
                    .unwrap_or(-1);
                if let Some(payload) = extract_sys_arg_bytes(&args[2]) {
                    ok = unsafe {
                        ui_host::with_unit_state_by_arg::<ServerState, bool>(
                            args,
                            0,
                            SERVER_KIND_TAG,
                            |st| st.send_to_client(&client_name, &payload, timeout),
                        )
                    }
                    .unwrap_or(false);
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
        value::write_bool(ret, ok);
    },
}

#[edk::edk_cmd(
    name = "取回数据", eg = "recv", owner_type = OWNER_CLIENT, symbol = "krnln_fnClientRecv", const_name = CLASS_CLIENT_FN_CLIENT_RECV,
    explain = "取回所接收到的数据。本命令必须在“数据到达”事件的处理子程序中使用"
)]
pub fn class_client_fn_client_recv(unit: edk::UnitRef) -> edk::Bytes {
    #[cfg(windows)]
    {
        let data = unsafe {
            ui_host::with_unit_state_by_id::<ClientState, Vec<u8>>(
                unit.form_id,
                unit.unit_id,
                CLIENT_KIND_TAG,
                |st| st.recv_buf.clone(),
            )
        }
        .unwrap_or_default();
        edk::Bytes(data)
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::Bytes::new()
    }
}

#[edk::edk_cmd(
    name = "断开客户", eg = "CloseClient", owner_type = OWNER_SERVER, symbol = "krnln_fnServerCloseClient", const_name = CLASS_SERVER_FN_SERVER_CLOSE_CLIENT,
    explain = "断开与指定客户之间的连接"
)]
pub fn class_server_fn_server_close_client(
    unit: edk::UnitRef,
    #[arg(name = "欲断开客户", explain = "为调用“取回客户”方法所返回的客户地址文本")] arg1: &str,
) {
    #[cfg(windows)]
    {
        let _ = unsafe {
            ui_host::with_unit_state_by_id::<ServerState, ()>(
                unit.form_id,
                unit.unit_id,
                SERVER_KIND_TAG,
                |st| st.close_spec_client(arg1),
            )
        };
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, arg1);
    }
}

#[edk::edk_cmd(
    name = "信号操作", eg = "Signal", owner_type = OWNER_SERIAL_PORT, symbol = "krnln_fnSignal", const_name = CLASS_SERIAL_PORT_FN_SIGNAL,
    explain = "本命令可以设置或清除通讯端口上指定信号的状态。成功返回真，失败返回假"
)]
pub fn class_serial_port_fn_signal(
    unit: edk::UnitRef,
    #[arg(name = "操作类型", explain = "本参数可以为以下常量值之一： 1: #清除信号； 2: #发送或置位")] arg1: i32,
    #[arg(name = "欲操作信号类型", explain = "本参数可以为以下常量值之一： 1: #DTR信号； 2: #RTS信号； 3: #Break信号")] arg2: i32,
) -> bool {
    #[cfg(windows)]
    {
        if !(1..=2).contains(&arg1) {
            return false;
        }
        let func = match arg2 {
            1 => if arg1 == 1 { ser_w32::CLRDTR } else { ser_w32::SETDTR },
            2 => if arg1 == 1 { ser_w32::CLRRTS } else { ser_w32::SETRTS },
            3 => if arg1 == 1 { ser_w32::CLRBREAK } else { ser_w32::SETBREAK },
            _ => return false,
        };
        unsafe {
            ui_host::with_unit_state_by_id::<SerialPortState, bool>(
                unit.form_id,
                unit.unit_id,
                SERIAL_PORT_KIND_TAG,
                |st| {
                    if st.port_handle == ser_w32::INVALID_HANDLE_VALUE {
                        false
                    } else {
                        ser_w32::EscapeCommFunction(st.port_handle, func) != 0
                    }
                },
            )
        }
        .unwrap_or(false)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, arg1, arg2);
        false
    }
}
