use core::ptr;
use core::ffi::c_char;
use core::mem::size_of;
use crate::runtime::{datetime, value};
use edk::abi::*;
use std::io::Write;
use super::OS_WL;

#[edk::edk_cmd(
    name = "结束", eg = "end", state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 15, symbol = "krnln_end", const_name = END,
    explain = "本命令结束当前易程序的运行"
)]
pub fn end() {
    if edk::host::get_notify_sys().is_some() {
            let _ = edk::host::notify(NotifySys::NRS_EXIT_PROGRAM, 0, 0);
        } else {
            std::process::exit(0);
        }
}

edk::edk_raw_cmd! {
    const_name: FN_GET_CMD_LINE, entry_name: fn_get_cmd_line, name: "取命令行", eg: "GetCmdLine",
    explain: "本命令可以取出在启动易程序时附加在其可执行文件名后面的所有以空格分隔的命令行文本段",
    category: 7, state: OS_WL, symbol: "krnln_fnGetCmdLine",
    args: [edk::edk_arg!("存放被取回命令行文本的数组变量", SDT_TEXT, ArgState::RECEIVE_VAR_ARRAY, "在命令执行完毕后，本变量数组内被顺序填入在启动易程序时附加在其可执行文件名后面的以空格分隔的命令行文本段。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为命令行文本段数")],
    body: |ret, args| {
    value::write_null(ret);
        let Some(target) = args.first() else {
            return;
        };
        unsafe {
            let old_ptr = value::read_var_array_ptr(target);
            if !old_ptr.is_null() {
                value::free_array_and_elements(old_ptr, SDT_TEXT);
                value::write_var_array_ptr(target, ptr::null_mut());
            }
            // 跳过程序名，非 UTF-8 参数按文本有损转换，避免 args() 在 Unix 上触发 panic。
            let items = std::env::args_os().skip(1);
            let count = items.len().min(i32::MAX as usize);
            let (ary_ptr, data_ptr) = value::alloc_array_raw(&[count as i32], size_of::<*mut c_char>());
            if ary_ptr.is_null() {
                return;
            }
            let dst = data_ptr as *mut *mut c_char;
            for (i, item) in items.take(count).enumerate() {
                ptr::write_unaligned(dst.add(i), edk::host::clone_text(&item.to_string_lossy()));
            }
            value::write_var_array_ptr(target, ary_ptr);
        }
    },
}

#[edk::edk_cmd(
    name = "取运行目录", eg = "GetRunPath", category = 7, state = OS_WL, symbol = "krnln_fnGetRunPath", const_name = FN_GET_RUN_PATH,
    explain = "取当前被执行的易程序文件所处的目录"
)]
pub fn fn_get_run_path() -> &'static str { crate::runtime::core_app::run_directory() }

#[edk::edk_cmd(
    name = "取执行文件名", eg = "GetRunFileName", category = 7, state = OS_WL, symbol = "krnln_fnGetRunFileName", const_name = FN_GET_RUN_FILE_NAME,
    explain = "取当前被执行的易程序文件的名称"
)]
pub fn fn_get_run_file_name() -> &'static str { crate::runtime::core_app::executable_name() }

mod fn_get_env_m {
    use super::*;
    #[edk::edk_cmd(
        name = "读环境变量",
        eg = "GetEnv",
        category = 7,
        explain = "返回文本，它关连于一个操作系统环境变量。成功时返回所取得的值，失败则返回空文本",
        state = OS_WL,
        symbol = "krnln_fnGetEnv",
        const_name = CMD
    )]
    pub fn implement(
        #[arg(name = "环境变量名称")] arg1: &str,
    ) -> String {
        if arg1.is_empty() || arg1.contains('\0') {
            return String::new();
        }
        #[cfg(windows)]
        {
            extern "system" {
                fn GetEnvironmentVariableW(
                    lp_name: *const u16,
                    lp_buffer: *mut u16,
                    n_size: u32,
                ) -> u32;
            }
            let wname = edk::ui::to_wide_nul(arg1);
            let needed = unsafe { GetEnvironmentVariableW(wname.as_ptr(), core::ptr::null_mut(), 0) };
            if needed == 0 {
                return String::new();
            }
            let mut buf = vec![0u16; needed as usize];
            let written = unsafe { GetEnvironmentVariableW(wname.as_ptr(), buf.as_mut_ptr(), needed) };
            if written == 0 || written >= needed {
                return String::new();
            }
            edk::ui::from_wide(&buf[..written as usize])
        }
        #[cfg(not(windows))]
        {
            std::env::var(arg1).unwrap_or_default()
        }
    }
}
pub use fn_get_env_m::CMD as FN_GET_ENV;
pub use fn_get_env_m::implement as fn_get_env;

mod fn_put_env_m {
    use super::*;
    #[edk::edk_cmd(
        name = "写环境变量",
        eg = "PutEnv",
        category = 7,
        explain = "修改或建立指定的操作系统环境变量。成功返回真，失败返回假",
        state = OS_WL,
        symbol = "krnln_fnPutEnv",
        const_name = CMD
    )]
    pub fn implement(
        #[arg(name = "环境变量名称")] arg1: &str,
        #[arg(name = "欲写入内容")] arg2: &str,
    ) -> bool {
        if arg1.is_empty() || arg1.contains('\0') || arg1.contains('=') || arg2.contains('\0') {
            return false;
        }
        #[cfg(windows)]
        {
            extern "system" {
                fn SetEnvironmentVariableW(lp_name: *const u16, lp_value: *const u16) -> i32;
            }
            let wname = edk::ui::to_wide_nul(arg1);
            if arg2.is_empty() {
                unsafe { SetEnvironmentVariableW(wname.as_ptr(), core::ptr::null()) != 0 }
            } else {
                let wval = edk::ui::to_wide_nul(arg2);
                unsafe { SetEnvironmentVariableW(wname.as_ptr(), wval.as_ptr()) != 0 }
            }
        }
        #[cfg(not(windows))]
        {
            if arg2.is_empty() {
                std::env::remove_var(arg1);
            } else {
                std::env::set_var(arg1, arg2);
            }
            true
        }
    }
}
pub use fn_put_env_m::CMD as FN_PUT_ENV;
pub use fn_put_env_m::implement as fn_put_env;

#[edk::edk_cmd(
    name = "取磁盘总空间", eg = "GetDiskTotalSpace", category = 13, state = OS_WL, symbol = "krnln_fnGetDiskTotalSpace", const_name = FN_GET_DISK_TOTAL_SPACE,
    explain = "返回以 1024 字节（KB）为单位的指定磁盘全部空间。如果失败，返回-1"
)]
pub fn fn_get_disk_total_space(
    #[arg(name = "磁盘驱动器字符", explain = "类似“A”、“B”、“C”等，只取用给定文本的第一个字符。如果本参数被省略，默认使用当前驱动器。Linux 请传挂载点或路径，省略时使用当前目录")] arg1: Option<&str>,
) -> i32 {
    crate::runtime::file_io::disk::disk_space_kb(arg1, false)
}

#[edk::edk_cmd(
    name = "取磁盘剩余空间", eg = "GetDiskFreeSpace", category = 13, state = OS_WL, symbol = "krnln_fnGetDiskFreeSpace", const_name = FN_GET_DISK_FREE_SPACE,
    explain = "返回以 1024 字节（KB）为单位的指定磁盘现行剩余空间。如果失败，返回-1"
)]
pub fn fn_get_disk_free_space(
    #[arg(name = "磁盘驱动器字符", explain = "类似“A”、“B”、“C”等，只取用给定文本的第一个字符。如果本参数被省略，默认使用当前驱动器。Linux 请传挂载点或路径，省略时使用当前目录")] arg1: Option<&str>,
) -> i32 {
    crate::runtime::file_io::disk::disk_space_kb(arg1, true)
}

#[edk::edk_cmd(
    name = "取磁盘卷标", eg = "GetDiskLabel", category = 13, state = OS_WL, symbol = "krnln_fnGetDiskLabel", const_name = FN_GET_DISK_LABEL,
    explain = "返回指定磁盘的卷标文本"
)]
pub fn fn_get_disk_label(
    #[arg(name = "磁盘驱动器字符", explain = "类似“A”、“B”、“C”等，只取用给定文本的第一个字符。如果本参数被省略，默认使用当前驱动器。Linux 请传挂载点或路径，省略时使用当前目录")] arg1: Option<&str>,
) -> String {
    crate::runtime::file_io::disk::get_disk_label(arg1)
}

#[edk::edk_cmd(
    name = "置磁盘卷标", eg = "SetDiskLabel", category = 13, state = OS_WL, symbol = "krnln_fnSetDiskLabel", const_name = FN_SET_DISK_LABEL,
    explain = "设置指定磁盘的卷标文本。Linux 使用挂载路径，需要文件系统支持和相应权限。成功返回真，失败返回假"
)]
pub fn fn_set_disk_label(
    #[arg(name = "磁盘驱动器字符", explain = "类似“A”、“B”、“C”等，只取用给定文本的第一个字符。如果本参数被省略，默认使用当前驱动器。Linux 请传挂载点或路径，省略时使用当前目录")] arg1: Option<&str>,
    #[arg(name = "欲置入的卷标文本")] arg2: &str,
) -> bool {
    crate::runtime::file_io::disk::set_disk_label(arg1, arg2)
}

#[edk::edk_cmd(
    name = "改变目录", eg = "ChDir", category = 13, state = OS_WL, symbol = "krnln_fnChDir", const_name = FN_CH_DIR,
    explain = "改变当前的目录，但不会改变缺省驱动器位置。成功返回真，失败返回假"
)]
pub fn fn_ch_dir(
    #[arg(name = "欲改变到的目录", explain = "参数值指明哪个目录将成为新的缺省目录，可能会包含驱动器。如果没有指定驱动器，则在当前的驱动器上改变缺省目录")] arg1: &str,
) -> bool {
    !arg1.is_empty() && std::env::set_current_dir(arg1).is_ok()
}

#[edk::edk_cmd(
    name = "取当前目录", eg = "CurDir", category = 13, state = OS_WL, symbol = "krnln_fnCurDir", const_name = FN_CUR_DIR,
    explain = "返回一个文本，用来代表当前的目录。如果失败，返回空文本"
)]
pub fn fn_cur_dir() -> String {
    std::env::current_dir()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_default()
}

#[edk::edk_cmd(
    name = "创建目录", eg = "MkDir", category = 13, state = OS_WL, symbol = "krnln_fnMkDir", const_name = FN_MK_DIR,
    explain = "创建一个新的目录。成功返回真，失败返回假"
)]
pub fn fn_mk_dir(
    #[arg(name = "欲创建的目录名称")] arg1: &str,
) -> bool {
    !arg1.is_empty() && std::fs::create_dir(arg1).is_ok()
}

#[edk::edk_cmd(
    name = "删除目录", eg = "RmDir", category = 13, state = OS_WL, symbol = "krnln_fnRmDir", const_name = FN_RM_DIR,
    explain = "删除一个存在的目录及其中的所有子目录和下属文件，请务必谨慎使用本命令。成功返回真，失败返回假"
)]
pub fn fn_rm_dir(
    #[arg(name = "欲删除的目录名称", explain = "该目录应实际存在，如果目录中存在文件或子目录，将被一并删除，因此使用本命令请千万慎重")] arg1: &str,
) -> bool {
    !arg1.is_empty() && std::path::Path::new(arg1).is_dir() && std::fs::remove_dir_all(arg1).is_ok()
}

#[edk::edk_cmd(
    name = "复制文件", eg = "FileCopy", category = 13, state = OS_WL, symbol = "krnln_fnFileCopy", const_name = FN_FILE_COPY,
    explain = "成功返回真，失败返回假"
)]
pub fn fn_file_copy(
    #[arg(name = "被复制的文件名")] arg1: &str,
    #[arg(name = "复制到的文件名")] arg2: &str,
) -> bool {
    crate::runtime::file_io::copy_file(arg1, arg2).is_ok()
}

#[edk::edk_cmd(
    name = "移动文件", eg = "FileMove", category = 13, state = OS_WL, symbol = "krnln_fnFileMove", const_name = FN_FILE_MOVE,
    explain = "将文件从一个位置移动到另外一个位置。成功返回真，失败返回假"
)]
pub fn fn_file_move(
    #[arg(name = "被移动的文件")] arg1: &str,
    #[arg(name = "移动到的位置")] arg2: &str,
) -> bool {
    if arg1.is_empty() || arg2.is_empty() {
        return false;
    }
    if std::fs::rename(arg1, arg2).is_ok() {
        return true;
    }
    std::fs::copy(arg1, arg2).is_ok() && std::fs::remove_file(arg1).is_ok()
}

#[edk::edk_cmd(
    name = "删除文件", eg = "kill", category = 13, state = OS_WL, symbol = "krnln_fnKill", const_name = FN_KILL,
    explain = "成功返回真，失败返回假"
)]
pub fn fn_kill(
    #[arg(name = "欲删除的文件名")] arg1: &str,
) -> bool {
    !arg1.is_empty() && !std::path::Path::new(arg1).is_dir() && std::fs::remove_file(arg1).is_ok()
}

#[edk::edk_cmd(
    name = "文件更名", eg = "name", category = 13, state = OS_WL, symbol = "krnln_fnName", const_name = FN_NAME,
    explain = "重新命名一个文件或目录。成功返回真，失败返回假"
)]
pub fn fn_name(
    #[arg(name = "欲更名的原文件或目录名")] arg1: &str,
    #[arg(name = "欲更改为的现文件或目录名")] arg2: &str,
) -> bool {
    !arg1.is_empty() && !arg2.is_empty() && std::fs::rename(arg1, arg2).is_ok()
}

#[edk::edk_cmd(
    name = "文件是否存在", eg = "IsFileExist", category = 13, state = OS_WL, symbol = "krnln_fnIsFileExist", const_name = FN_IS_FILE_EXIST,
    explain = "判断指定的磁盘文件是否真实存在。如存在返回真，否则返回假"
)]
pub fn fn_is_file_exist(
    #[arg(name = "欲测试的文件名称")] arg1: &str,
) -> bool {
    !arg1.is_empty() && std::path::Path::new(arg1).exists()
}

#[edk::edk_cmd(
    name = "寻找文件", eg = "dir", category = 13, state = OS_WL, reserved = 43, symbol = "krnln_dir", const_name = DIR,
    explain = "返回一个文本，用以表示所找到的文件名或目录名，它必须与所要求的名称格式或文件属性相匹配。支持使用多字符 (*) 和单字符 (?) 通配符来指定多重文件。在某子程序中第一次调用本命令时，必须指定“欲寻找文件”参数，否则将返回空文本 (“”)。在第一次调用以后如果想得到其它匹配的文件名，再一次调用本命令，且不要提供欲寻找文件名参数。如果已没有合乎条件的文件，本命令会返回一个空文本。一旦返回值为空文本，要再次调用本命令时，就必须指定“欲寻找文件”参数。不必访问完所有当前匹配的文件名，就可以使用一个新的“欲寻找文件”进行新的寻找"
)]
pub fn dir(
    #[arg(name = "欲寻找的文件或目录名称", explain = "可以使用多字符 (*) 和单字符 (?) 通配符来指定多重文件。在非首次寻找文件时，参数值必须为空或被省略")] arg1: Option<&str>,
    #[arg(name = "欲寻找文件的属性", explain = "参数值可以为以下常量值或其和： 1、#只读文件； 2、#隐藏文件； 4、#系统文件； 16、#子目录； 32、#存档文件 。通过将这些常量值加起来可以一次设置多个文件属性。如果省略本参数，默认为搜寻除子目录外的所有文件")] arg2: Option<i32>,
) -> String {
    crate::runtime::file_io::disk::dir_find(arg1, arg2)
}

#[edk::edk_cmd(
    name = "取文件时间", eg = "FileDateTime", category = 13, state = OS_WL, symbol = "krnln_fnFileDateTime", const_name = FN_FILE_DATE_TIME,
    explain = "返回指定文件被创建或最后修改后的日期和时间。如果该文件不存在，将返回100年1月1日"
)]
pub fn fn_file_date_time(
    #[arg(name = "文件名")] arg1: &str,
) -> edk::DateTime {
    edk::DateTime(crate::runtime::file_io::disk::file_datetime(arg1))
}

#[edk::edk_cmd(
    name = "取文件尺寸", eg = "FileLen", category = 13, state = OS_WL, symbol = "krnln_fnFileLen", const_name = FN_FILE_LEN,
    explain = "返回一个文件的长度，单位是字节。如果该文件不存在，将返回 -1"
)]
pub fn fn_file_len(
    #[arg(name = "文件名")] arg1: &str,
) -> i32 {
    if arg1.is_empty() {
        return -1;
    }
    std::fs::metadata(arg1)
        .ok()
        .filter(|m| m.is_file())
        .map(|m| m.len() as i32)
        .unwrap_or(-1)
}

#[edk::edk_cmd(
    name = "取文件属性", eg = "GetAttr", category = 13, state = OS_WL, symbol = "krnln_fnGetAttr", const_name = FN_GET_ATTR,
    explain = "返回一个文件或目录的属性。此属性值由以下常量或其和构成： 1、#只读文件； 2、#隐藏文件；  4、#系统文件； 16、#子目录；32、#存档文件 。要判断是否设置了某个属性，在返回值与想要得知的属性值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示设置了这个属性值。如果取文件属性失败，将返回 -1"
)]
pub fn fn_get_attr(
    #[arg(name = "文件名")] arg1: &str,
) -> i32 {
    crate::runtime::file_io::disk::get_file_attr(arg1)
}

