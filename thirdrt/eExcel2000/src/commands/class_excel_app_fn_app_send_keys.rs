//! 命令 5「模拟按键」 (SendKeys)
//! 所属数据类型: 0「Excel程序」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "模拟按键",
    eg: "SendKeys",
    explain: "将击键发送给活动的Excel程序",
    owner_type: 0,
    symbol: "eexcel2000_fnApp_SendKeys",
    args: [
        edk::edk_arg!("键值", SDT_TEXT, ArgState::NONE, "要发送的键或者组合键，以文本方式表示。参数可指定任何单个键或与 ALT、 CTRL 或 SHIFT 的组合键（或者这些键的组合）。每个键可用一个或多个字符表示。例如，\"a\" 表示字符 a，或者 \"{ENTER}\" 表示 ENTER 键"),
        edk::edk_arg!("等待", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果为 \"真\" 则 Microsoft Excel 等待击键处理完后再将控制返回到宏；如果为 \"假\"，或者省略该参数，则宏继续执行而无须等待击键处理完毕"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if args.len() < 2 {
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let keys = crate::com::mdata_to_str(&args[1]);
        let wait = args
            .get(2)
            .map(|a| a.dt_data_type == SDT_BOOL && a.value.bool_val != 0)
            .unwrap_or(false);
        let _ = crate::runtime::with_app_mut(unit, |app| app.send_keys(&keys, wait));
    }
}
