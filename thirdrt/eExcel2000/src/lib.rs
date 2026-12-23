//! Excel办公支持库（兼容原 eExcel2000 GUID 与 ABI，动态 .fne 与静态 _static.lib 同源编译）。
//!
//! 纯 Rust Win32 COM Automation 实现：支持 Microsoft Excel 2000–2021 / Microsoft 365
//! 与 WPS 表格（`ET.Application` 自动回退），完整支持 Win32 (x86) 与 Win64 (x64)。

pub mod com;
pub mod commands;
pub mod constants;
pub mod runtime;
pub mod types;

#[cfg(test)]
mod tests;

edk::edk_scaffold_library! {
    notify_name: "eexcel2000_ProcessNotifyLib",
    guid: "F86EC5989E044d42BC98C692C0B54727",
    name: "Excel办公支持库",
    version: (3, 0, 0),
    rq_sys_ver: (3, 7),
    rq_krnl_ver: (3, 7),
    explain: "本库基于标准 COM 自动化接口操作 Microsoft Excel (2000/2003/2007/2010/2016/2019/2021/365) 及 WPS 表格，兼容原 EXCEL2000 支持库全部命令、属性与事件，原生支持 32 位与 64 位编译。",
    author: "OpenEasy（兼容原大有吴涛易语言软件公司接口）",
    zip_code: "116001",
    address: "OpenEasy 开源项目",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    commands: commands::COMMANDS,
    init_commands: commands::init_text_defaults,
    data_types: types::TYPES,
}
