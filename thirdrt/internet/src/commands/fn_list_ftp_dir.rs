//! 命令 18「FTP目录列表」 (ListFtpDir)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "FTP目录列表",
    eg: "ListFtpDir",
    explain: "返回FTP服务器上指定目录内的所有匹配文件和子目录信息。成功返回被找到的文件和子目录的数目，失败返回 0 ",
    category: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "internet_fnListFtpDir",
    args: [
        edk::edk_arg!("欲列出的文件", SDT_TEXT, ArgState::NONE, "可以包含路径，可以使用多字符 (*) 和单字符 (?) 通配符来指定多重文件及目录"),
        edk::edk_arg!("欲列出文件的属性", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量值或其和： 1、#只读文件； 2、#隐藏文件； 4、#系统文件； 16、#子目录； 32、#存档文件 。通过将这些常量值加起来可以一次设置多个文件属性。如果省略本参数，默认为搜寻所有子目录和文件"),
        edk::edk_arg!("存放文件名的数组变量", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_ARRAY.raw()), "在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件和子目录名称。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目。如果本参数被省略，默认值为空"),
        edk::edk_arg!("存放文件属性的数组变量", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_ARRAY.raw()), "在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件的属性，并与文件名数组成员一一对应。此属性值由以下常量或其和构成： 1、#只读文件； 2、#隐藏文件；  4、#系统文件； 16、#子目录；32、#存档文件 。要判断是否设置了某个属性，在返回值与想要得知的属性值之间使用“位与”命令进行比较。如果所得的结果不为零，则表示设置了这个属性值。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目。如果本参数被省略，默认值为空"),
        edk::edk_arg!("存放文件尺寸的数组变量", SDT_INT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_ARRAY.raw()), "在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件的尺寸，并与文件名数组成员一一对应。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目。如果本参数被省略，默认值为空"),
        edk::edk_arg!("存放文件时间的数组变量", SDT_DATE_TIME, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_ARRAY.raw()), "在命令执行完毕后，本变量数组内被顺序填入所找到的匹配文件的最后修改时间，并与文件名数组成员一一对应。此文件时间即FTP服务器返回的文件时间，不做任何时区转换。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为所找到的文件数目。如果本参数被省略，默认值为空"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let pattern = crate::runtime::read_text(args, 0);
    let attr_mask = crate::runtime::read_i32(args, 1, 0);
    let entries = crate::legacy::list_ftp_dir(&pattern, attr_mask);

    let names: Vec<String> = entries.iter().map(|e| e.name.clone()).collect();
    let attrs: Vec<i32> = entries.iter().map(|e| e.attr).collect();
    let sizes: Vec<i32> = entries.iter().map(|e| e.size).collect();
    let times: Vec<f64> = entries.iter().map(|e| e.mtime_ole).collect();

    crate::legacy::write_byref_text_array(args, 2, &names);
    crate::legacy::write_byref_i32_array(args, 3, &attrs);
    crate::legacy::write_byref_i32_array(args, 4, &sizes);
    crate::legacy::write_byref_f64_array(args, 5, &times);

    crate::runtime::write_i32(ret, entries.len() as i32);
}
