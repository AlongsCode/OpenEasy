//! `FTP服务器` (`FtpServer`) 类方法（槽位 280..=293，共 14 个命令）。


fn ensure_srv(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::ftp_server::FtpServerInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::ftp_server::FtpServerInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::ftp_server::FtpServerInner,
    init: crate::ftp_server::FtpServerInner::new(),
    ctor: ("_FTP服务器构造", "FtpServerCtor", "构造 FTP服务器 对象。", "internet_fnFtpServerCtor"),
    dtor: ("_FTP服务器析构", "FtpServerDtor", "析构 FTP服务器 对象（自动停止监听）。", "internet_fnFtpServerDtor"),
    copy: ("_FTP服务器复制", "FtpServerCopy", "复制 FTP服务器 对象引用。", "internet_fnFtpServerCopy", []),
}

pub mod set_root_dir {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "置根目录",
        eg: "SetRootDir",
        explain: "设置 FTP 服务器的默认沙箱根目录（目录不存在时自动创建，所有用户操作均无法穿越出根目录）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnFtpServerSetRootDir",
        args: [edk::edk_arg!("目录路径", SDT_TEXT, ArgState::NONE, "本地根目录路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_srv(s).set_root_dir(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod add_user {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_bool, read_text};

    edk::edk_raw_cmd! {
        name: "添加用户",
        eg: "AddUser",
        explain: "为 FTP 服务器添加或更新一个登录账号，可指定独立沙箱根目录与写入权限。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpServerAddUser",
        args: [
            edk::edk_arg!("用户名", SDT_TEXT, ArgState::NONE, "登录账号名"),
            edk::edk_arg!("密码", SDT_TEXT, ArgState::NONE, "登录密码"),
            edk::edk_arg!("独立根目录", SDT_TEXT, ArgState::OPTIONAL, "留空则使用服务器默认根目录"),
            edk::edk_arg!("允许写入", SDT_BOOL, ArgState::OPTIONAL, "真=允许上传/删除/建目录，假=只读（默认真）"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).add_user(
                &read_text(args, 1),
                &read_text(args, 2),
                &read_text(args, 3),
                read_bool(args, 4, true),
            );
        }
    }
}

pub mod remove_user {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "删除用户",
        eg: "RemoveUser",
        explain: "从 FTP 服务器移除指定登录账号。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpServerRemoveUser",
        args: [edk::edk_arg!("用户名", SDT_TEXT, ArgState::NONE, "欲移除的账号名")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).remove_user(&read_text(args, 1));
        }
    }
}

pub mod set_allow_anonymous {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::read_bool;

    edk::edk_raw_cmd! {
        name: "置允许匿名",
        eg: "SetAllowAnonymous",
        explain: "设置是否允许 anonymous/ftp 匿名登录及匿名用户的写入权限。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpServerSetAllowAnonymous",
        args: [
            edk::edk_arg!("允许匿名", SDT_BOOL, ArgState::NONE, "真=允许匿名登录"),
            edk::edk_arg!("允许写入", SDT_BOOL, ArgState::OPTIONAL, "匿名用户是否可写（默认假，只读）"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).set_allow_anonymous(read_bool(args, 1, false), read_bool(args, 2, false));
        }
    }
}

pub mod set_passive_ip {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "置被动地址",
        eg: "SetPassiveIp",
        explain: "设置 PASV 响应中对外通告的 IPv4 地址（NAT 或容器部署时使用，留空自动取本机监听 IP）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpServerSetPassiveIp",
        args: [edk::edk_arg!("IPv4地址", SDT_TEXT, ArgState::OPTIONAL, "如 1.2.3.4，留空恢复自动")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).set_passive_ip(&read_text(args, 1));
        }
    }
}

pub mod start {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::{read_i32, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "启动",
        eg: "Start",
        explain: "启动嵌入式异步 FTP 服务器（端口号填 0 自动分配可用端口）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnFtpServerStart",
        args: [
            edk::edk_arg!("端口号", SDT_INT, ArgState::NONE, "监听端口（0=随机可用端口）"),
            edk::edk_arg!("绑定地址", SDT_TEXT, ArgState::OPTIONAL, "默认 0.0.0.0"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_srv(s).start(read_i32(args, 1, 21), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod stop {
    use edk::abi::*;
    use super::ensure_srv;

    edk::edk_raw_cmd! {
        name: "停止",
        eg: "Stop",
        explain: "停止 FTP 服务器监听。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpServerStop",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_srv(s).stop();
        }
    }
}

pub mod is_running {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否正在运行",
        eg: "IsRunning",
        explain: "返回 FTP 服务器是否正在运行。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnFtpServerIsRunning",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_srv(s).is_running())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod get_port {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取监听端口",
        eg: "GetPort",
        explain: "返回 FTP 服务器实际绑定的 TCP 端口号。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnFtpServerGetPort",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let p = args
            .first()
            .map(|s| ensure_srv(s).bound_port())
            .unwrap_or(0);
        write_i32(ret, p);
    }
}

pub mod get_online_count {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_i32;

    edk::edk_raw_cmd! {
        name: "取在线人数",
        eg: "GetOnlineCount",
        explain: "返回当前已连接到 FTP 服务器的客户端数量。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnFtpServerGetOnlineCount",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_srv(s).online_count())
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_srv;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回 FTP 服务器最近一次启动或配置的错误描述文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnFtpServerGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = args
            .first()
            .map(|s| ensure_srv(s).last_error())
            .unwrap_or_default();
        write_text(ret, &err);
    }
}
