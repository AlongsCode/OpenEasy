//! 磁盘、目录与文件读写 EDK 命令描述符。
//!
//! 实现位于 `src/commands/ert_sys_io/` 与 `src/runtime/file_io/`，
//! 由 `build/commands.rs` 按 `commands.tsv` 生成对应目标的符号名称。

use edk::abi::*;
use super::ert_sys_io_impl::file_ops;
use super::OS_WL;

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
) -> bool { file_ops::ch_dir(arg1) }

#[edk::edk_cmd(
    name = "取当前目录", eg = "CurDir", category = 13, state = OS_WL, symbol = "krnln_fnCurDir", const_name = FN_CUR_DIR,
    explain = "返回一个文本，用来代表当前的目录。如果失败，返回空文本"
)]
pub fn fn_cur_dir() -> String { file_ops::cur_dir() }

#[edk::edk_cmd(
    name = "创建目录", eg = "MkDir", category = 13, state = OS_WL, symbol = "krnln_fnMkDir", const_name = FN_MK_DIR,
    explain = "创建一个新的目录。成功返回真，失败返回假"
)]
pub fn fn_mk_dir(
    #[arg(name = "欲创建的目录名称")] arg1: &str,
) -> bool { file_ops::mk_dir(arg1) }

#[edk::edk_cmd(
    name = "删除目录", eg = "RmDir", category = 13, state = OS_WL, symbol = "krnln_fnRmDir", const_name = FN_RM_DIR,
    explain = "删除一个存在的目录及其中的所有子目录和下属文件，请务必谨慎使用本命令。成功返回真，失败返回假"
)]
pub fn fn_rm_dir(
    #[arg(name = "欲删除的目录名称", explain = "该目录应实际存在，如果目录中存在文件或子目录，将被一并删除，因此使用本命令请千万慎重")] arg1: &str,
) -> bool { file_ops::rm_dir(arg1) }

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
) -> bool { file_ops::file_move(arg1, arg2) }

#[edk::edk_cmd(
    name = "删除文件", eg = "kill", category = 13, state = OS_WL, symbol = "krnln_fnKill", const_name = FN_KILL,
    explain = "成功返回真，失败返回假"
)]
pub fn fn_kill(
    #[arg(name = "欲删除的文件名")] arg1: &str,
) -> bool { file_ops::kill_file(arg1) }

#[edk::edk_cmd(
    name = "文件更名", eg = "name", category = 13, state = OS_WL, symbol = "krnln_fnName", const_name = FN_NAME,
    explain = "重新命名一个文件或目录。成功返回真，失败返回假"
)]
pub fn fn_name(
    #[arg(name = "欲更名的原文件或目录名")] arg1: &str,
    #[arg(name = "欲更改为的现文件或目录名")] arg2: &str,
) -> bool { file_ops::rename_path(arg1, arg2) }

#[edk::edk_cmd(
    name = "文件是否存在", eg = "IsFileExist", category = 13, state = OS_WL, symbol = "krnln_fnIsFileExist", const_name = FN_IS_FILE_EXIST,
    explain = "判断指定的磁盘文件是否真实存在。如存在返回真，否则返回假"
)]
pub fn fn_is_file_exist(
    #[arg(name = "欲测试的文件名称")] arg1: &str,
) -> bool { file_ops::is_file_exist(arg1) }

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
) -> i32 { file_ops::file_len(arg1) }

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
) -> edk::Bytes { file_ops::read_file(arg1) }

#[edk::edk_cmd(
    name = "写到文件", eg = "WriteFile", category = 13, state = OS_WL, symbol = "krnln_fnWriteFile", const_name = FN_WRITE_FILE,
    explain = "本命令用作将一个或数个字节集顺序写到指定文件中，文件原有内容被覆盖。成功返回真，失败返回假"
)]
pub fn fn_write_file(
    #[arg(name = "文件名")] arg1: &str,
    #[arg(name = "欲写入文件的数据")] arg2: edk::Variadic<'_, edk::Bytes>,
) -> bool { file_ops::write_file(arg1, arg2) }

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
) -> bool { file_ops::write_bin_variadic(arg1, arg2) }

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

#[edk::edk_cmd(
    name = "插入字节集", eg = "InsBin", category = 14, state = OS_WL, symbol = "krnln_fnInsBin", const_name = FN_INS_BIN,
    explain = "本命令用作插入一段或数段字节集数据到文件中当前读写位置处。该文件被打开时必须给予\"#读写\"或\"#改读\"权限。成功返回真，失败返回假"
)]
pub fn fn_ins_bin(
    #[arg(name = "欲写出数据的文件号", explain = "该文件号由“打开文件”命令所返回")] arg1: i32,
    #[arg(name = "欲写出的字节集数据")] arg2: edk::Variadic<'_, edk::Bytes>,
) -> bool { file_ops::ins_bin_variadic(arg1, arg2) }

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