#[edk::edk_cmd(
    name = "置文件属性", eg = "SetAttr", category = 13, state = OS_WL, symbol = "krnln_fnSetAttr", const_name = FN_SET_ATTR,
    explain = "为一个文件设置属性信息。Linux 仅支持修改只读位，清除只读时恢复所有者写权限。成功返回真，失败返回假"
)]
pub fn fn_set_attr(
    #[arg(name = "欲设置其属性的文件名称")] arg1: &str,
    #[arg(name = "欲设置为的属性值", explain = "参数值可以为以下常量值或其和： 1、#只读文件； 2、#隐藏文件； 4、#系统文件； 32、#存档文件 。通过将这些常量值加起来可以一次设置多个文件属性")] arg2: i32,
) -> bool {
    crate::runtime::file_io::disk::set_file_attr(arg1, arg2)
}

#[edk::edk_cmd(
    name = "取临时文件名", eg = "GetTempFileName", category = 13, state = OS_WL, symbol = "krnln_fnGetTempFileName", const_name = FN_GET_TEMP_FILE_NAME,
    explain = "返回一个在指定目录中确定不存在的 .TMP 全路径文件名称"
)]
pub fn fn_get_temp_file_name(
    #[arg(name = "目录名", explain = "如果省略本参数，默认将使用系统的标准临时目录")] arg1: Option<&str>,
) -> String {
    crate::runtime::file_io::disk::get_temp_file_name(arg1)
}

#[edk::edk_cmd(
    name = "读入文件", eg = "ReadFile", category = 13, state = OS_WL, symbol = "krnln_fnReadFile", const_name = FN_READ_FILE,
    explain = "返回一个字节集，其中包含指定文件的所有数据"
)]
pub fn fn_read_file(
    #[arg(name = "文件名")] arg1: &str,
) -> edk::Bytes {
    if arg1.is_empty() {
        return edk::Bytes::new();
    }
    use std::io::Read;
    let mut bytes = Vec::new();
    if crate::runtime::file_io::open_input(arg1)
        .and_then(|mut f| f.read_to_end(&mut bytes)).is_err() {
        return edk::Bytes::new();
    }
    edk::Bytes(bytes)
}

#[edk::edk_cmd(
    name = "写到文件", eg = "WriteFile", category = 13, state = OS_WL, symbol = "krnln_fnWriteFile", const_name = FN_WRITE_FILE,
    explain = "本命令用作将一个或数个字节集顺序写到指定文件中，文件原有内容被覆盖。成功返回真，失败返回假"
)]
pub fn fn_write_file(
    #[arg(name = "文件名")] arg1: &str,
    #[arg(name = "欲写入文件的数据")] arg2: edk::Variadic<'_, edk::Bytes>,
) -> bool {
    use std::io::Write;
    if arg1.is_empty() {
        return false;
    }
    let Ok(mut f) = crate::runtime::file_io::open_output(arg1) else {
        return false;
    };
    for chunk in arg2.iter() {
        if !chunk.is_empty() && f.write_all(&chunk).is_err() {
            return false;
        }
    }
    f.flush().is_ok()
}

#[edk::edk_cmd(
    name = "打开文件", eg = "open", category = 14, state = OS_WL, symbol = "krnln_fnOpen", const_name = FN_OPEN,
    explain = "打开一个普通文件，以对文件进行输入或输出。成功返回被打开文件的文件号，失败返回 0"
)]
pub fn fn_open(
    #[arg(name = "欲打开的文件名称")] arg1: &str,
    #[arg(name = "打开方式", explain = "参数值说明对文件的操作方式，如果省略本参数，默认为“#读写”。方式值可以为以下常量之一：\r\n  1、#读入：从指定文件读入数据，如果该文件不存在则失败；\r\n  2、#写出：写出数据到指定文件，如果该文件不存在则失败；\r\n  3、#读写：从文件中读入数据或者写出数据到文件，如果该文件不存在则失败；\r\n  4、#重写：写出数据到指定文件。如果该文件不存在则先创建一个新文件，如果已经存在就先清除其中的所有数据；\r\n  5、#改写：写出数据到指定文件。如果该文件不存在则创建一个新文件，如果已经存在就直接打开；\r\n  6、#改读：从文件中读入数据或者写出数据到文件。如果该文件不存在则创建一个新文件，如果已经存在就直接打开")] arg2: Option<i32>,
    #[arg(name = "共享方式", explain = "参数值指定限制其它进程操作此文件的方式。如果省略本参数，默认为“#无限制”。方式值可以为以下常量之一：\r\n  1、#无限制：允许其它进程任意读写此文件；\r\n  2、#禁止读：禁止其它进程读此文件；\r\n  3、#禁止写：禁止其它进程写此文件；\r\n  4、#禁止读写：禁止其它进程读写此文件")] arg3: Option<i32>,
) -> i32 {
    crate::runtime::file_io::open_disk(arg1, arg2.unwrap_or(3), arg3.unwrap_or(1))
}

#[edk::edk_cmd(
    name = "打开内存文件", eg = "OpenMemFile", category = 14, state = OS_WL, symbol = "krnln_fnOpenMemFile", const_name = FN_OPEN_MEM_FILE,
    explain = "建立一个内存文件，以计算机内存为存储介质对数据进行文件式的快速输入或输出。成功返回被打开文件的文件号，失败返回 0"
)]
pub fn fn_open_mem_file() -> i32 { crate::runtime::file_io::open_memory() }

#[edk::edk_cmd(
    name = "关闭文件", eg = "close", category = 14, state = OS_WL, symbol = "krnln_fnClose", const_name = FN_CLOSE,
    explain = "关闭被打开的各种类型文件"
)]
pub fn fn_close(
    #[arg(name = "欲关闭的文件号", explain = "参数值指明欲关闭的文件号，该文件号由“打开文件”命令所返回")] arg1: i32,
) {
    crate::runtime::file_io::close(arg1);
}

#[edk::edk_cmd(
    name = "关闭所有文件", eg = "reset", category = 14, state = OS_WL, symbol = "krnln_fnReset", const_name = FN_RESET,
    explain = "关闭所有现行被打开的文件"
)]
pub fn fn_reset() { crate::runtime::file_io::close_all_files(); }

#[edk::edk_cmd(
    name = "锁住文件", eg = "lock", category = 14, state = OS_WL, symbol = "krnln_fnLock", const_name = FN_LOCK,
    explain = "在有若干个进程访问同一个文件的环境中，使用本命令拒绝其它用户对被打开文件中的某个区域进行读写访问。成功返回真，失败返回假"
)]
pub fn fn_lock(
    #[arg(name = "欲加锁或解锁的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲加锁或解锁的位置", explain = "位置值从 0 开始")] arg2: i32,
    #[arg(name = "欲加锁或解锁的长度")] arg3: i32,
    #[arg(name = "加锁重试时间", explain = "本参数指定加锁失败后反复进行重试的毫秒数。如果被省略，默认为 0 ，即一旦失败立即返回。如果参数值提供为 -1 ，则反复进行重试，直到加锁成功为止")] arg4: Option<i32>,
) -> bool {
    crate::runtime::file_io::lock_file(arg1, arg2, arg3, arg4.unwrap_or(0))
}

#[edk::edk_cmd(
    name = "解锁文件", eg = "Unlock", category = 14, state = OS_WL, symbol = "krnln_fnUnlock", const_name = FN_UNLOCK,
    explain = "解除由“锁住文件”命令对文件所进行的锁定。成功返回真，失败返回假。注意：本命令调用时所提供的参数值必须与调用“锁住文件”命令时所提供的参数值完全一致"
)]
pub fn fn_unlock(
    #[arg(name = "欲加锁或解锁的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲加锁或解锁的位置", explain = "位置值从 0 开始")] arg2: i32,
    #[arg(name = "欲加锁或解锁的长度")] arg3: i32,
) -> bool {
    crate::runtime::file_io::unlock_file(arg1, arg2, arg3)
}

#[edk::edk_cmd(
    name = "移动读写位置", eg = "FSeek", category = 14, state = OS_WL, symbol = "krnln_fnFSeek", const_name = FN_F_SEEK,
    explain = "在被打开的文件中，设置下一个读或写操作的位置。成功返回真，失败返回假"
)]
pub fn fn_f_seek(
    #[arg(name = "欲进行操作的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "起始移动位置", explain = "参数值指定从文件中开始移动的位置。可以为以下常量之一：1、#文件首； 2、#文件尾； 3、#现行位置。如果本参数被省略，默认值为“#文件首”")] arg2: Option<i32>,
    #[arg(name = "移动距离", explain = "参数值指定相对于起始移动位置的移动长度")] arg3: i32,
) -> bool {
    crate::runtime::file_io::seek(arg1, arg2.unwrap_or(1), arg3 as i64)
}

#[edk::edk_cmd(
    name = "移到文件首", eg = "SeekToBegin", category = 14, state = OS_WL, symbol = "krnln_fnSeekToBegin", const_name = FN_SEEK_TO_BEGIN,
    explain = "在被打开的文件中，设置下一个读或写操作的位置到文件首。成功返回真，失败返回假"
)]
pub fn fn_seek_to_begin(
    #[arg(name = "欲进行操作的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
) -> bool {
    crate::runtime::file_io::seek(arg1, 1, 0)
}

#[edk::edk_cmd(
    name = "移到文件尾", eg = "SeekToEnd", category = 14, state = OS_WL, symbol = "krnln_fnSeekToEnd", const_name = FN_SEEK_TO_END,
    explain = "在被打开的文件中，设置下一个读或写操作的位置到文件尾。成功返回真，失败返回假"
)]
pub fn fn_seek_to_end(
    #[arg(name = "欲进行操作的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
) -> bool {
    crate::runtime::file_io::seek(arg1, 2, 0)
}

#[edk::edk_cmd(
    name = "读入字节集", eg = "ReadBin", category = 14, state = OS_WL, symbol = "krnln_fnReadBin", const_name = FN_READ_BIN,
    explain = "本命令用作从文件中当前读写位置读取并返回一段字节集数据，实际读入长度（即返回的字节集的尺寸）可能会小于欲读入长度。如果读入失败，将返回一个空字节集并且自动将当前文件读写位置移到文件尾部"
)]
pub fn fn_read_bin(
    #[arg(name = "欲读入数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲读入数据的长度")] arg2: i32,
) -> edk::Bytes {
    edk::Bytes(crate::runtime::file_io::read_bin(arg1, arg2))
}

#[edk::edk_cmd(
    name = "写出字节集", eg = "WriteBin", category = 14, state = OS_WL, symbol = "krnln_fnWriteBin", const_name = FN_WRITE_BIN,
    explain = "本命令用作写出一段或数段字节集数据到文件中当前读写位置处。成功返回真，失败返回假"
)]
pub fn fn_write_bin(
    #[arg(name = "欲写出数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲写出的字节集数据")] arg2: edk::Variadic<'_, edk::Bytes>,
) -> bool {
    let bufs: Vec<edk::Bytes> = arg2.iter().collect();
    crate::runtime::file_io::write_bin(arg1, bufs.iter().map(|b| b.as_ref()))
}

#[edk::edk_cmd(
    name = "读入文本", eg = "ReadText", category = 14, state = OS_WL, symbol = "krnln_fnReadText", const_name = FN_READ_TEXT,
    explain = "本命令用作从文件中当前读写位置读取并返回一段文本数据，实际读入长度（即返回文本的尺寸）可能会小于欲读入长度。如果该数据中存在字节 0 或 26（文本结束标志），将仅返回该字节之前的数据。如果读入失败，将返回一个空文本并且自动将当前文件读写位置移到文件尾部"
)]
pub fn fn_read_text(
    #[arg(name = "欲读入文本数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲读入文本数据的长度", explain = "如果本参数被省略，默认读入文件中的所有文本数据")] arg2: Option<i32>,
) -> String {
    crate::runtime::file_io::read_text(arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_TEXT, entry_name: fn_write_text, name: "写出文本", eg: "WriteText",
    explain: "本命令用作写出一段或数段文本数据到文件中当前读写位置处。成功返回真，失败返回假",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnWriteText",
    args: [
        edk::edk_arg!("欲写出文本的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("欲写出的文本", SDT_ALL, ArgState::NONE, "参数值如果不为文本类型数据，将自动进行转换，如果无法转换（即数据类型为字节集、子程序指针、库或用户自定义数据类型），则不写出此数据"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::write_text_args(args, false, false)); },
}

#[edk::edk_cmd(
    name = "读入一行", eg = "ReadLine", category = 14, state = OS_WL, symbol = "krnln_fnReadLine", const_name = FN_READ_LINE,
    explain = "本命令用作从文件中当前读写位置读取并返回一行文本数据，行末的回车及换行符将被抛弃。如果读入失败，将返回一个空文本并且自动将当前文件读写位置移到文件尾部"
)]
pub fn fn_read_line(
    #[arg(name = "欲读入文本数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
) -> String {
    crate::runtime::file_io::read_line(arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_LINE, entry_name: fn_write_line, name: "写文本行", eg: "WriteLine",
    explain: "本命令用作写出一行或多行文本数据到文件中当前读写位置处，每行的尾部将被自动加上回车及换行符。成功返回真，失败返回假",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnWriteLine",
    args: [
        edk::edk_arg!("欲写出文本的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("欲写出的文本", SDT_ALL, ArgState::NONE, "参数值如果不为文本类型数据，将自动进行转换，如果无法转换（即数据类型为字节集、子程序指针、库或用户自定义数据类型），则不写出此数据"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::write_text_args(args, true, false)); },
}

edk::edk_raw_cmd! {
    const_name: FN_READ, entry_name: fn_read, name: "读入数据", eg: "read",
    explain: "本命令应该与“写出数据”命令配合使用，用作从文件中当前读写位置读取格式数据到指定的一系列变量或数组变量中。成功返回真，失败返回假",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    level: CommandLevel::SECONDARY, symbol: "krnln_fnRead",
    args: [
        edk::edk_arg!("欲读入数据的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("存放所读入数据的变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "如果变量的数据类型为用户自定义或库定义数据类型，命令将会失败"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::read_formatted_data(args)); },
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE, entry_name: fn_write, name: "写出数据", eg: "write",
    explain: "本命令应该与“读入数据”命令配合使用，用作写出一系列变量或数组变量的格式数据到文件中当前读写位置处。成功返回真，失败返回假。\r\n具体各种数据类型数据的写出格式为：\r\n  1、数值型、逻辑型、日期时间型、子程序指针型： 为其所对应的实际数据；\r\n  2、文本型：   为文本数据 + 字节 0 ；\r\n  3、字节集型： 为字节集数据长度（整数） + 字节集实际数据；\r\n  4、以上各种数据类型的数组型数据： 为非数组情况下数据格式的顺序排列",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    level: CommandLevel::SECONDARY, symbol: "krnln_fnWrite",
    args: [
        edk::edk_arg!("欲写出数据的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("欲写出的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "如果被写出数据的数据类型为用户自定义或库定义数据类型，命令将会失败"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::write_formatted_data(args)); },
}

#[edk::edk_cmd(
    name = "是否在文件尾", eg = "feof", category = 14, state = OS_WL, symbol = "krnln_fnFEof", const_name = FN_F_EOF,
    explain = "如果指定被打开文件的读写位置已经处于该文件数据的尾部，则返回真，否则返回假"
)]
pub fn fn_f_eof(
    #[arg(name = "文件号", explain = "参数值指明欲操作的文件号，该文件号必须由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "是否为判断文本已读完", explain = "如果本参数值为真而且下一即将读入的字节为字节值 0 或 26 等文本终止标记符或者当前读写位置已处于该文件数据的尾部，命令将返回真。如果本参数被省略或为假，将不进行此检查")] arg2: Option<bool>,
) -> bool {
    crate::runtime::file_io::is_eof(arg1, arg2.unwrap_or(false))
}

#[edk::edk_cmd(
    name = "取读写位置", eg = "loc", category = 14, state = OS_WL, symbol = "krnln_fnLoc", const_name = FN_LOC,
    explain = "返回指定被打开文件的当前读/写位置，位置值从 0 开始。如果给定文件号无效或失败，返回 -1 "
)]
pub fn fn_loc(
    #[arg(name = "文件号", explain = "参数值指明欲操作的文件号，该文件号必须由“打开文件”命令所返回")] arg1: i32,
) -> i32 {
    crate::runtime::file_io::tell(arg1)
}

#[edk::edk_cmd(
    name = "取文件长度", eg = "lof", category = 14, state = OS_WL, symbol = "krnln_fnLof", const_name = FN_LOF,
    explain = "返回指定被打开文件的尺寸，该尺寸以字节为单位。如果给定文件号无效或失败，返回 -1 "
)]
pub fn fn_lof(
    #[arg(name = "文件号", explain = "参数值指明欲操作的文件号，该文件号必须由“打开文件”命令所返回")] arg1: i32,
) -> i32 {
    crate::runtime::file_io::length(arg1)
}

edk::edk_raw_cmd! {
    const_name: FN_RUN, entry_name: fn_run, name: "运行", eg: "run",
    explain: "本命令运行指定的可执行文件或者外部命令。如果成功，返回真，否则返回假",
    category: 15, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnRun",
    args: [
        edk::edk_arg!("欲运行的命令行", SDT_TEXT),
        edk::edk_arg!("是否等待程序运行完毕", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("被运行程序窗口显示方式", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量之一：1、#隐藏窗口； 2、#普通激活； 3、#最小化激活； 4、#最大化激活； 5、#普通不激活； 6、#最小化不激活。如果省略本参数，默认为“普通激活”方式"),
    ],
    body: |ret, args| {
    use crate::runtime::{file_io::sys, value};
        let cmd = value::arg_text(args, 0);
        let wait = value::arg_bool(args, 1, false);
        let show = value::arg_i32(args, 2, 2);
        value::write_bool(ret, sys::run_process(cmd, wait, show));
    },
}

#[edk::edk_cmd(
    name = "取启动时间", eg = "GetTickCount", category = 15, state = OS_WL, symbol = "krnln_fnGetTickCount", const_name = FN_GET_TICK_COUNT,
    explain = "返回自系统启动后到现在为止所经历过的毫秒数"
)]
pub fn fn_get_tick_count() -> i32 { crate::runtime::file_io::sys::get_tick_count() }

