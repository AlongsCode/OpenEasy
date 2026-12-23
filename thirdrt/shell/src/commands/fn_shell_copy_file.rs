//! 命令 4「进度复制文件」 (ShellCopyFile)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "进度复制文件",
    eg: "ShellCopyFile",
    explain: "本命令可以将一个或一批文件复制到另一个目录中，并同时显示一个复制进度对话框，成功返回真，失败或被用户中止复制操作返回假",
    category: 2,
    state: CommandState::ALLOW_APPEND_NEW_ARG,
    ret: SDT_BOOL,
    symbol: "shell_fnShellCopyFile",
    args: [
        edk::edk_arg!("目的目录", SDT_TEXT, ArgState::NONE, "本参数提供目的目录路径，如果该目录不存在，系统将自动询问是否创建"),
        edk::edk_arg!("源文件", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE, "可以以数组方式同时提供多个文件或文件夹名，注意必须是全路径，支持通配符“*”和“?”"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let success = crate::file_operations::transfer(args, false);
    if !ret.is_null() {
        unsafe {
            ret.write_unaligned(MDataInf {
                value: MDataValue {
                    bool_val: success as Bool,
                },
                dt_data_type: SDT_BOOL,
            })
        };
    }
}
