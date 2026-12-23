//! 支持库常量表（按原库 0..N-1 顺序保留全部元数据）。

use edk::abi::LibConstInfo;

#[allow(dead_code)]
pub static CONSTANTS: [LibConstInfo; 24] = [
    edk::edk_const_num!("编辑文档", "", 1.0, ""),
    edk::edk_const_num!("浏览文件夹", "", 2.0, ""),
    edk::edk_const_num!("寻找文件", "", 3.0, ""),
    edk::edk_const_num!("打开文件", "", 4.0, ""),
    edk::edk_const_num!("打印文档", "", 5.0, ""),
    edk::edk_const_num!("我的文档", "", 1.0, ""),
    edk::edk_const_num!("我的收藏夹", "", 2.0, ""),
    edk::edk_const_num!("系统桌面", "", 3.0, ""),
    edk::edk_const_num!("系统字体", "", 4.0, ""),
    edk::edk_const_num!("开始菜单组", "", 5.0, ""),
    edk::edk_const_num!("程序菜单组", "", 6.0, ""),
    edk::edk_const_num!("启动菜单组", "", 7.0, ""),
    edk::edk_const_num!("程序数据目录", "", 8.0, ""),
    edk::edk_const_num!("Windows安装目录", "", 9.0, ""),
    edk::edk_const_num!("Windows系统目录", "", 10.0, ""),
    edk::edk_const_num!("临时文件目录", "", 11.0, ""),
    edk::edk_const_num!("不询问删除", "", 1.0, ""),
    edk::edk_const_num!("不提示错误", "", 2.0, ""),
    edk::edk_const_num!("不显示进度", "", 4.0, ""),
    edk::edk_const_num!("关机", "", 1.0, ""),
    edk::edk_const_num!("重启", "", 2.0, ""),
    edk::edk_const_num!("注销", "", 3.0, ""),
    edk::edk_const_num!("休眠", "", 4.0, ""),
    edk::edk_const_num!("冬眠", "", 5.0, ""),
];