mod fn_output_debug_text_m {
    use super::*;
    edk::edk_raw_cmd! {
        name: "输出调试文本",
        eg: "OutputDebugText",
        explain: "使用本命令可以在 E 调试系统中的“输出”窗口内输出指定的文本行以帮助调试，该文本之前被自动加上一个星号，之后被自动加上回车换行符",
        category: 17,
        state: CommandState(CommandState::DISABLED_IN_RELEASE.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
        symbol: "krnln_fnOutputDebugText",
        args: [
            edk::edk_arg!("准备输出的调试文本信息", SDT_ALL),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
            use crate::runtime::value;
            value::write_null(ret);
            let mut line = String::new();
            for (i, a) in args.iter().enumerate() {
                if i > 0 {
                    line.push_str(" | ");
                }
                line.push_str(&value::format_mdata_debug(a));
            }
            super::emit_debug_line(&line);
    }
}
pub use fn_output_debug_text_m::CMD as FN_OUTPUT_DEBUG_TEXT;

mod fn_stop_m {
    use super::*;
    #[edk::edk_cmd(
        name = "暂停",
        eg = "stop",
        category = 17,
        explain = "可以在子程序中的任何地方放置此命令，使用此命令，就相当于在程序代码中设置断点",
        state = CommandState(CommandState::DISABLED_IN_RELEASE.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
        symbol = "krnln_fnStop",
        const_name = CMD
    )]
    pub fn implement() {
        #[cfg(target_os = "linux")]
        {
            // Unhandled SIGTRAP terminates the process when no debugger is attached.
            let attached = std::fs::read_to_string("/proc/thread-self/status").is_ok_and(|s| {
                s.lines().find_map(|line| line.strip_prefix("TracerPid:"))
                    .and_then(|v| v.trim().parse::<u32>().ok()).is_some_and(|pid| pid > 0)
            });
            if attached {
                unsafe { libc::raise(libc::SIGTRAP); }
            }
        }
        #[cfg(windows)]
            {
                #[link(name = "kernel32")]
                extern "system" {
                    fn OutputDebugStringW(lpOutputString: *const u16);
                    fn IsDebuggerPresent() -> i32;
                    fn DebugBreak();
                }
                let w = crate::runtime::value::utf8_to_wide_null("* 程序执行被“暂停”命令所中断 *\n");
                unsafe {
                    OutputDebugStringW(w.as_ptr());
                    if IsDebuggerPresent() != 0 {
                        DebugBreak();
                    }
                }
            }
    }
}
pub use fn_stop_m::CMD as FN_STOP;
pub use fn_stop_m::implement as fn_stop;

#[edk::edk_cmd(
    name = "检查", eg = "assert", category = 17, state = CommandState(CommandState::DISABLED_IN_RELEASE.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()), symbol = "krnln_fnAssert", const_name = FN_ASSERT,
    explain = "执行本命令时，如果给定参数的条件值被计算后结果为假，易程序的执行将被暂停且警示。可以在子程序中的任何地方放置此命令，使用此命令，就相当于在程序代码中设置条件断点"
)]
pub fn fn_assert(
    #[arg(name = "被校验的条件", explain = "如果此条件不能成立，即参数值为假，易程序的执行将被暂停且警示")] arg1: bool,
) {
    if !arg1 {
            edk::host::report_error("程序检查（断言）条件为假");
        }
}

edk::edk_raw_cmd! {
    const_name: IIF, entry_name: iif, name: "选择", eg: "iif",
    explain: "根据所提供参数的值，返回两部分中的其中一个",
    category: 18, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_ALL, reserved: 40,
    symbol: "krnln_iif",
    args: [
        edk::edk_arg!("用作选择的逻辑值", SDT_BOOL, ArgState::NONE, "如果该值为真，将返回第一个待选择项，否则将返回第二个待选择项"),
        edk::edk_arg!("待选择项一", SDT_ALL, ArgState::NONE, "如果给定逻辑值为真，命令将返回本选择项"),
        edk::edk_arg!("待选择项二", SDT_ALL, ArgState::NONE, "如果给定逻辑值为假，命令将返回本选择项"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            if args.len() < 3 {
                value::write_null(ret);
                return;
            }
            if value::arg_bool(args, 0, false) {
                value::write_mdata_copy(ret, &args[1]);
            } else {
                value::write_mdata_copy(ret, &args[2]);
            }
    },
}

edk::edk_raw_cmd! {
    const_name: CHOOSE, entry_name: choose, name: "多项选择", eg: "choose",
    explain: "从参数列表项目中选择并返回一个值",
    category: 18,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_ALL, reserved: 41, symbol: "krnln_choose",
    args: [
        edk::edk_arg!("索引值", SDT_INT, ArgState::NONE, "命令会根据本索引值来返回选择项列表中的某个值。如果索引值是 1，则命令会返回列表中的第 1 个选择项。如果索引值是 2，则会返回列表中的第 2 个选择项，以此类推。如果索引值小于 1 或者大于最大可选择项，将会产生运行错误"),
        edk::edk_arg!("待选择项数据", SDT_ALL),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            if args.len() < 2 {
                value::write_null(ret);
                edk::host::report_error("“多项选择”命令的索引值超出范围");
                return;
            }
            let idx = value::arg_i32(args, 0, 0);
            if idx >= 1 && (idx as usize) < args.len() {
                value::write_mdata_copy(ret, &args[idx as usize]);
            } else {
                value::write_null(ret);
                edk::host::report_error("“多项选择”命令的索引值超出范围");
            }
    },
}

edk::edk_raw_cmd! {
    const_name: IS_MISSING, entry_name: is_missing, name: "是否为空", eg: "IsMissing",
    explain: "返回一个逻辑值，指出在调用子程序时是否为指定参数提供了数据（该参数必定有“可空”标志），如未提供，返回真，否则返回假",
    category: 18, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL, reserved: 42,
    symbol: "krnln_IsMissing",
    args: [edk::edk_arg!("欲测试的参数变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY)],
    noop,
}

#[edk::edk_cmd(
    name = "取数据类型尺寸", eg = "GetDataTypeSize", category = 18, state = OS_WL, symbol = "krnln_fnGetDataTypeSize", const_name = FN_GET_DATA_TYPE_SIZE,
    explain = "取指定数据类型的数据尺寸，该数据类型不能为文本、字节集、库或用户自定义数据类型"
)]
pub fn fn_get_data_type_size(
    #[arg(name = "欲取其尺寸的数据类型", explain = "参数值可以为以下常量： 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 9、#子程序指针型")] arg1: i32,
) -> i32 {
    match arg1 {
            1 => 1,
            2 => 2,
            3 | 5 | 7 => 4,
            9 => core::mem::size_of::<usize>() as i32,
            4 | 6 | 8 => 8,
            _ => 0,
        }
}

#[edk::edk_cmd(
    name = "取颜色值", eg = "rgb", category = 18, state = OS_WL, symbol = "krnln_fnRgb", const_name = FN_RGB,
    explain = "返回一个整数，用来表示一个红绿蓝颜色值"
)]
pub fn fn_rgb(
    #[arg(name = "红色", explain = "数值范围从 0 到 255，表示颜色中的红色成份")] arg1: i32,
    #[arg(name = "绿色", explain = "数值范围从 0 到 255，表示颜色中的绿色成份")] arg2: i32,
    #[arg(name = "蓝色", explain = "数值范围从 0 到 255，表示颜色中的蓝色成份")] arg3: i32,
) -> i32 {
    (((arg1 as u32) & 0xFF) | (((arg2 as u32) & 0xFF) << 8) | (((arg3 as u32) & 0xFF) << 16)) as i32
}

edk::edk_raw_cmd! {
    const_name: FN_IS_SUB_PTR, entry_name: fn_is_sub_ptr, name: "指针是否有效", eg: "IsSubPtr",
    explain: "如果指定的子程序指针值有效并指向一个实际存在的子程序，则返回真，否则返回假",
    category: 18, state: CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnIsSubPtr",
    args: [edk::edk_arg!("欲测试的子程序指针值", SDT_SUB_PTR)],
    body: |ret, args| {
    use crate::runtime::value;
            let valid = args
                .first()
                .map(|a| {
                    let slot = value::copy_slot(a);
                    slot.dt_data_type == SDT_SUB_PTR && unsafe { slot.value.sub_code_adr != 0 }
                })
                .unwrap_or(false);
            value::write_bool(ret, valid);
    },
}

#[edk::edk_cmd(
    name = "延时", eg = "sleep", category = 15, state = OS_WL, symbol = "krnln_fnSleep", const_name = FN_SLEEP,
    explain = "本命令暂停当前程序的运行并等待指定的时间"
)]
pub fn fn_sleep(
    #[arg(name = "欲等待的时间", explain = "本参数指定欲暂停程序执行的时间，单位为毫秒")] arg1: i32,
) {
    if arg1 > 0 {
        std::thread::sleep(std::time::Duration::from_millis(arg1 as u64));
    }
}

#[edk::edk_cmd(
    name = "是否为调试版", eg = "IsDebugVer", category = 17, state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 44, symbol = "krnln_IsDebugVer", const_name = IS_DEBUG_VER,
    explain = "如果当前 EXE 易程序执行文件为易镜编辑环境调试运行程序时编译出来的调试版本，返回真。否则表明为发布版本，返回假"
)]
pub fn is_debug_ver() -> bool {
    edk::host::notify(NotifySys::NRS_GET_PRG_TYPE, 0, 0) == ProgramType::DEBUG_RUN_VER.raw() as usize
}

#[edk::edk_cmd(
    name = "插入字节集", eg = "InsBin", category = 14, state = OS_WL, symbol = "krnln_fnInsBin", const_name = FN_INS_BIN,
    explain = "本命令用作插入一段或数段字节集数据到文件中当前读写位置处。该文件被打开时必须给予\"#读写\"或\"#改读\"权限。成功返回真，失败返回假"
)]
pub fn fn_ins_bin(
    #[arg(name = "欲写出数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲写出的字节集数据")] arg2: edk::Variadic<'_, edk::Bytes>,
) -> bool {
    let bufs: Vec<edk::Bytes> = arg2.iter().collect();
    crate::runtime::file_io::insert_bin(arg1, bufs.iter().map(|b| b.as_ref()))
}

edk::edk_raw_cmd! {
    const_name: FN_INS_TEXT, entry_name: fn_ins_text, name: "插入文本", eg: "InsText",
    explain: "本命令用作插入一段或数段文本数据到文件中当前读写位置处。该文件被打开时必须给予\"#读写\"或\"#改读\"权限。成功返回真，失败返回假",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnInsText",
    args: [
        edk::edk_arg!("欲写出文本的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("欲写出的文本", SDT_ALL, ArgState::NONE, "参数值如果不为文本类型数据，将自动进行转换，如果无法转换（即数据类型为字节集、子程序指针、库或用户自定义数据类型），则不写出此数据"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::write_text_args(args, false, true)); },
}

edk::edk_raw_cmd! {
    const_name: FN_INS_LINE, entry_name: fn_ins_line, name: "插入文本行", eg: "InsLine",
    explain: "本命令用作插入一段或数段文本行到文件中当前读写位置处。该文件被打开时必须给予\"#读写\"或\"#改读\"权限。成功返回真，失败返回假",
    category: 14, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnInsLine",
    args: [
        edk::edk_arg!("欲写出文本的文件号", SDT_INT, ArgState::NONE, "该文件号由“打开文件”命令所返回"),
        edk::edk_arg!("欲写出的文本", SDT_ALL, ArgState::NONE, "参数值如果不为文本类型数据，将自动进行转换，如果无法转换（即数据类型为字节集、子程序指针、库或用户自定义数据类型），则不写出此数据"),
    ],
    body: |ret, args| { crate::runtime::value::write_bool(ret, crate::runtime::file_io::write_text_args(args, true, true)); },
}

#[edk::edk_cmd(
    name = "删除数据", eg = "RemoveData", category = 14, state = OS_WL, symbol = "krnln_fnRemoveData", const_name = FN_REMOVE_DATA,
    explain = "本命令用作在文件中当前读写位置处删除一段字节数据，文件后面的数据顺序前移。该文件被打开时必须给予\"#读写\"或\"#改读\"权限。成功返回真，失败返回假"
)]
pub fn fn_remove_data(
    #[arg(name = "文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲删除数据的字节数")] arg2: i32,
) -> bool {
    crate::runtime::file_io::remove_data(arg1, arg2)
}

mod fn_get_h_disk_code_m {
    use super::*;
    #[edk::edk_cmd(
        name = "取硬盘特征字",
        eg = "GetHDiskCode",
        category = 18,
        state = OS_WL,
        explain = "返回电脑中第一个物理硬盘的物理特征字，该特征字是仅硬件相关的，也就是说与任何软件系统都无关（包括操作系统）。用户可以使用此特征字来限制自己的程序仅在某一台计算机上运行，以保护自己软件的版权。Linux 使用 sysfs 中首个硬盘的设备信息，结果不保证与 Windows 相同。命令执行后如果返回 0 ，表示此次取硬盘特征字失败。由于有可能是因为暂时的 I/O 冲突造成，因此失败后可以等待一段随机时间后再试（可以参看例程）。如果重复尝试四五次后仍然失败，表明该硬盘无法取出特征字",
        symbol = "krnln_fnGetHDiskCode",
        const_name = CMD
    )]
    pub fn implement() -> i32 {
        #[cfg(windows)]
            {
                use core::ffi::c_void;
                use crate::runtime::value;

                #[repr(C)]
                struct StoragePropertyQuery {
                    property_id: u32,
                    query_type: u32,
                    additional_parameters: [u8; 4],
                }

                #[link(name = "kernel32")]
                extern "system" {
                    fn CreateFileW(
                        lpFileName: *const u16,
                        dwDesiredAccess: u32,
                        dwShareMode: u32,
                        lpSecurityAttributes: *mut c_void,
                        dwCreationDisposition: u32,
                        dwFlagsAndAttributes: u32,
                        hTemplateFile: *mut c_void,
                    ) -> *mut c_void;
                    fn DeviceIoControl(
                        hDevice: *mut c_void,
                        dwIoControlCode: u32,
                        lpInBuffer: *const c_void,
                        nInBufferSize: u32,
                        lpOutBuffer: *mut c_void,
                        nOutBufferSize: u32,
                        lpBytesReturned: *mut u32,
                        lpOverlapped: *mut c_void,
                    ) -> i32;
                    fn CloseHandle(hObject: *mut c_void) -> i32;
                    fn GetVolumeInformationW(
                        lpRootPathName: *const u16,
                        lpVolumeNameBuffer: *mut u16,
                        nVolumeNameSize: u32,
                        lpVolumeSerialNumber: *mut u32,
                        lpMaximumComponentLength: *mut u32,
                        lpFileSystemFlags: *mut u32,
                        lpFileSystemNameBuffer: *mut u16,
                        nFileSystemNameSize: u32,
                    ) -> i32;
                }

                const INVALID_HANDLE_VALUE: *mut c_void = (-1isize) as *mut c_void;
                const FILE_SHARE_READ: u32 = 1;
                const FILE_SHARE_WRITE: u32 = 2;
                const OPEN_EXISTING: u32 = 3;
                const IOCTL_STORAGE_QUERY_PROPERTY: u32 = 0x002D_1400;

                let path = value::utf8_to_wide_null(r"\\.\PhysicalDrive0");
                let h = unsafe {
                    CreateFileW(
                        path.as_ptr(),
                        0,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        core::ptr::null_mut(),
                        OPEN_EXISTING,
                        0,
                        core::ptr::null_mut(),
                    )
                };
                if !h.is_null() && h != INVALID_HANDLE_VALUE {
                    let query = StoragePropertyQuery {
                        property_id: 0,
                        query_type: 0,
                        additional_parameters: [0; 4],
                    };
                    let mut buf = [0u8; 1024];
                    let mut returned: u32 = 0;
                    let ok = unsafe {
                        DeviceIoControl(
                            h,
                            IOCTL_STORAGE_QUERY_PROPERTY,
                            (&query as *const StoragePropertyQuery) as *const c_void,
                            core::mem::size_of::<StoragePropertyQuery>() as u32,
                            buf.as_mut_ptr() as *mut c_void,
                            buf.len() as u32,
                            &mut returned,
                            core::ptr::null_mut(),
                        )
                    };
                    unsafe { CloseHandle(h) };
                    if ok != 0 && returned >= 32 {
                        let len = (returned as usize).min(buf.len());
                        let mut hash: u32 = 0x811C_9DC5;
                        for &off_pos in &[16usize, 20, 24, 28] {
                            if off_pos + 4 <= len {
                                let off = u32::from_le_bytes([
                                    buf[off_pos],
                                    buf[off_pos + 1],
                                    buf[off_pos + 2],
                                    buf[off_pos + 3],
                                ]) as usize;
                                if off > 0 && off < len {
                                    for &b in &buf[off..len] {
                                        if b == 0 {
                                            break;
                                        }
                                        hash ^= b as u32;
                                        hash = hash.wrapping_mul(0x0100_0193);
                                    }
                                }
                            }
                        }
                        if hash == 0x811C_9DC5 {
                            for &b in &buf[..len] {
                                hash ^= b as u32;
                                hash = hash.wrapping_mul(0x0100_0193);
                            }
                        }
                        let code = hash as i32;
                        return if code == 0 { 1 } else { code };
                    }
                }

                let root = value::utf8_to_wide_null("C:\\");
                let mut serial: u32 = 0;
                let ok = unsafe {
                    GetVolumeInformationW(
                        root.as_ptr(),
                        core::ptr::null_mut(),
                        0,
                        &mut serial,
                        core::ptr::null_mut(),
                        core::ptr::null_mut(),
                        core::ptr::null_mut(),
                        0,
                    )
                };
                if ok != 0 {
                    return serial as i32;
                }
                0
            }
            #[cfg(target_os = "linux")]
            {
                crate::runtime::file_io::linux::disk_code(std::path::Path::new("/sys/block"))
            }
            #[cfg(not(any(windows, target_os = "linux")))]
            {
                0
            }
    }
}
pub use fn_get_h_disk_code_m::CMD as FN_GET_H_DISK_CODE;
pub use fn_get_h_disk_code_m::implement as fn_get_h_disk_code;

