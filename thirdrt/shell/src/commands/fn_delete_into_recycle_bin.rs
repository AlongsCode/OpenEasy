//! 命令 3「删除到回收站」 (DeleteIntoRecycleBin)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "删除到回收站",
    eg: "DeleteIntoRecycleBin",
    explain: "本命令可以将一个或一批文件删除到Windows系统回收站中，成功返回真，失败或被用户中止删除操作返回假",
    category: 2,
    state: CommandState::ALLOW_APPEND_NEW_ARG,
    ret: SDT_BOOL,
    symbol: "shell_fnDeleteIntoRecycleBin",
    args: [
        edk::edk_arg!("删除选项", SDT_INT, ArgState::OPTIONAL, "本参数提供删除操作选项，可以为以下常量值之一或之和： 1: #不询问删除;  2: #不提示错误;  4: #不显示进度。如果被省略，默认值为 0 "),
        edk::edk_arg!("欲删除文件", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE, "可以以数组方式同时提供多个文件或文件夹名，注意必须是全路径，支持通配符“*”和“?”"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let success = crate::file_operations::recycle(args);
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