#[edk::edk_cmd(
    name = "取主机名", eg = "GetHostName", category = 20, state = OS_WL, symbol = "krnln_fnGetHostName", const_name = FN_GET_HOST_NAME,
    explain = "返回本机的主机名，用作在网络通讯中标志本机地址"
)]
pub fn fn_get_host_name() -> String { crate::runtime::file_io::net::get_host_name() }

#[edk::edk_cmd(
    name = "通信测试", eg = "ping", category = 20, state = OS_WL, symbol = "krnln_fnPing", const_name = FN_PING,
    explain = "测试与指定主机是否能够正常通讯。返回被测试主机的通讯响应时间。如果无法通讯或者测试失败，返回 -1。Linux 需要系统 ping 程序"
)]
pub fn fn_ping(
    #[arg(name = "被测试主机地址", explain = "可以为主机名、IP地址等")] arg1: &str,
    #[arg(name = "最长等待时间", explain = "指定最长等待被测试主机响应的时间，单位为毫秒。超过此时间即认为无法与被测试主机通讯。如果省略本参数，则默认为 10 * 1000 毫秒，即 10 秒")] arg2: Option<i32>,
) -> i32 {
    crate::runtime::file_io::net::ping(arg1, arg2.unwrap_or(10000))
}

#[edk::edk_cmd(
    name = "转换为主机名", eg = "IPToHostName", category = 20, state = OS_WL, symbol = "krnln_fnIPToHostName", const_name = FN_IP_TO_HOST_NAME,
    explain = "将指定的 IP 地址转换为其主机名。如果失败返回空文本"
)]
pub fn fn_ip_to_host_name(
    #[arg(name = "欲转换IP地址")] arg1: &str,
) -> String {
    crate::runtime::file_io::net::ip_to_host_name(arg1)
}

#[edk::edk_cmd(
    name = "转换为IP地址", eg = "HostNameToIP", category = 20, state = OS_WL, symbol = "krnln_fnHostNameToIP", const_name = FN_HOST_NAME_TO_IP,
    explain = "将指定的主机名转换为其 IP 地址。如果失败返回空文本"
)]
pub fn fn_host_name_to_ip(
    #[arg(name = "欲转换主机名")] arg1: &str,
) -> String {
    crate::runtime::file_io::net::host_name_to_ip(arg1)
}

#[edk::edk_cmd(
    name = "读配置项", eg = "GetKeyText", category = 15, state = OS_WL, symbol = "krnln_fnGetKeyText", const_name = FN_GET_KEY_TEXT,
    explain = "读取指定配置文件中指定项目的文本内容"
)]
pub fn fn_get_key_text(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲读入配置项所处节的名称")] arg2: &str,
    #[arg(name = "配置项名称", explain = "参数值指定欲读入配置项在其节中的名称")] arg3: &str,
    #[arg(name = "默认文本", explain = "如果指定配置项不存在，将返回此默认文本。如果指定配置项不存在且本参数被省略，将返回空文本")] arg4: Option<&str>,
) -> String {
    crate::runtime::file_io::ini::read_key(arg1, arg2, arg3, arg4.unwrap_or(""))
}

#[edk::edk_cmd(
    name = "写配置项", eg = "SetKeyText", category = 15, state = OS_WL, symbol = "krnln_fnSetKeyText", const_name = FN_SET_KEY_TEXT,
    explain = "将指定文本内容写入指定配置项中或者删除指定的配置项或节，如果指定配置文件不存在，将会自动创建。成功返回真，失败返回假"
)]
pub fn fn_set_key_text(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲写入配置项所处节的名称")] arg2: &str,
    #[arg(name = "配置项名称", explain = "参数值指定欲写入配置项在其节中的名称。如果参数值被省略，则删除指定节及其下的所有配置项")] arg3: Option<&str>,
    #[arg(name = "欲写入值", explain = "参数值指定欲写入到指定配置项中的文本。如果参数值被省略，则删除所指定配置项")] arg4: Option<&str>,
) -> bool {
    crate::runtime::file_io::ini::write_key(arg1, arg2, arg3, arg4)
}

#[edk::edk_cmd(
    name = "取配置节名", eg = "GetSectionNames", category = 15, state = OS_WL, symbol = "krnln_fnGetSectionNames", const_name = FN_GET_SECTION_NAMES,
    explain = "返回指定配置文件中所有已有节名的文本数组"
)]
pub fn fn_get_section_names(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
) -> Vec<String> {
    crate::runtime::file_io::ini::list_sections(arg1)
}

#[edk::edk_cmd(
    name = "取操作系统类别", eg = "GetSysVer", category = 15, state = OS_WL, symbol = "krnln_fnGetSysVer", const_name = FN_GET_SYS_VER,
    explain = "返回当前操作系统的版本类别。返回值为以下值之一：0、未知； 1、Windows 32S； 2、Windows 9X (包含Win95、Win98、WinME等)； 3、Windows NT (包含WinNT、Win2000、WinXP等)； 4、Linux"
)]
pub fn fn_get_sys_ver() -> i32 { crate::runtime::file_io::sys::get_sys_ver() }

#[edk::edk_cmd(
    name = "打开加密文件", eg = "CryptOpen", category = 14, state = OS_WL, symbol = "krnln_fnCryptOpen", const_name = FN_CRYPT_OPEN,
    explain = "打开一个以指定密码加密的文件，以对此文件进行快速安全访问，支持大尺寸文件。成功返回被打开文件的文件号，失败返回 0"
)]
pub fn fn_crypt_open(
    #[arg(name = "欲打开的文件名称")] arg1: &str,
    #[arg(name = "打开方式", explain = "参数值说明对文件的操作方式，如果省略本参数，默认为“#读写”。方式值可以为以下常量之一：\r\n  1、#读入：从指定文件读入数据，如果该文件不存在则失败；\r\n  2、#写出：写出数据到指定文件，如果该文件不存在则失败；\r\n  3、#读写：从文件中读入数据或者写出数据到文件，如果该文件不存在则失败；\r\n  4、#重写：写出数据到指定文件。如果该文件不存在则先创建一个新文件，如果已经存在就先清除其中的所有数据；\r\n  5、#改写：写出数据到指定文件。如果该文件不存在则创建一个新文件，如果已经存在就直接打开；\r\n  6、#改读：从文件中读入数据或者写出数据到文件。如果该文件不存在则创建一个新文件，如果已经存在就直接打开")] arg2: Option<i32>,
    #[arg(name = "共享方式", explain = "参数值指定限制其它进程操作此文件的方式。如果省略本参数，默认为“#无限制”。方式值可以为以下常量之一：\r\n  1、#无限制：允许其它进程任意读写此文件；\r\n  2、#禁止读：禁止其它进程读此文件；\r\n  3、#禁止写：禁止其它进程写此文件；\r\n  4、#禁止读写：禁止其它进程读写此文件")] arg3: Option<i32>,
    #[arg(name = "文件密码", explain = "如果即将打开的文件中不存在任何数据（即为空文件或将创建的新文件），本参数指定保护该文件时所将使用的密码，以后所有写入该文件中的数据都将使用此密码加密后写入。建议密码长度最少为6个字符以上，并且最好混合使用汉字、字母、数字、符号，以保证密码本身的安全性。如果即将打开的文件中已经存在数据，本参数提供访问此已有数据时所需要的正确密码，如果此数据没有加密，请提供空文本以表示不需要密码。注意系统不会去校验密码的正确性，如果提供错误的密码，读写已有文件数据将得到错误的结果，请千万注意。因此如果需要校验密码是否正确，请在加密后的文件中保存正确的密码文本或密码文本的数据摘要信息（见数据操作支持库一中的“取数据摘要”命令），然后在打开加密文件后读出该信息对密码进行验证。系统所使用的加密算法是国际标准的RC4算法，可以保证数据的安全性。如果本参数被省略，则默认为空文本，即无密码")] arg4: Option<&str>,
    #[arg(name = "明文区长度", explain = "本参数指定从文件首部开始不希望被加密部分的长度，系统在读写此区域内的数据时，不会使用密码对其进行加解密操作。此参数用作将加密文件分为明文区和密文区两部分，以方便某些应用程序同时保存一些明文数据。注意当打开已有加密数据的文件时，此参数值必须与新建此加密文件时所提供的参数值一致，否则会造成数据访问错误。如果本参数被省略，则默认值为0，即没有明文区")] arg5: Option<i32>,
) -> i32 {
    crate::runtime::file_io::open_encrypted_disk(
        arg1,
        arg2.unwrap_or(3),
        arg3.unwrap_or(1),
        arg4.unwrap_or(""),
        arg5.unwrap_or(0),
    )
}

#[edk::edk_cmd(
    name = "取系统语言", eg = "GetSysLang", category = 18, state = OS_WL, symbol = "krnln_fnGetSysLang", const_name = FN_GET_SYS_LANG,
    explain = "返回当前系统运行时环境所支持的语言版本类型，为以下常量值之一： 1、GBK中文； 2、英文； 3、BIG5中文； 4、日文"
)]
pub fn fn_get_sys_lang() -> i32 {
    let lang = edk::host::notify(NotifySys::NAS_GET_LANG_ID, 0, 0) as i32;
        if (1..=4).contains(&lang) {
            lang
        } else {
            1
        }
}

edk::edk_raw_cmd! {
    const_name: FNFPUTS, entry_name: fnfputs, name: "标准输出", eg: "fputs",
    explain: "在标准输出设备或标准错误设备上输出指定的内容，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnfputs",
    args: [
        edk::edk_arg!("输出方向", SDT_INT, ArgState::OPTIONAL, "本参数提供内容所输出到的设备，可以为以下常量值之一： 1、#标准输出设备； 2、#标准错误设备。如果省略本参数，默认为“#标准输出设备”"),
        edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::NONE, "本参数只能为文本、数值、逻辑值或日期时间。如果内容为文本且包含多行，可在各行之间用回车符 (即“字符 (13)”)、换行符 (即“字符 (10)”) 或回车换行符的组合 (即：“字符 (13) + 字符 (10)”) 来分隔"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        let stream_id = value::arg_i32(args, 0, 1);
        let payload = if args.len() > 1 { &args[1..] } else { &[] };
        write_console_stream(stream_id == 2, payload, false);
    },
}

fn format_console_arg(arg: &MDataInf) -> String {
    let slot = value::copy_slot(arg);
    let val = slot.value;
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => val.byte_val.to_string(),
            SDT_SHORT => val.short_val.to_string(),
            SDT_UINT16 => val.uint16_val.to_string(),
            SDT_INT => val.int_val.to_string(),
            SDT_UINT32 => val.uint_val.to_string(),
            SDT_INT64 => val.int64_val.to_string(),
            SDT_UINT64 => val.uint64_val.to_string(),
            SDT_INT_PTR => val.intptr_val.to_string(),
            SDT_PTR => val.uintptr_val.to_string(),
            SDT_FLOAT => value::float_to_text(val.float_val),
            SDT_DOUBLE => value::double_to_text(val.double_val),
            SDT_BOOL => {
                if val.bool_val != 0 {
                    "真".to_string()
                } else {
                    "假".to_string()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(val.date_val, 1),
            SDT_TEXT => value::read_text_lossy(&slot),
            SDT_SUB_PTR => val.sub_code_adr.to_string(),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(val.compound_data),
            _ => String::new(),
        }
    }
}

pub(crate) fn format_console_args(args: &[MDataInf], append_newline: bool) -> String {
    let mut buf = String::new();
    for arg in args {
        buf.push_str(&format_console_arg(arg));
    }
    if append_newline {
        buf.push('\n');
    }
    buf
}

pub(crate) fn write_console_stream(stderr: bool, args: &[MDataInf], append_newline: bool) {
    let buf = format_console_args(args, append_newline);
    if stderr {
        let stderr = std::io::stderr();
        let mut handle = stderr.lock();
        let _ = handle.write_all(buf.as_bytes());
        let _ = handle.flush();
    } else {
        let stdout = std::io::stdout();
        let mut handle = stdout.lock();
        let _ = handle.write_all(buf.as_bytes());
        let _ = handle.flush();
    }
}

#[cfg(windows)]
mod win_stdin {
    use core::ffi::c_void;

    const STD_INPUT_HANDLE: u32 = (-10i32) as u32;
    const ENABLE_ECHO_INPUT: u32 = 0x0004;
    const CP_UTF8: u32 = 65001;
    const CP_GBK: u32 = 936;
    const MAX_PIPE_LINE_BYTES: usize = 1024 * 1024;
    const MAX_CONSOLE_CHARS: usize = 4096;

    extern "system" {
        fn GetStdHandle(n_std_handle: u32) -> *mut c_void;
        fn GetConsoleMode(h_console_handle: *mut c_void, lp_mode: *mut u32) -> i32;
        fn SetConsoleMode(h_console_handle: *mut c_void, dw_mode: u32) -> i32;
        fn ReadConsoleW(
            h_console_input: *mut c_void,
            lp_buffer: *mut u16,
            n_number_of_chars_to_read: u32,
            lp_number_of_chars_read: *mut u32,
            p_input_control: *mut c_void,
        ) -> i32;
        fn ReadFile(
            h_file: *mut c_void,
            lp_buffer: *mut u8,
            n_number_of_bytes_to_read: u32,
            lp_number_of_bytes_read: *mut u32,
            lp_overlapped: *mut c_void,
        ) -> i32;
        fn GetACP() -> u32;
        fn MultiByteToWideChar(
            code_page: u32,
            dw_flags: u32,
            lp_multi_byte_str: *const u8,
            cb_multi_byte: i32,
            lp_wide_char_str: *mut u16,
            cch_wide_char: i32,
        ) -> i32;
    }

    struct EchoGuard {
        handle: *mut c_void,
        prev_mode: u32,
        active: bool,
    }

    impl EchoGuard {
        fn disable_echo(h: *mut c_void, mode: u32) -> Self {
            if (mode & ENABLE_ECHO_INPUT) != 0 {
                unsafe {
                    if SetConsoleMode(h, mode & !ENABLE_ECHO_INPUT) != 0 {
                        return Self {
                            handle: h,
                            prev_mode: mode,
                            active: true,
                        };
                    }
                }
            }
            Self {
                handle: core::ptr::null_mut(),
                prev_mode: 0,
                active: false,
            }
        }
    }

    impl Drop for EchoGuard {
        fn drop(&mut self) {
            if self.active {
                unsafe {
                    let _ = SetConsoleMode(self.handle, self.prev_mode);
                }
            }
        }
    }

    fn decode_mbcs(code_page: u32, bytes: &[u8]) -> Option<String> {
        if bytes.is_empty() {
            return Some(String::new());
        }
        let len = i32::try_from(bytes.len()).ok()?;
        unsafe {
            let need = MultiByteToWideChar(
                code_page,
                0,
                bytes.as_ptr(),
                len,
                core::ptr::null_mut(),
                0,
            );
            if need <= 0 {
                return None;
            }
            let mut wbuf = vec![0u16; need as usize];
            let got = MultiByteToWideChar(
                code_page,
                0,
                bytes.as_ptr(),
                len,
                wbuf.as_mut_ptr(),
                need,
            );
            if got <= 0 {
                return None;
            }
            Some(String::from_utf16_lossy(&wbuf[..got as usize]))
        }
    }

    pub fn decode_line_bytes(bytes: &[u8]) -> String {
        if let Ok(s) = core::str::from_utf8(bytes) {
            return s.to_owned();
        }
        let acp = unsafe { GetACP() };
        let cp = if acp != CP_UTF8 && acp != 0 { acp } else { CP_GBK };
        decode_mbcs(cp, bytes).unwrap_or_else(|| String::from_utf8_lossy(bytes).into_owned())
    }

    pub fn read_line(echo: bool) -> String {
        let h = unsafe { GetStdHandle(STD_INPUT_HANDLE) };
        if h.is_null() || (h as isize) == -1 {
            return String::new();
        }

        let mut mode = 0u32;
        let is_console = unsafe { GetConsoleMode(h, &mut mode) != 0 };
        if is_console {
            let _guard = if !echo {
                Some(EchoGuard::disable_echo(h, mode))
            } else {
                None
            };
            let mut wbuf = vec![0u16; MAX_CONSOLE_CHARS];
            let mut nread = 0u32;
            let ok = unsafe {
                ReadConsoleW(
                    h,
                    wbuf.as_mut_ptr(),
                    wbuf.len() as u32,
                    &mut nread,
                    core::ptr::null_mut(),
                )
            };
            if ok == 0 || nread == 0 {
                return String::new();
            }
            let mut slice = &wbuf[..nread as usize];
            if slice.last() == Some(&(b'\n' as u16)) {
                slice = &slice[..slice.len() - 1];
            }
            if slice.last() == Some(&(b'\r' as u16)) {
                slice = &slice[..slice.len() - 1];
            }
            return String::from_utf16_lossy(slice);
        }

        // Redirected pipe or disk file: read 1 byte at a time so we never over-buffer
        // past the line delimiter and starve subsequent ReadFile / console.InPut callers.
        let mut raw = Vec::with_capacity(128);
        while raw.len() < MAX_PIPE_LINE_BYTES {
            let mut b = 0u8;
            let mut nread = 0u32;
            let ok = unsafe { ReadFile(h, &mut b, 1, &mut nread, core::ptr::null_mut()) };
            if ok == 0 || nread == 0 {
                break;
            }
            if b == b'\n' {
                break;
            }
            raw.push(b);
        }
        if raw.last() == Some(&b'\r') {
            raw.pop();
        }
        decode_line_bytes(&raw)
    }
}

#[cfg(unix)]
mod unix_stdin {
    use core::ffi::c_void;

    const STDIN_FD: i32 = 0;
    const MAX_PIPE_LINE_BYTES: usize = 1024 * 1024;

    extern "C" {
        fn read(fd: i32, buf: *mut c_void, count: usize) -> isize;
    }

    #[cfg(target_os = "linux")]
    mod tty_echo {
        const TCSANOW: i32 = 0;
        const ECHO: u32 = 0x0008;

        #[repr(C)]
        #[derive(Copy, Clone)]
        struct Termios {
            c_iflag: u32,
            c_oflag: u32,
            c_cflag: u32,
            c_lflag: u32,
            c_line: u8,
            c_cc: [u8; 32],
            c_ispeed: u32,
            c_ospeed: u32,
        }

        extern "C" {
            fn isatty(fd: i32) -> i32;
            fn tcgetattr(fd: i32, termios_p: *mut Termios) -> i32;
            fn tcsetattr(fd: i32, optional_actions: i32, termios_p: *const Termios) -> i32;
        }

        pub struct EchoGuard {
            fd: i32,
            prev: Termios,
            active: bool,
        }

        impl EchoGuard {
            pub fn disable_echo(fd: i32) -> Self {
                let mut prev = Termios {
                    c_iflag: 0,
                    c_oflag: 0,
                    c_cflag: 0,
                    c_lflag: 0,
                    c_line: 0,
                    c_cc: [0u8; 32],
                    c_ispeed: 0,
                    c_ospeed: 0,
                };
                unsafe {
                    if isatty(fd) != 0 && tcgetattr(fd, &mut prev) == 0 && (prev.c_lflag & ECHO) != 0 {
                        let mut next = prev;
                        next.c_lflag &= !ECHO;
                        if tcsetattr(fd, TCSANOW, &next) == 0 {
                            return Self {
                                fd,
                                prev,
                                active: true,
                            };
                        }
                    }
                }
                Self {
                    fd,
                    prev,
                    active: false,
                }
            }
        }

        impl Drop for EchoGuard {
            fn drop(&mut self) {
                if self.active {
                    unsafe {
                        let _ = tcsetattr(self.fd, TCSANOW, &self.prev);
                    }
                }
            }
        }
    }

    pub fn read_line(echo: bool) -> String {
        #[cfg(target_os = "linux")]
        let _guard = if !echo {
            Some(tty_echo::EchoGuard::disable_echo(STDIN_FD))
        } else {
            None
        };
        #[cfg(not(target_os = "linux"))]
        let _ = echo;

        let mut raw = Vec::with_capacity(128);
        while raw.len() < MAX_PIPE_LINE_BYTES {
            let mut b = 0u8;
            let n = unsafe { read(STDIN_FD, (&mut b as *mut u8).cast::<c_void>(), 1) };
            if n == 0 {
                break;
            }
            if n < 0 {
                if std::io::Error::last_os_error().kind() == std::io::ErrorKind::Interrupted {
                    continue;
                }
                break;
            }
            if b == b'\n' {
                break;
            }
            raw.push(b);
        }
        if raw.last() == Some(&b'\r') {
            raw.pop();
        }
        String::from_utf8_lossy(&raw).into_owned()
    }
}

#[edk::edk_cmd(
    name = "标准输入", eg = "fgets", category = 22, state = OS_WL, symbol = "krnln_fnfgets", const_name = FNFGETS,
    explain = "在标准输入设备上请求输入最多包含2048个字符的一行文本，返回用户所输入的内容。注意本命令只能在控制台程序中使用"
)]
pub fn fnfgets(
    #[arg(name = "是否回显", explain = "本参数决定输入时是否显示所输入字符，为假不显示，为真显示。如果被省略，默认值为真，即回显。可以通过将本参数设置为假以输入密码等特殊信息")] arg1: Option<bool>,
) -> String {
    let echo = arg1.unwrap_or(true);
    #[cfg(windows)]
    {
        win_stdin::read_line(echo)
    }
    #[cfg(unix)]
    {
        unix_stdin::read_line(echo)
    }
    #[cfg(not(any(windows, unix)))]
    {
        let _ = echo;
        String::new()
    }
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_MEM, entry_name: fn_write_mem, name: "写到内存", eg: "WriteMem",
    explain: "将数据写出到指定的内存区域，注意调用本命令前一定要确保所提供的内存区域真实有效。本命令的最佳使用场合就是在易镜回调子程序和易镜DLL公开子程序中用作对外输出数据",
    category: 18, state: OS_WL, level: CommandLevel::HIGH, symbol: "krnln_fnWriteMem",
    args: [
        edk::edk_arg!("欲写到内存的数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "参数值只能为基本数据类型数据或字节数组"),
        edk::edk_arg!("内存区域指针", SDT_INT_PTR, ArgState::NONE, "本参数提供欲写向内存区域首地址的指针值"),
        edk::edk_arg!("内存区域尺寸", SDT_INT, ArgState::OPTIONAL, "本参数提供该内存区域的有效尺寸，如果欲写出数据超出此尺寸值，将被自动切除。参数值如果为 -1 ，则表示此内存区域尺寸不受限制。如果本参数被省略，则默认值为 -1"),
    ],
    body: |ret, args| {
    use crate::runtime::value;
            value::write_null(ret);
            if args.len() < 2 {
                return;
            }
            let dst_addr = crate::commands::ert_bin::read_ptr_arg(args, 1);
            if dst_addr == 0 {
                return;
            }
            let dst = dst_addr as *mut u8;
            let slot0 = value::copy_slot(&args[0]);
            let val0 = slot0.value;
            let is_ary = value::is_array_dt(slot0.dt_data_type);
            let dt = value::base_data_type(slot0.dt_data_type);
            let (src_ptr, mut size): (*const u8, usize) = if is_ary {
                if dt != SDT_BYTE {
                    return;
                }
                unsafe {
                    match value::parse_array_header(val0.ary_data) {
                        Some(h) if h.total_elems > 0 => (h.data_ptr as *const u8, h.total_elems),
                        _ => return,
                    }
                }
            } else if dt == SDT_BIN {
                let b = unsafe { value::read_bytes(&slot0) };
                (b.as_ptr(), b.len())
            } else if dt == SDT_TEXT {
                unsafe {
                    let p = val0.text_ptr;
                    if p.is_null() {
                        (b"\0".as_ptr(), 1)
                    } else {
                        let len = core::ffi::CStr::from_ptr(p).to_bytes_with_nul().len();
                        (p as *const u8, len)
                    }
                }
            } else {
                let sz = value::sys_primitive_byte_size(dt);
                if sz == 0 {
                    return;
                }
                ((&val0 as *const MDataValue) as *const u8, sz)
            };
            if args.len() >= 3 && !value::is_empty_arg(args, 2) {
                let cap = value::arg_i32(args, 2, -1);
                if cap < -1 {
                    return;
                }
                if cap >= 0 {
                    size = size.min(cap as usize);
                }
            }
            if !src_ptr.is_null() && size > 0 {
                unsafe { core::ptr::copy_nonoverlapping(src_ptr, dst, size) };
            }
    },
}

#[edk::edk_cmd(
    name = "DLL命令调用转向", eg = "SetDllCmdInf", category = 18, state = OS_WL, level = high, symbol = "krnln_fnSetDllCmdInf", const_name = FN_SET_DLL_CMD_INF,
    explain = "本命令用来设置下次程序中执行任意一条DLL命令时所使用的DLL库文件名和在DLL库文件中的调用命令名，此设置将覆盖该被调用DLL命令在程序设计时所提供的原始值。注意本命令仅对一次调用有效，即在程序执行一次任一DLL命令后，本命令的设置值将自动取消，不再对后续DLL命令调用起作用。可以通过本命令来实现对非固定DLL库文件中的DLL命令调用。命令执行成功返回真，如果指定DLL库文件不存在或该库文件中不存在所指定的调用命令名，则返回假"
)]
pub fn fn_set_dll_cmd_inf(
    #[arg(
        name = "DLL库文件名",
        explain = "指定欲调用DLL命令所处的DLL库全路径文件名，如果本参数为空文本或被省略，则取消上次调用本命令时所设置的信息，使其不再影响程序中对DLL命令的调用"
    )]
    arg1: Option<&str>,
    #[arg(
        name = "调用命令名",
        explain = "指定欲调用DLL命令在其所处DLL库文件中的名称。如果本参数为空文本或被省略，则当程序中下次调用DLL命令时将使用其程序设计时所提供的原始命令名。最好为本参数提供一个有效的调用命令名，这样做可以事先检查该调用命令名是否存在"
    )]
    arg2: Option<&str>,
) -> bool {
    let dll = arg1.unwrap_or("").trim();
    let cmd = arg2.unwrap_or("").trim();
    #[cfg(target_os = "linux")]
    {
        crate::runtime::core_app::redirect_library(dll, cmd)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (dll, cmd);
        false
    }
    #[cfg(windows)]
    {
        use std::sync::{Mutex, OnceLock};
        static NEXT_DLL_INF: OnceLock<Mutex<Option<(String, String)>>> = OnceLock::new();
        let store = NEXT_DLL_INF.get_or_init(|| Mutex::new(None));
        if dll.is_empty() {
            if let Ok(mut g) = store.lock() {
                *g = None;
            }
            return true;
        }
        use core::ffi::c_void;
        use std::ffi::CString;
        #[link(name = "kernel32")]
        extern "system" {
            fn LoadLibraryW(lpLibFileName: *const u16) -> *mut c_void;
            fn GetProcAddress(hModule: *mut c_void, lpProcName: *const u8) -> *mut c_void;
            fn FreeLibrary(hLibModule: *mut c_void) -> i32;
        }
        let w = crate::runtime::value::utf8_to_wide_null(dll);
        let hmod = unsafe { LoadLibraryW(w.as_ptr()) };
        if hmod.is_null() {
            return false;
        }
        let ok = if cmd.is_empty() {
            true
        } else if let Some(ord_str) = cmd.strip_prefix('#') {
            match ord_str.trim().parse::<u16>() {
                Ok(ord) => unsafe { !GetProcAddress(hmod, (ord as usize) as *const u8).is_null() },
                Err(_) => false,
            }
        } else if let Ok(cs) = CString::new(cmd) {
            unsafe { !GetProcAddress(hmod, cs.as_ptr() as *const u8).is_null() }
        } else {
            false
        };
        unsafe { FreeLibrary(hmod) };
        if ok {
            if let Ok(mut g) = store.lock() {
                *g = Some((dll.to_string(), cmd.to_string()));
            }
        }
        ok
    }
}

edk::edk_raw_cmd! {
    const_name: FN_SET_ERROR_MANGER, entry_name: fn_set_error_manger, name: "置错误提示管理", eg: "SetErrorManger",
    explain: "本命令用来设置当运行时如果产生了导致程序崩溃的严重错误时用来对该错误进行详细提示的子程序地址，如果未进行此项设置，发生严重错误时运行时环境将自动提示该错误的详细信息并直接退出",
    category: 18, state: OS_WL, level: CommandLevel::HIGH, symbol: "krnln_fnSetErrorManger",
    args: [edk::edk_arg!("用作进行错误提示的子程序", SDT_SUB_PTR, ArgState::OPTIONAL, "注意该子程序必须接收两个参数，第一个参数为整数型，用作接收错误代码，第二个参数为文本型，用作接收详细错误文本。同时该子程序必须返回一个逻辑值，返回真表示已经自行处理完毕，系统将不再显示该错误信息，返回假表示由系统来继续显示该错误信息。以上设置必须完全正确，否则结果不能预测，另外，还请注意以下几点： 1、该错误提示子程序不要再引发新的错误； 2、在进入该错误提示子程序后，系统将自动关闭事件消息通知处理机制，也就是说任何事件将无法得到响应； 3、无论如何，当该子程序调用退出后，系统将自动将整个应用程序关闭。  如果省略本参数，系统将恢复错误提示的默认处理方式")],
    body: |ret, args| {
    use crate::runtime::{core_app, value};
        value::write_null(ret);
        let address = value::arg_at(args, 0)
            .filter(|slot| slot.dt_data_type == SDT_SUB_PTR)
            .map_or(0, |slot| unsafe { slot.value.sub_code_adr });
        core_app::set_error_handler(address);
    },
}

#[edk::edk_cmd(
    name = "置DLL装载目录", eg = "SetDllCmdLoadPath", category = 18, state = OS_WL, level = high, symbol = "krnln_fnSetDllCmdLoadPath", const_name = FN_SET_DLL_CMD_LOAD_PATH,
    explain = "本命令用来设置当程序中执行到DLL命令时装载其DLL库文件的优先装载路径，即系统将优先到该路径下去装载指定的DLL文件。本命令所设置结果对所有DLL命令设置中的未指定全路径的DLL库文件装载均有影响，且在程序运行期间全程有效。命令执行后返回系统在本次设置以前的值"
)]
pub fn fn_set_dll_cmd_load_path(
    #[arg(name = "DLL装载目录", explain = "本参数指定系统对DLL命令配置中DLL库文件的优先装载路径，如果被省略，则默认值为空文本")] arg1: Option<&str>,
) -> String {
    crate::runtime::core_app::set_dll_search_path(arg1.unwrap_or(""))
}

edk::edk_raw_cmd! {
    const_name: MACHINE_CODE, entry_name: machine_code, name: "置入代码", eg: "MachineCode",
    explain: "在编译后文件代码段中当前语句位置置入指定的机器指令码数据",
    category: 18, state: OS_WL, reserved: 45, level: CommandLevel::HIGH, symbol: "krnln_MachineCode",
    args: [edk::edk_arg!("代码数据", SDT_ALL, ArgState::NONE, "欲置入到代码段中的机器指令码数据，可以是字节集数据或二进制文件名文本")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: CLONE_CONST_DATA, entry_name: clone_const_data, name: "复制易包常量", eg: "CloneConstData",
    explain: "本命令仅在编译易包时有效,用作根据所提供的常量数据建立返回对应的非常量数据.在对易包公开子程序以参考方式传递进来的参数变量使用文本/字节集/数组三类常量进行赋值时,都必须先使用本命令进行转换,以避免所处易包被使用卸载命令释放后导致外部程序引用到非法的常量地址",
    category: 23, state: OS_WL, ret: SDT_ALL, reserved: 46, level: CommandLevel::HIGH, symbol: "krnln_CloneConstData",
    args: [edk::edk_arg!("待复制常量数据", SDT_ALL, ArgState::NONE, "欲转换到非常量状态的常量数据")],
    body: |ret, args| {
    let Some(src) = args.first() else {
            value::write_null(ret);
            return;
        };
        let slot = value::copy_slot(src);
        if value::is_array_dt(slot.dt_data_type) {
            let base_dt = value::base_data_type(slot.dt_data_type);
            let elem_size = value::sys_data_type_size(base_dt);
            let src_ary = value::read_array_data_ptr(&slot);
            unsafe {
                let Some(hdr) = value::parse_array_header(src_ary) else {
                    value::write_null(ret);
                    return;
                };
                let (new_ary, new_data) = value::alloc_array_raw(&hdr.dims, elem_size);
                if new_ary.is_null() {
                    value::write_null(ret);
                    return;
                }
                for i in 0..hdr.total_elems {
                    let src_elem = hdr.data_ptr.add(i * elem_size);
                    let dst_elem = new_data.add(i * elem_size);
                    value::clone_array_element(dst_elem, src_elem, base_dt, elem_size);
                }
                value::write_array_raw(ret, base_dt, new_ary);
            }
        } else {
            value::write_mdata_copy(ret, &slot);
        }
    },
}

#[edk::edk_cmd(
    name = "取程序名称", eg = "GetAppName", category = 15, state = OS_WL, reserved = 49, symbol = "krnln_GetAppName", const_name = GET_APP_NAME,
    explain = "返回所指定类型的程序名称. 本命令为编译预处理命令."
)]
pub fn get_app_name(
    #[arg(name = "欲取的程序名称类型", explain = "1:当前语句所处子程序名称; 2:当前语句所处程序集名称; 3:当前语句所处易镜程序的全路径文件名称(注意如果编译时易镜程序没有保存,将为空); 4:当前语句所处程序配置信息中的程序名称;  5:当前语句所处程序配置信息中的作者名称; 6:当前语句所处易镜程序的无路径和后缀文件名称(注意如果编译时易镜程序没有保存,将为空)")] arg1: i32,
) -> String {
    let Ok(exe) = std::env::current_exe() else {
        return String::new();
    };
    match arg1 {
        3 => exe.to_string_lossy().into_owned(),
        4 | 6 => exe
            .file_stem()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_default(),
        _ => String::new(),
    }
}

edk::edk_raw_cmd! {
    const_name: XCHG_VAR, entry_name: xchg_var, name: "交换变量", eg: "XchgVar",
    explain: "快速交换两个变量的内容. 本命令对于文本、字节集、自定义数据类型不会进行值数据拷贝,仅交换其指针值,因此速度要比通过赋值命令间接交换快得多.本命令要求这两个变量的数据类型必须完全一致,为编译预处理命令.",
    category: 15, state: OS_WL, reserved: 50, symbol: "krnln_XchgVar",
    args: [
        edk::edk_arg!("变量1", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量2的变量1"),
        edk::edk_arg!("变量2", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量1的变量2"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FORCE_XCHG_VAR, entry_name: force_xchg_var, name: "强制交换变量", eg: "ForceXchgVar",
    explain: "快速交换两个变量的内容. 本命令对于文本、字节集、自定义数据类型不会进行值数据拷贝,仅交换其指针值,因此速度要比通过赋值命令间接交换快得多.本命令与\"交换变量\"不同的是: 本命令仅要求这两个变量的数据尺寸必须一致,但是不对数据类型进行检查,因此调用方必须确保交换后的变量能正常使用. 用户可以使用本命令进行类似强制类型转换这样的操作. 本命令为编译预处理命令.",
    category: 15, state: OS_WL, reserved: 51, symbol: "krnln_ForceXchgVar",
    args: [
        edk::edk_arg!("变量1", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量2的变量1"),
        edk::edk_arg!("变量2", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "欲将其内容交换到变量1的变量2"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_GET_RUNTIME_DATA_TYPE, entry_name: fn_get_runtime_data_type, name: "取运行时数据类型",
    eg: "GetRuntimeDataType",
    explain: "返回所提供参数的运行时数据类型值. 注意: 如果该数据类型是在除系统核心支持库外的其它支持库中定义的,那么每一次程序启动后该数据类型值可能会发生变化(因为载入程序时重定位操作的原因),不过在程序运行过程中该值是不会变化的.除开此特例外,其它数据的数据类型在任何时候均始终是一个恒定值.",
    category: 15, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnGetRuntimeDataType",
    args: [edk::edk_arg!("欲取其数据类型的数据", SDT_ALL, ArgState::NONE, "欲取其运行时数据类型的数据")],
    body: |ret, args| {
    use crate::runtime::value;
        let dt = args.first().map(|a| value::arg_type(a) as i32).unwrap_or(0);
        value::write_int(ret, dt);
    },
}

edk::edk_raw_cmd! {
    const_name: MACRO_ITEM, entry_name: macro_item, name: "宏", eg: "Macro",
    explain: "在编译程序时,通过提供一系列自定义的常量数据参数来调用系统内置或者外部提供的程序接口,获得其处理结果并将其整合进编译结果中.",
    category: 15, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_ALL,
    reserved: 52, symbol: "krnln_Macro",
    args: [
        edk::edk_arg!("编译插件名称", SDT_TEXT, ArgState::NONE, "提供被安装到易镜系统目录的plugins子目录内的插件名称(不允许包括文件路径和后缀),譬如\"plugin1.dll\"文件,只能填入其\"plugin1\"部分,在载入该插件时系统将自动补齐其强制后缀\".dll\"."),
        edk::edk_arg!("相关常量参数", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "顺序提供被编译插件使用的所有常量参数数据"),
    ],
    noop,
}

edk::edk_raw_cmd! {
    const_name: EDK_KRNLN_CMD_673, entry_name: edk_krnln_cmd_673, name: "类自身", eg: "this",
    explain: "只能在类方法中使用本命令,用作返回存储有指向本对象自身数据指针的变量地址.",
    category: 15, state: OS_WL, ret: SDT_INT, reserved: 53, symbol: "edk_krnln_cmd_673",
    noop,
}

#[edk::edk_cmd(
    name = "取操作系统类别2", eg = "GetSysVer2", category = 15, state = OS_WL, symbol = "krnln_fnGetSysVer2", const_name = FN_GET_SYS_VER2,
    explain = "返回当前操作系统的版本类别。返回值为以下值之一：0、未知； 1、Windows 32S； 2、Windows 9X (包含Win95、Win98、WinME等)； 3、其它Windows NT操作系统(不包括后面列出的)； 4、Linux； 5、Windows 10； 6、Windows Server 2016 Technical Preview； 7、Windows 8.1； 8、Windows Server 2012 R2； 9、Windows 8； 10、Windows Server 2012； 11、Windows 7； 12、Windows Server 2008 R2； 13、Windows Server 2008； 14、Windows Vista"
)]
pub fn fn_get_sys_ver2() -> i32 { crate::runtime::file_io::sys::get_sys_ver2() }

#[edk::edk_cmd(
    name = "取最后错误", eg = "GetLastError", category = 15, state = OS_WL, symbol = "krnln_fnGetLastError", const_name = FN_GET_LAST_ERROR,
    explain = "Windows 返回 GetLastError，Linux 返回当前线程的 errno。"
)]
pub fn fn_get_last_error() -> i32 { crate::runtime::file_io::sys::get_last_error() }

#[edk::edk_cmd(
    name = "取统一文本", eg = "GetUTextBin", category = 15, state = OS_WL, reserved = 54, symbol = "krnln_GetUTextBin", const_name = GET_U_TEXT_BIN,
    explain = "返回所指定文本的Unicode格式字节集"
)]
pub fn get_u_text_bin(
    #[arg(name = "待转换常量文本", explain = "提供将被转换到Unicode字节集的常量文本")] arg1: &str,
    #[arg(name = "转换到宽文本", explain = "本参数如果为真则转换到UTF-16宽字符文本,否则转换为UTF-8文本.本参数如果被省略,则默认值为真.")] arg2: Option<bool>,
    #[arg(name = "添加结束零字符", explain = "本参数如果为真则在文本尾部添加结束零字符,为假则不添加.本参数如果被省略,则默认值为真.")] arg3: Option<bool>,
) -> edk::Bytes {
    let to_utf16 = arg2.unwrap_or(true);
    let add_nul = arg3.unwrap_or(true);
    if to_utf16 {
        let mut out = Vec::with_capacity(arg1.len() * 2 + 2);
        for u in arg1.encode_utf16() {
            out.extend_from_slice(&u.to_le_bytes());
        }
        if add_nul {
            out.extend_from_slice(&[0u8, 0u8]);
        }
        edk::Bytes(out)
    } else {
        let mut out = arg1.as_bytes().to_vec();
        if add_nul {
            out.push(0);
        }
        edk::Bytes(out)
    }
}

#[edk::edk_cmd(
    name = "取统一文本长度", eg = "GetUTextLength", category = 15, state = OS_WL, reserved = 55, symbol = "krnln_GetUTextLength", const_name = GET_U_TEXT_LENGTH,
    explain = "返回所指定文本转换到Unicode格式文本后的字符数目"
)]
pub fn get_u_text_length(
    #[arg(name = "待转换常量文本", explain = "提供将被转换到Unicode字节集的常量文本")] arg1: &str,
    #[arg(name = "转换到宽文本", explain = "本参数如果为真则转换到UTF-16宽字符文本,否则转换为UTF-8文本.本参数如果被省略,则默认值为真.")] arg2: Option<bool>,
) -> i32 {
    if arg2.unwrap_or(true) {
        arg1.encode_utf16().count() as i32
    } else {
        arg1.len() as i32
    }
}

mod fn_run_console_app_m {
    use super::*;
    #[edk::edk_cmd(
        name = "运行控制台程序",
        eg = "RunConsoleApp",
        category = 18,
        state = OS_WL,
        explain = "运行指定的控制台程序(不会打开控制台窗口),返回是否运行成功。Linux 直接执行程序并解析参数中的引号，使用管道时需显式调用 shell。",
        symbol = "krnln_fnRunConsoleApp",
        const_name = CMD
    )]
    pub fn implement(
        #[arg(name = "欲运行的命令行", explain = "提供欲运行控制台程序的命令行文本")] arg1: &str,
        #[arg(name = "标准输出内容存放变量", explain = "控制台程序在运行期间输出到标准输出设备的所有内容将被存放到此变量中。如果参数被省略，默认值为无")] arg2: Option<edk::ByRef<'_, String>>,
        #[arg(name = "错误输出内容存放变量", explain = "控制台程序在运行期间输出到标准错误设备的所有内容将被存放到此变量中。如果参数被省略，默认值为无")] arg3: Option<edk::ByRef<'_, String>>,
        #[arg(name = "返回值存放变量", explain = "控制台程序退出时所提供的返回值将被存放到此变量中。如果参数被省略，默认值为无")] arg4: Option<edk::ByRef<'_, i32>>,
    ) -> bool {
        #[cfg(windows)]
            {
                use core::ffi::c_void;
                use std::thread;
                use crate::runtime::value;

                #[repr(C)]
                struct SecurityAttributes {
                    n_length: u32,
                    lp_security_descriptor: *mut c_void,
                    b_inherit_handle: i32,
                }

                #[repr(C)]
                struct StartupInfoW {
                    cb: u32,
                    lp_reserved: *mut u16,
                    lp_desktop: *mut u16,
                    lp_title: *mut u16,
                    dw_x: u32,
                    dw_y: u32,
                    dw_x_size: u32,
                    dw_y_size: u32,
                    dw_x_count_chars: u32,
                    dw_y_count_chars: u32,
                    dw_fill_attribute: u32,
                    dw_flags: u32,
                    w_show_window: u16,
                    cb_reserved2: u16,
                    lp_reserved2: *mut u8,
                    h_std_input: *mut c_void,
                    h_std_output: *mut c_void,
                    h_std_error: *mut c_void,
                }

                #[repr(C)]
                struct ProcessInformation {
                    h_process: *mut c_void,
                    h_thread: *mut c_void,
                    dw_process_id: u32,
                    dw_thread_id: u32,
                }

                #[link(name = "kernel32")]
                extern "system" {
                    fn CreatePipe(
                        hReadPipe: *mut *mut c_void,
                        hWritePipe: *mut *mut c_void,
                        lpPipeAttributes: *mut SecurityAttributes,
                        nSize: u32,
                    ) -> i32;
                    fn SetHandleInformation(hObject: *mut c_void, dwMask: u32, dwFlags: u32) -> i32;
                    fn CreateProcessW(
                        lpApplicationName: *const u16,
                        lpCommandLine: *mut u16,
                        lpProcessAttributes: *mut c_void,
                        lpThreadAttributes: *mut c_void,
                        bInheritHandles: i32,
                        dwCreationFlags: u32,
                        lpEnvironment: *mut c_void,
                        lpCurrentDirectory: *const u16,
                        lpStartupInfo: *const StartupInfoW,
                        lpProcessInformation: *mut ProcessInformation,
                    ) -> i32;
                    fn ReadFile(
                        hFile: *mut c_void,
                        lpBuffer: *mut u8,
                        nNumberOfBytesToRead: u32,
                        lpNumberOfBytesRead: *mut u32,
                        lpOverlapped: *mut c_void,
                    ) -> i32;
                    fn WaitForSingleObject(hHandle: *mut c_void, dwMilliseconds: u32) -> u32;
                    fn GetExitCodeProcess(hProcess: *mut c_void, lpExitCode: *mut u32) -> i32;
                    fn CloseHandle(hObject: *mut c_void) -> i32;
                }

                const HANDLE_FLAG_INHERIT: u32 = 0x0000_0001;
                const STARTF_USESHOWWINDOW: u32 = 0x0000_0001;
                const STARTF_USESTDHANDLES: u32 = 0x0000_0100;
                const CREATE_NO_WINDOW: u32 = 0x0800_0000;
                const INFINITE: u32 = 0xFFFF_FFFF;

                if arg1.trim().is_empty() {
                    return false;
                }

                let mut sa = SecurityAttributes {
                    n_length: core::mem::size_of::<SecurityAttributes>() as u32,
                    lp_security_descriptor: core::ptr::null_mut(),
                    b_inherit_handle: 1,
                };

                let mut out_r: *mut c_void = core::ptr::null_mut();
                let mut out_w: *mut c_void = core::ptr::null_mut();
                let mut err_r: *mut c_void = core::ptr::null_mut();
                let mut err_w: *mut c_void = core::ptr::null_mut();

                unsafe {
                    if CreatePipe(&mut out_r, &mut out_w, &mut sa, 0) == 0 {
                        return false;
                    }
                    if CreatePipe(&mut err_r, &mut err_w, &mut sa, 0) == 0 {
                        CloseHandle(out_r);
                        CloseHandle(out_w);
                        return false;
                    }
                    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
                    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
                }

                let si = StartupInfoW {
                    cb: core::mem::size_of::<StartupInfoW>() as u32,
                    lp_reserved: core::ptr::null_mut(),
                    lp_desktop: core::ptr::null_mut(),
                    lp_title: core::ptr::null_mut(),
                    dw_x: 0,
                    dw_y: 0,
                    dw_x_size: 0,
                    dw_y_size: 0,
                    dw_x_count_chars: 0,
                    dw_y_count_chars: 0,
                    dw_fill_attribute: 0,
                    dw_flags: STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW,
                    w_show_window: 0,
                    cb_reserved2: 0,
                    lp_reserved2: core::ptr::null_mut(),
                    h_std_input: core::ptr::null_mut(),
                    h_std_output: out_w,
                    h_std_error: err_w,
                };
                let mut pi = ProcessInformation {
                    h_process: core::ptr::null_mut(),
                    h_thread: core::ptr::null_mut(),
                    dw_process_id: 0,
                    dw_thread_id: 0,
                };

                let mut cmd_wide = value::utf8_to_wide_null(arg1);
                let ok = unsafe {
                    CreateProcessW(
                        core::ptr::null(),
                        cmd_wide.as_mut_ptr(),
                        core::ptr::null_mut(),
                        core::ptr::null_mut(),
                        1,
                        CREATE_NO_WINDOW,
                        core::ptr::null_mut(),
                        core::ptr::null(),
                        &si,
                        &mut pi,
                    )
                };

                unsafe {
                    CloseHandle(out_w);
                    CloseHandle(err_w);
                }

                if ok == 0 {
                    unsafe {
                        CloseHandle(out_r);
                        CloseHandle(err_r);
                    }
                    return false;
                }

                let out_raw = out_r as usize;
                let err_raw = err_r as usize;
                let drain_pipe = |h_raw: usize| -> Vec<u8> {
                    let h = h_raw as *mut c_void;
                    let mut data = Vec::new();
                    let mut chunk = [0u8; 4096];
                    loop {
                        let mut got: u32 = 0;
                        let r = unsafe {
                            ReadFile(
                                h,
                                chunk.as_mut_ptr(),
                                chunk.len() as u32,
                                &mut got,
                                core::ptr::null_mut(),
                            )
                        };
                        if r == 0 || got == 0 {
                            break;
                        }
                        data.extend_from_slice(&chunk[..got as usize]);
                    }
                    unsafe { CloseHandle(h) };
                    data
                };

                let t_out = thread::spawn(move || drain_pipe(out_raw));
                let t_err = thread::spawn(move || drain_pipe(err_raw));

                let mut exit_code: u32 = u32::MAX;
                unsafe {
                    WaitForSingleObject(pi.h_process, INFINITE);
                    GetExitCodeProcess(pi.h_process, &mut exit_code);
                    CloseHandle(pi.h_thread);
                    CloseHandle(pi.h_process);
                }

                let out_bytes = t_out.join().unwrap_or_default();
                let err_bytes = t_err.join().unwrap_or_default();

                if let Some(ref br) = arg2 {
                    br.set(String::from_utf8_lossy(&out_bytes).into_owned());
                }
                if let Some(ref br) = arg3 {
                    br.set(String::from_utf8_lossy(&err_bytes).into_owned());
                }
                if let Some(ref br) = arg4 {
                    br.set(exit_code as i32);
                }
                true
            }
            #[cfg(target_os = "linux")]
            {
                use std::os::unix::process::ExitStatusExt;
                use std::process::Stdio;
                let Some(mut cmd) = crate::runtime::file_io::linux::command(arg1) else { return false };
                if arg2.is_none() { cmd.stdout(Stdio::null()); }
                if arg3.is_none() { cmd.stderr(Stdio::null()); }
                let Ok(output) = cmd.output() else { return false };
                if let Some(out) = arg2 {
                    out.set(String::from_utf8_lossy(&output.stdout).into_owned());
                }
                if let Some(err) = arg3 {
                    err.set(String::from_utf8_lossy(&output.stderr).into_owned());
                }
                if let Some(code) = arg4 {
                    code.set(output.status.code().unwrap_or_else(|| 128 + output.status.signal().unwrap_or(0)));
                }
                true
            }
            #[cfg(not(any(windows, target_os = "linux")))]
            {
                let _ = (arg1, arg2, arg3, arg4);
                false
            }
    }
}
pub use fn_run_console_app_m::CMD as FN_RUN_CONSOLE_APP;
pub use fn_run_console_app_m::implement as fn_run_console_app;

#[edk::edk_cmd(
    name = "取核心库版本", eg = "GetKrnlLibVer", category = 18, state = OS_WL, symbol = "krnln_fnGetKrnlLibVer", const_name = FN_GET_KRNL_LIB_VER,
    explain = "返回核心库的当前版本号"
)]
pub fn fn_get_krnl_lib_ver() -> f64 {
    if cfg!(feature = "ert") { 1.0 } else { 5.7 }
}

edk::edk_raw_cmd! {
    const_name: IS_COND_MACRO_DEFINED, entry_name: is_cond_macro_defined, name: "条件宏是否存在", eg: "IsCondMacroDefined",
    explain: "  返回所指定的编译条件宏是否已经被定义.\r\n  编译条件宏在\"程序->配置->编译条件\"菜单功能中设置,所有在当前被激活编译条件中存在的条件宏均认为被定义.如果当前为编译调试版,则名称为\"_DEBUG\"和\"_调试\"的条件宏被固定认为已定义.\r\n  由于类似\"如果\"/\"如果真\"/\"判断\"之类命令的条件参数值为假时,其整个下属分支均不会被编译到目的代码中,所以将其结合本命令使用,可以支持代码语句块的条件编译.\r\n  注意最好不要在易模块中使用本命令,因为本命令所检测的条件宏不会被传递到使用了该易模块的程序中.\r\n  在所有各类程序对象(如程序集/子程序/窗口/自定义数据类型/全局变量/DLL命令/常量/资源/窗口组件/局部变量等)的注释文本首部均可以插入一或多个顺序排列的条件宏表达式来指定其是否在编译当前程序时被处理(条件宏表达式后可以跟随正常的注释文本),只有在其注释首部指定的所有条件宏表达式均返回真时该程序对象才会被编译,否则将被跳过. 此机制在编译易程序/易模块/易包时均有效.\r\n  注释首部的条件宏表达式的语法格式为:\r\n    $([!]条件宏名, ...)\r\n  条件宏表达式为以\"$\"开头的以小括号括住的用逗号字符分隔的一或多个条件宏名(不区分大小写)组成,如果其中任何一个条件宏名在当前被激活编译条件中存在,则该条件宏表达式返回真,否则返回假. 可以选择在条件宏名前加入一个\"!\"感叹号字符,此时当该条件宏在当前被激活编译条件中不存在时才返回真.",
    category: 18, state: OS_WL, ret: SDT_BOOL, reserved: 56, symbol: "krnln_IsCondMacroDefined",
    args: [edk::edk_arg!("所欲检测的条件宏名", SDT_TEXT, ArgState::NONE, "提供欲检测其是否已经被定义的条件宏名")],
    noop,
}

edk::edk_raw_cmd! {
    const_name: FN_STDOUT_LINE, entry_name: fn_stdout_line, name: "标准输出行", eg: "fputsln",
    explain: "在标准输出设备上输出指定的内容并自动在末尾换行；如果省略所有参数则输出一个空行，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnStdoutLine",
    args: [edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::OPTIONAL, "本参数可以为文本、数值、逻辑值、日期时间或 JSON，可追加任意多项直接拼接；如果省略则输出一个空行")],
    body: |ret, args| {
    value::write_null(ret);
        write_console_stream(false, args, true);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_STDERR_LINE, entry_name: fn_stderr_line, name: "标准错误行", eg: "ferrln",
    explain: "在标准错误设备上输出指定的内容并自动在末尾换行；如果省略所有参数则输出一个空行，注意本命令只能在控制台程序中使用",
    category: 22, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()),
    symbol: "krnln_fnStderrLine",
    args: [edk::edk_arg!("欲输出内容", SDT_ALL, ArgState::OPTIONAL, "本参数可以为文本、数值、逻辑值、日期时间或 JSON，可追加任意多项直接拼接；如果省略则输出一个空行")],
    body: |ret, args| {
    value::write_null(ret);
        write_console_stream(true, args, true);
    },
}

fn emit_debug_line(line: &str) {
    let mut buf = String::with_capacity(line.len() + 1);
    buf.push_str(line);
    buf.push('\n');
    let _ = std::io::stderr().write_all(buf.as_bytes());
    let _ = std::io::stderr().flush();
    #[cfg(windows)]
    {
        // EasyLens 调试窗口程序时启用 stderr 管道接收完整调试输出并设置该标记，
        // 此时跳过 OutputDebugStringW，避免同一条日志被管道和调试事件各采集一遍。
        static SUPPRESS_ODS: std::sync::OnceLock<bool> = std::sync::OnceLock::new();
        let suppress_ods = *SUPPRESS_ODS.get_or_init(|| {
            std::env::var_os("EASYLENS_DEBUG_STDERR_PIPE").is_some_and(|v| v == "1")
        });
        if !suppress_ods {
            #[link(name = "kernel32")]
            extern "system" {
                fn OutputDebugStringW(lpOutputString: *const u16);
            }
            let w = value::utf8_to_wide_null(&buf);
            unsafe { OutputDebugStringW(w.as_ptr()) };
        }
    }
}

pub(crate) fn alloc_runtime_mem(size: usize, zero_fill: bool) -> usize {
    if size == 0 {
        return 0;
    }
    let ptr = if edk::host::get_notify_sys().is_some() {
        edk::host::notify(NotifySys::NRS_MALLOC, size, 1)
    } else {
        let Ok(sz32) = u32::try_from(size) else {
            return 0;
        };
        crate::runtime::core_app::krnl_malloc_no_check(sz32) as usize
    };
    if ptr == 0 {
        return 0;
    }
    if zero_fill {
        unsafe { ptr::write_bytes(ptr as *mut u8, 0, size) };
    }
    ptr
}

pub(crate) fn free_runtime_mem(addr: usize) {
    if addr == 0 {
        return;
    }
    if edk::host::get_notify_sys().is_some() {
        let _ = edk::host::notify(NotifySys::NRS_MFREE, addr, 0);
    } else {
        crate::runtime::core_app::krnl_free(addr as *mut core::ffi::c_void);
    }
}

edk::edk_raw_cmd! {
    const_name: FN_ALLOC_MEM, entry_name: fn_alloc_mem, name: "申请内存", eg: "AllocMem",
    explain: "向运行时系统申请指定大小的内存区域。执行成功返回申请到的内存首地址，失败返回 0。由本命令申请的内存必须通过“释放内存”命令释放。",
    category: 18, state: OS_WL, ret: SDT_INT_PTR, level: CommandLevel::HIGH, symbol: "krnln_fnAllocMem",
    args: [
        edk::edk_arg!("欲申请的内存字节数", SDT_INT, ArgState::NONE, "指定欲申请的内存字节数，必须大于 0"),
        edk::edk_arg!("是否清零", SDT_BOOL, ArgState::OPTIONAL, "如果本参数为“真”，则将申请到的内存区域全部以 0 填充。如果省略本参数，默认为“假”。"),
    ],
    fn: fn_alloc_mem_impl,
}

fn fn_alloc_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let size = value::arg_i32(args, 0, 0);
    if size <= 0 {
        value::write_intptr(ret, 0);
        return;
    }
    let zero_fill = value::arg_bool(args, 1, false);
    let addr = alloc_runtime_mem(size as usize, zero_fill);
    value::write_intptr(ret, addr as isize);
}

edk::edk_raw_cmd! {
    const_name: FN_FREE_MEM, entry_name: fn_free_mem, name: "释放内存", eg: "FreeMem",
    explain: "释放由“申请内存”或“文本拷贝到指针”所获取的内存区域。内存区域被释放后，不允许再进行读写操作。",
    category: 18, state: OS_WL, ret: SDT_NULL, level: CommandLevel::HIGH, symbol: "krnln_fnFreeMem",
    args: [
        edk::edk_arg!("欲释放的内存地址", SDT_INT_PTR, ArgState::NONE, "本参数应当是“申请内存”或“文本拷贝到指针”命令的返回值。"),
    ],
    fn: fn_free_mem_impl,
}

fn fn_free_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let addr = crate::commands::ert_bin::read_ptr_arg(args, 0);
    free_runtime_mem(addr);
}

fn format_trace_float(v: f64) -> String {
    if v.is_finite() {
        format!("{v:.6}")
    } else {
        value::double_to_text(v)
    }
}

fn append_trace_bin(out: &mut String, bytes: &[u8]) {
    use core::fmt::Write as _;
    out.push_str("字节集:");
    let _ = write!(out, "{}{{", bytes.len());
    for (i, &b) in bytes.iter().enumerate() {
        if i > 0 {
            out.push(',');
        }
        let _ = write!(out, "{b}");
    }
    out.push('}');
}

fn append_trace_scalar(out: &mut String, slot: &MDataInf) {
    use core::fmt::Write as _;
    let val = slot.value;
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => {
                let _ = write!(out, "{}", val.byte_val);
            }
            SDT_SHORT => {
                let _ = write!(out, "{}", val.short_val);
            }
            SDT_INT => {
                let _ = write!(out, "{}", val.int_val);
            }
            SDT_INT64 => {
                let _ = write!(out, "{}", val.int64_val);
            }
            SDT_UINT16 => {
                let _ = write!(out, "{}", val.uint16_val);
            }
            SDT_UINT32 => {
                let _ = write!(out, "{}", val.uint_val);
            }
            SDT_UINT64 => {
                let _ = write!(out, "{}", val.uint64_val);
            }
            SDT_INT_PTR => {
                let _ = write!(out, "{}", val.intptr_val);
            }
            SDT_PTR => {
                let _ = write!(out, "{}", val.uintptr_val);
            }
            SDT_FLOAT => out.push_str(&format_trace_float(val.float_val as f64)),
            SDT_DOUBLE => out.push_str(&format_trace_float(val.double_val)),
            SDT_BOOL => out.push_str(if val.bool_val != 0 { "真" } else { "假" }),
            SDT_DATE_TIME => {
                out.push('[');
                out.push_str(&datetime::format_datetime_utf8(val.date_val, 1));
                out.push(']');
            }
            SDT_TEXT => {
                out.push('“');
                out.push_str(&value::read_text_lossy(slot));
                out.push('”');
            }
            SDT_BIN => append_trace_bin(out, value::read_bytes(slot)),
            SDT_SUB_PTR => {
                let _ = write!(out, "(子程序地址:{})", val.sub_code_adr as isize);
            }
            SDT_NULL => out.push_str("(空)"),
            JSON_DATA_TYPE | 52 => {
                out.push_str(&crate::runtime::json::format_compound_json(val.compound_data));
            }
            _ => out.push_str("(?未知?)"),
        }
    }
}

unsafe fn append_trace_array_elem(out: &mut String, elem_dt: DataType, data: *const u8, index: usize) {
    use core::fmt::Write as _;
    match elem_dt {
        SDT_BYTE => {
            let v = ptr::read_unaligned(data.add(index));
            let _ = write!(out, "{v}");
        }
        SDT_SHORT => {
            let v = ptr::read_unaligned((data as *const i16).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT => {
            let v = ptr::read_unaligned((data as *const i32).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT64 => {
            let v = ptr::read_unaligned((data as *const i64).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT16 => {
            let v = ptr::read_unaligned((data as *const u16).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT32 => {
            let v = ptr::read_unaligned((data as *const u32).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT64 => {
            let v = ptr::read_unaligned((data as *const u64).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT_PTR => {
            let v = ptr::read_unaligned((data as *const isize).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_PTR => {
            let v = ptr::read_unaligned((data as *const usize).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_FLOAT => {
            let v = ptr::read_unaligned((data as *const f32).add(index));
            out.push_str(&format_trace_float(v as f64));
        }
        SDT_DOUBLE => {
            let v = ptr::read_unaligned((data as *const f64).add(index));
            out.push_str(&format_trace_float(v));
        }
        SDT_BOOL => {
            let v = ptr::read_unaligned((data as *const i32).add(index));
            out.push_str(if v != 0 { "真" } else { "假" });
        }
        SDT_DATE_TIME => {
            let v = ptr::read_unaligned((data as *const f64).add(index));
            out.push('[');
            out.push_str(&datetime::format_datetime_utf8(v, 1));
            out.push(']');
        }
        SDT_TEXT => {
            let p = ptr::read_unaligned((data as *const *const c_char).add(index));
            out.push('“');
            if !p.is_null() {
                out.push_str(&core::ffi::CStr::from_ptr(p).to_string_lossy());
            }
            out.push('”');
        }
        SDT_BIN => {
            let p = ptr::read_unaligned((data as *const *const Byte).add(index));
            append_trace_bin(out, edk::marshal::bin_to_slice(p));
        }
        SDT_SUB_PTR => {
            let addr = ptr::read_unaligned((data as *const usize).add(index));
            let _ = write!(out, "(子程序地址:{})", addr as isize);
        }
        SDT_NULL => out.push_str("(空)"),
        _ => out.push_str("(?未知?)"),
    }
}

fn append_trace_array(out: &mut String, slot: &MDataInf) {
    use core::fmt::Write as _;
    out.push_str("数组:");
    let ary_ptr = value::read_array_data_ptr(slot);
    let Some(hdr) = (unsafe { value::parse_array_header(ary_ptr) }) else {
        out.push_str("0{}");
        return;
    };
    for (d, &len) in hdr.dims.iter().enumerate() {
        if d > 0 {
            out.push('*');
        }
        let _ = write!(out, "{len}");
    }
    out.push('{');
    let elem_dt = value::base_data_type(slot.dt_data_type);
    for i in 0..hdr.total_elems {
        if i > 0 {
            out.push(',');
        }
        unsafe {
            append_trace_array_elem(out, elem_dt, hdr.data_ptr, i);
        }
    }
    out.push('}');
}

pub(crate) fn format_trace_line(args: &[MDataInf]) -> String {
    let mut out = String::from("* ");
    for (i, arg) in args.iter().enumerate() {
        if i > 0 {
            out.push_str(" | ");
        }
        let slot = value::copy_slot(arg);
        if value::is_array_dt(slot.dt_data_type) {
            append_trace_array(&mut out, &slot);
        } else {
            append_trace_scalar(&mut out, &slot);
        }
    }
    out
}

edk::edk_raw_cmd! {
    const_name: FN_TRACE, entry_name: fn_trace, name: "调试输出", eg: "Trace",
    explain: "向调试输出窗口输出一行调试文本，可接受任意多个基本类型参数及数组，各参数之间以“ | ”间隔。",
    category: 17,
    state: CommandState(
        OS_WL.raw()
            | CommandState::DISABLED_IN_RELEASE.raw()
            | CommandState::ALLOW_APPEND_NEW_ARG.raw()
    ),
    ret: SDT_NULL,
    level: CommandLevel::SIMPLE,
    symbol: "krnln_fnTrace",
    args: [
        edk::edk_arg!(
            "欲输出值",
            SDT_ALL,
            ArgState(ArgState::DEFAULT_VALUE_EMPTY.raw() | ArgState::RECEIVE_ALL_TYPE.raw()),
            "对于非“文本型”参数，将自动转换为文本。本参数可接受任意基本类型及数组。"
        ),
    ],
    fn: fn_trace_impl,
}

fn fn_trace_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let line = format_trace_line(args);
    emit_debug_line(&line);
}

pub(crate) fn is_verify_zero_value(arg: &MDataInf) -> bool {
    let slot = value::copy_slot(arg);
    if value::is_array_dt(slot.dt_data_type) {
        return unsafe {
            value::parse_array_header(slot.value.ary_data)
                .map_or(0, |h| h.total_elems)
                == 0
        };
    }
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => slot.value.byte_val == 0,
            SDT_SHORT => slot.value.short_val == 0,
            SDT_INT => slot.value.int_val == 0,
            SDT_INT64 => slot.value.int64_val == 0,
            SDT_UINT16 => slot.value.uint16_val == 0,
            SDT_UINT32 => slot.value.uint_val == 0,
            SDT_UINT64 => slot.value.uint64_val == 0,
            SDT_INT_PTR => slot.value.intptr_val == 0,
            SDT_PTR => slot.value.uintptr_val == 0,
            SDT_FLOAT => (slot.value.float_val as f64).abs() < 0.00001,
            SDT_DOUBLE => slot.value.double_val.abs() < 0.00001,
            SDT_DATE_TIME => slot.value.date_val.abs() < 0.00001,
            SDT_BOOL => slot.value.bool_val == 0,
            SDT_TEXT => slot.value.text_ptr.is_null() || *slot.value.text_ptr == 0,
            SDT_BIN => value::read_bytes(&slot).is_empty(),
            SDT_SUB_PTR => slot.value.sub_code_adr == 0,
            SDT_NULL | _ => false,
        }
    }
}

fn trigger_verify_failure() {
    const MSG: &str = "* 执行“检查”命令时不能满足检查条件 *";
    emit_debug_line(MSG);
    #[cfg(windows)]
    {
        #[link(name = "kernel32")]
        extern "system" {
            fn IsDebuggerPresent() -> i32;
            fn DebugBreak();
        }
        unsafe {
            if IsDebuggerPresent() != 0 {
                DebugBreak();
            }
        }
    }
    #[cfg(not(windows))]
    {
        edk::host::report_error(MSG);
    }
}

edk::edk_raw_cmd! {
    const_name: FN_VERIFY, entry_name: fn_verify, name: "验证", eg: "Verify",
    explain: "在调试版中验证参数值是否为“零值”，如果是“零值”则暂停并警示；在发布版中仍会计算参数表达式但忽略检查。",
    category: 17,
    state: CommandState(OS_WL.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw()),
    ret: SDT_NULL,
    level: CommandLevel::SIMPLE,
    symbol: "krnln_fnVerify",
    args: [
        edk::edk_arg!(
            "欲检查值",
            SDT_ALL,
            ArgState(ArgState::DEFAULT_VALUE_EMPTY.raw() | ArgState::RECEIVE_ALL_TYPE.raw()),
            "可以为普通数值、变量、命令/方法调用等。即使在非调试版本中，参数表达式也会被正常求值。"
        ),
    ],
    fn: fn_verify_impl,
}

fn fn_verify_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    if args.is_empty() {
        return;
    }
    let failed = args.iter().any(is_verify_zero_value);
    if !failed {
        return;
    }
    if edk::host::notify(NotifySys::NRS_GET_PRG_TYPE, 0, 0)
        == ProgramType::DEBUG_RUN_VER.raw() as usize
    {
        trigger_verify_failure();
    }
}

#[edk::edk_cmd(
    name = "延迟", eg = "Delay", category = 15, state = OS_WL, symbol = "krnln_fnDelay", const_name = FN_DELAY,
    explain = "延迟一段时间，然后继续执行后面的程序代码。与“延时()”命令不同的是，本命令在等待期间允许处理系统及界面事件。"
)]
pub fn fn_delay(
    #[arg(name = "等待时间", explain = "单位为毫秒。提示：1000毫秒等于1秒。")] arg1: i32,
) {
    if arg1 <= 0 {
        return;
    }
    let deadline = std::time::Instant::now() + std::time::Duration::from_millis(arg1 as u64);
    let max_slice = std::time::Duration::from_millis(10);
    loop {
        let _ = edk::host::notify(NotifySys::NRS_DO_EVENTS, 0, 0);
        let now = std::time::Instant::now();
        if now >= deadline {
            break;
        }
        let remaining = deadline.saturating_duration_since(now);
        std::thread::sleep(remaining.min(max_slice));
    }
}

edk::edk_raw_cmd! {
    const_name: FN_READ_MEM, entry_name: fn_read_mem, name: "读自内存", eg: "ReadMem",
    explain: "从指定的内存区域读取数据到目标变量或数组中（支持基本类型、字节数组、字节集以及自定义数据类型结构体及其数组）。成功返回真，失败返回假。注意调用本命令前一定要确保所提供的内存区域真实有效。",
    category: 18, state: OS_WL, ret: SDT_BOOL, reserved: 72, level: CommandLevel::HIGH,
    symbol: "krnln_fnReadMem",
    args: [
        edk::edk_arg!("内存区域指针", SDT_INT_PTR, ArgState::NONE, "本参数提供欲读取内存区域首地址的指针值"),
        edk::edk_arg!("目标变量", SDT_ALL, ArgState::RECEIVE_VAR_OR_ARRAY, "本参数提供用于接收所读入数据的变量或数组变量"),
        edk::edk_arg!("内存区域尺寸", SDT_INT, ArgState::OPTIONAL, "本参数提供该内存区域的有效尺寸，读取长度不会超过此尺寸值。参数值如果为 -1 ，则表示此内存区域尺寸不受限制。如果本参数被省略，则默认值为 -1", -1),
    ],
    fn: fn_read_mem_impl,
}

fn fn_read_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 2 {
        value::write_bool(ret, false);
        return;
    }
    let src_addr = crate::commands::ert_bin::read_ptr_arg(args, 0);
    if src_addr == 0 {
        value::write_bool(ret, false);
        return;
    }
    let cap = value::arg_i32(args, 2, -1);
    if cap == 0 || cap < -1 {
        value::write_bool(ret, false);
        return;
    }

    let slot1 = value::copy_slot(&args[1]);
    let is_ary = value::is_array_dt(slot1.dt_data_type);
    let dt = value::base_data_type(slot1.dt_data_type);
    let src = src_addr as *const u8;

    let ok = unsafe {
        if is_ary {
            if dt != SDT_BYTE {
                false
            } else {
                let ary_ptr = value::read_var_array_ptr(&slot1);
                if let Some(hdr) = value::parse_array_header(ary_ptr) {
                    let copy_len = if cap > 0 {
                        hdr.total_elems.min(cap as usize)
                    } else {
                        hdr.total_elems
                    };
                    if copy_len > 0 {
                        ptr::copy(src, hdr.data_ptr, copy_len);
                    }
                    true
                } else {
                    false
                }
            }
        } else if dt == SDT_BIN {
            if cap <= 0 {
                false
            } else {
                let pp = slot1.value.pp_bin;
                if pp.is_null() {
                    false
                } else {
                    let bytes = core::slice::from_raw_parts(src, cap as usize);
                    let cloned = edk::host::clone_bin(bytes);
                    if cloned.is_null() {
                        false
                    } else {
                        if !(*pp).is_null() {
                            edk::host::free(*pp as *mut core::ffi::c_void);
                        }
                        *pp = cloned;
                        true
                    }
                }
            }
        } else {
            let sz = value::sys_primitive_byte_size(dt);
            if sz == 0 {
                false
            } else {
                let dst = slot1.value.uintptr_val as *mut u8;
                if dst.is_null() {
                    false
                } else {
                    let copy_len = if cap > 0 { sz.min(cap as usize) } else { sz };
                    if copy_len < sz {
                        ptr::write_bytes(dst, 0, sz);
                    }
                    ptr::copy(src, dst, copy_len);
                    true
                }
            }
        }
    };
    value::write_bool(ret, ok);
}

#[cfg(test)]
mod tests_fnfputs {
    use super::*;

    #[test]
    fn format_console_line_handles_empty_null_and_multi_args() {
        assert_eq!(format_console_args(&[], true), "\n");
        let empty_opt = MDataInf {
            value: MDataValue { int_val: 0 },
            dt_data_type: SDT_NULL,
        };
        assert_eq!(format_console_args(&[empty_opt], true), "\n");

        let c_hi = std::ffi::CString::new("count=").unwrap();
        let a0 = MDataInf {
            value: MDataValue { text_ptr: c_hi.as_ptr() as *mut _ },
            dt_data_type: SDT_TEXT,
        };
        let a1 = MDataInf {
            value: MDataValue { int_val: 42 },
            dt_data_type: SDT_INT,
        };
        let a2 = MDataInf {
            value: MDataValue { bool_val: 1 },
            dt_data_type: SDT_BOOL,
        };
        assert_eq!(format_console_args(&[a0, a1, a2], true), "count=42真\n");
    }
}

#[cfg(all(test, windows))]
mod tests_fnfgets {
    use super::win_stdin::decode_line_bytes;

    #[test]
    fn decode_utf8_and_gbk_pipe_lines() {
        assert_eq!(decode_line_bytes("HELLO_中文_2026".as_bytes()), "HELLO_中文_2026");
        // GBK bytes for "中文" = [0xD6, 0xD0, 0xCE, 0xC4]
        let gbk = b"LINE1_\xD6\xD0\xCE\xC4";
        assert_eq!(decode_line_bytes(gbk), "LINE1_中文");
    }
}

#[cfg(test)]
mod tests_spec_mem_commands {
    use super::*;
    use core::ffi::{c_void, CStr};
    use core::sync::atomic::{AtomicUsize, Ordering};
    use std::alloc::{alloc, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    static DO_EVENTS_COUNT: AtomicUsize = AtomicUsize::new(0);

    fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
        static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
        MAP.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc(layout);
                if !ptr.is_null() {
                    // Fill with non-zero pattern to verify zero_fill behavior explicitly.
                    ptr::write_bytes(ptr, 0xA5, sz);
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
            NotifySys::NRS_DO_EVENTS => {
                DO_EVENTS_COUNT.fetch_add(1, Ordering::SeqCst);
                0
            }
            NotifySys::NRS_GET_PRG_TYPE => ProgramType::RELEASE_RUN_VER.raw() as usize,
            _ => 0,
        }
    }

    fn call_entry(entry: &edk::CmdEntry, args: &mut [MDataInf]) -> MDataInf {
        let mut ret = MDataInf::zeroed();
        unsafe {
            (entry.func)(&mut ret, args.len() as i32, args.as_mut_ptr());
        }
        ret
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
        m.value.bool_val = i32::from(v);
        m
    }

    fn mk_intptr(v: usize) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT_PTR;
        m.value.intptr_val = v as isize;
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
    fn alloc_and_free_mem_zero_fill_and_cleanup() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        // Non-positive sizes return 0 without allocating.
        let r0 = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(0)]);
        assert_eq!(unsafe { r0.value.intptr_val }, 0);
        let rneg = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(-16), mk_bool(true)]);
        assert_eq!(unsafe { rneg.value.intptr_val }, 0);
        assert!(alloc_map().lock().unwrap().is_empty());

        // Zero-filled allocation zeroes mock 0xA5 fill bytes.
        let r1 = call_entry(&FN_ALLOC_MEM, &mut [mk_i32(32), mk_bool(true)]);
        let p1 = unsafe { r1.value.intptr_val } as usize;
        assert_ne!(p1, 0);
        let slice = unsafe { core::slice::from_raw_parts(p1 as *const u8, 32) };
        assert!(slice.iter().all(|&b| b == 0));

        // Free returns block cleanly; freeing 0 is a no-op.
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p1)]);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(0)]);
        assert!(alloc_map().lock().unwrap().is_empty());

        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn copy_text_to_ptr_and_pstr_roundtrip_all_encodings() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        let mut buf = Vec::new();

        // 1. UTF-8 (omitted + explicit 0)
        let utf8_sample = "Hello 世界 🦀";
        let p_utf8 = unsafe {
            call_entry(&crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR, &mut [mk_text(&mut buf, utf8_sample)])
                .value
                .intptr_val as usize
        };
        assert_ne!(p_utf8, 0);
        let r_default = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_utf8)]);
        assert_eq!(value::read_text_lossy(&r_default), utf8_sample);
        edk::host::free(unsafe { r_default.value.text_ptr } as *mut c_void);

        let r_explicit = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_utf8), mk_i32(0)]);
        assert_eq!(value::read_text_lossy(&r_explicit), utf8_sample);
        edk::host::free(unsafe { r_explicit.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_utf8)]);

        // 2. UTF-16LE (encoding = 1), including surrogate pair emoji
        let p_u16 = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, utf8_sample), mk_i32(1)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_u16, 0);
        let expected_u16: Vec<u16> = utf8_sample.encode_utf16().chain(core::iter::once(0)).collect();
        let actual_u16 = unsafe { core::slice::from_raw_parts(p_u16 as *const u16, expected_u16.len()) };
        assert_eq!(actual_u16, expected_u16.as_slice());
        let r_u16 = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_u16), mk_i32(1)]);
        assert_eq!(value::read_text_lossy(&r_u16), utf8_sample);
        edk::host::free(unsafe { r_u16.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_u16)]);

        // Unaligned UTF-16LE pointer read
        let mut unaligned = vec![0xFFu8];
        for u in "中文A".encode_utf16().chain(core::iter::once(0u16)) {
            unaligned.extend_from_slice(&u.to_le_bytes());
        }
        let r_unaligned = call_entry(
            &crate::commands::ert_bin::FNPSTR,
            &mut [mk_intptr(unsafe { unaligned.as_ptr().add(1) } as usize), mk_i32(1)],
        );
        assert_eq!(value::read_text_lossy(&r_unaligned), "中文A");
        edk::host::free(unsafe { r_unaligned.value.text_ptr } as *mut c_void);

        // 3. GBK (encoding = 2)
        let p_gbk = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, "中文"), mk_i32(2)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_gbk, 0);
        let gbk_bytes = unsafe { CStr::from_ptr(p_gbk as *const c_char).to_bytes() };
        assert_eq!(gbk_bytes, &[0xD6, 0xD0, 0xCE, 0xC4]);
        let r_gbk = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_gbk), mk_i32(2)]);
        assert_eq!(value::read_text_lossy(&r_gbk), "中文");
        edk::host::free(unsafe { r_gbk.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_gbk)]);

        // 4. ANSI (encoding = 3)
        let p_ansi = unsafe {
            call_entry(
                &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                &mut [mk_text(&mut buf, "ANSI_ABC"), mk_i32(3)],
            )
            .value
            .intptr_val as usize
        };
        assert_ne!(p_ansi, 0);
        let r_ansi = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_ansi), mk_i32(3)]);
        assert_eq!(value::read_text_lossy(&r_ansi), "ANSI_ABC");
        edk::host::free(unsafe { r_ansi.value.text_ptr } as *mut c_void);
        call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_ansi)]);

        // 5. Empty string + null pointer safety
        for enc in [0, 1, 2, 3] {
            let p_empty = unsafe {
                call_entry(
                    &crate::commands::ert_bin::FN_COPY_TEXT_TO_PTR,
                    &mut [mk_text(&mut buf, ""), mk_i32(enc)],
                )
                .value
                .intptr_val as usize
            };
            assert_ne!(p_empty, 0);
            let r_e = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(p_empty), mk_i32(enc)]);
            assert_eq!(value::read_text_lossy(&r_e), "");
            edk::host::free(unsafe { r_e.value.text_ptr } as *mut c_void);
            call_entry(&FN_FREE_MEM, &mut [mk_intptr(p_empty)]);

            let r_null = call_entry(&crate::commands::ert_bin::FNPSTR, &mut [mk_intptr(0), mk_i32(enc)]);
            assert_eq!(value::read_text_lossy(&r_null), "");
            edk::host::free(unsafe { r_null.value.text_ptr } as *mut c_void);
        }

        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn read_mem_fallback_handles_scalars_bins_byte_arrays_and_errors() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        // 1. Scalar i32 full read and clamped read
        let src_val: u32 = 0x1234_5678;
        let mut dst_i32: i32 = -1;
        let mut dst_var = MDataInf::zeroed();
        dst_var.dt_data_type = SDT_INT;
        dst_var.value.p_int = &mut dst_i32;

        let ok = call_entry(
            &FN_READ_MEM,
            &mut [mk_intptr((&src_val as *const u32) as usize), dst_var],
        );
        assert_eq!(unsafe { ok.value.bool_val }, 1);
        assert_eq!(dst_i32 as u32, 0x1234_5678);

        // Clamped 2-byte read zeroes upper bytes first.
        dst_i32 = -1;
        let ok2 = call_entry(
            &FN_READ_MEM,
            &mut [mk_intptr((&src_val as *const u32) as usize), dst_var, mk_i32(2)],
        );
        assert_eq!(unsafe { ok2.value.bool_val }, 1);
        let mut expected_bytes = [0u8; 4];
        expected_bytes[..2].copy_from_slice(&src_val.to_ne_bytes()[..2]);
        assert_eq!(dst_i32, i32::from_ne_bytes(expected_bytes));

        // 2. Scalar f64 and SDT_INT_PTR
        let src_f64: f64 = 3.25;
        let mut dst_f64: f64 = 0.0;
        let mut dst_f64_var = MDataInf::zeroed();
        dst_f64_var.dt_data_type = SDT_DOUBLE;
        dst_f64_var.value.p_double = &mut dst_f64;
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr((&src_f64 as *const f64) as usize), dst_f64_var])
                    .value
                    .bool_val
            },
            1
        );
        assert_eq!(dst_f64, 3.25);

        // 3. SDT_BIN var target (requires cap > 0, frees old bin)
        let raw_payload = [0xDEu8, 0xAD, 0xBE, 0xEF, 0x42];
        let mut bin_ptr: *mut Byte = edk::host::clone_bin(&[1, 2]);
        let mut dst_bin_var = MDataInf::zeroed();
        dst_bin_var.dt_data_type = SDT_BIN;
        dst_bin_var.value.pp_bin = &mut bin_ptr;

        // Without positive cap -> false (existing bin preserved)
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_bin_var])
                    .value
                    .bool_val
            },
            0
        );
        assert_eq!(unsafe { edk::marshal::bin_to_slice(bin_ptr) }, &[1, 2]);

        // With cap = 5 -> true (replaces old bin cleanly)
        assert_eq!(
            unsafe {
                call_entry(
                    &FN_READ_MEM,
                    &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_bin_var, mk_i32(5)],
                )
                .value
                .bool_val
            },
            1
        );
        assert_eq!(unsafe { edk::marshal::bin_to_slice(bin_ptr) }, &raw_payload);
        edk::host::free(bin_ptr as *mut c_void);

        // 4. SDT_BYTE array target
        let (mut ary_ptr, ary_data) = value::alloc_array_raw(&[6], 1);
        let mut dst_ary_var = MDataInf::zeroed();
        dst_ary_var.dt_data_type = SDT_BYTE | DT_IS_ARY;
        dst_ary_var.value.pp_ary_data = &mut ary_ptr;
        assert_eq!(
            unsafe {
                call_entry(
                    &FN_READ_MEM,
                    &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_ary_var, mk_i32(4)],
                )
                .value
                .bool_val
            },
            1
        );
        let got_ary = unsafe { core::slice::from_raw_parts(ary_data, 6) };
        assert_eq!(got_ary, &[0xDE, 0xAD, 0xBE, 0xEF, 0, 0]);
        edk::host::free(ary_ptr);

        // 5. Error cases: null src, cap=0, cap=-2, unsupported target
        assert_eq!(unsafe { call_entry(&FN_READ_MEM, &mut [mk_intptr(0), dst_var]).value.bool_val }, 0);
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_var, mk_i32(0)])
                    .value
                    .bool_val
            },
            0
        );
        assert_eq!(
            unsafe {
                call_entry(&FN_READ_MEM, &mut [mk_intptr(raw_payload.as_ptr() as usize), dst_var, mk_i32(-2)])
                    .value
                    .bool_val
            },
            0
        );

        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn delay_pumps_events_and_waits() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        DO_EVENTS_COUNT.store(0, Ordering::SeqCst);

        // Non-positive delay returns immediately without pumping events.
        call_entry(&FN_DELAY, &mut [mk_i32(0)]);
        call_entry(&FN_DELAY, &mut [mk_i32(-5)]);
        assert_eq!(DO_EVENTS_COUNT.load(Ordering::SeqCst), 0);

        let start = std::time::Instant::now();
        call_entry(&FN_DELAY, &mut [mk_i32(25)]);
        assert!(start.elapsed() >= std::time::Duration::from_millis(15));
        assert!(DO_EVENTS_COUNT.load(Ordering::SeqCst) >= 1);

        edk::host::set_notify_sys(prev);
    }

    #[test]
    fn trace_formatting_and_verify_zero_checks() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));
        alloc_map().lock().unwrap().clear();

        let mut text_buf = Vec::new();
        let bin_ptr = edk::host::clone_bin(&[1, 2, 255]);
        let mut a_bin = MDataInf::zeroed();
        a_bin.dt_data_type = SDT_BIN;
        a_bin.value.bin_ptr = bin_ptr;

        let (ary_ptr, ary_data) = value::alloc_array_raw(&[2, 2], 4);
        unsafe {
            let ints = core::slice::from_raw_parts_mut(ary_data as *mut i32, 4);
            ints.copy_from_slice(&[10, 20, 30, 40]);
        }
        let mut a_ary = MDataInf::zeroed();
        a_ary.dt_data_type = SDT_INT | DT_IS_ARY;
        a_ary.value.ary_data = ary_ptr;

        let line = format_trace_line(&[
            mk_i32(42),
            mk_bool(true),
            mk_bool(false),
            mk_text(&mut text_buf, "你好"),
            a_bin,
            a_ary,
            MDataInf::zeroed(),
        ]);
        assert_eq!(
            line,
            "* 42 | 真 | 假 | “你好” | 字节集:3{1,2,255} | 数组:2*2{10,20,30,40} | (空)"
        );

        // Execute FN_TRACE and FN_VERIFY (release mode mock) cleanly.
        call_entry(&FN_TRACE, &mut [mk_i32(7), mk_text(&mut text_buf, "ok")]);
        call_entry(&FN_VERIFY, &mut [mk_i32(1), mk_bool(true)]);
        call_entry(&FN_VERIFY, &mut [mk_i32(0)]);

        // Verify zero-value predicate matches spec semantics.
        assert!(is_verify_zero_value(&mk_i32(0)));
        assert!(!is_verify_zero_value(&mk_i32(1)));
        assert!(is_verify_zero_value(&mk_bool(false)));
        assert!(!is_verify_zero_value(&mk_bool(true)));
        assert!(is_verify_zero_value(&mk_text(&mut text_buf, "")));
        assert!(!is_verify_zero_value(&mk_text(&mut text_buf, "x")));
        assert!(!is_verify_zero_value(&a_bin));
        assert!(!is_verify_zero_value(&a_ary));
        assert!(!is_verify_zero_value(&MDataInf::zeroed()));

        let mut f_small = MDataInf::zeroed();
        f_small.dt_data_type = SDT_DOUBLE;
        f_small.value.double_val = 0.000001;
        assert!(is_verify_zero_value(&f_small));
        f_small.value.double_val = 0.01;
        assert!(!is_verify_zero_value(&f_small));

        edk::host::free(bin_ptr as *mut c_void);
        edk::host::free(ary_ptr);
        assert!(alloc_map().lock().unwrap().is_empty());
        edk::host::set_notify_sys(prev);
    }
}
