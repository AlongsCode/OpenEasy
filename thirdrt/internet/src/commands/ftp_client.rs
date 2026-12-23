//! `FTP客户端` (`FtpClient`) 类方法（槽位 257..=279，共 23 个命令）。


fn ensure_ftp(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::ftp_client::FtpClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::ftp_client::FtpClientInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::ftp_client::FtpClientInner,
    init: crate::ftp_client::FtpClientInner::new(),
    ctor: ("_FTP客户端构造", "FtpClientCtor", "构造 FTP客户端 对象。", "internet_fnFtpClientCtor"),
    dtor: ("_FTP客户端析构", "FtpClientDtor", "析构 FTP客户端 对象。", "internet_fnFtpClientDtor"),
    copy: ("_FTP客户端复制", "FtpClientCopy", "复制 FTP客户端 对象引用。", "internet_fnFtpClientCopy", []),
}

pub mod set_timeout {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::read_i32;

    edk::edk_raw_cmd! {
        name: "置超时",
        eg: "SetTimeout",
        explain: "设置 FTP 连接与数据传输超时时间（毫秒，默认 20000）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientSetTimeout",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::NONE, "超时毫秒数（500..300000）")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_ftp(s).set_timeout(read_i32(args, 1, 20_000));
        }
    }
}

pub mod set_passive {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::read_bool;

    edk::edk_raw_cmd! {
        name: "置被动模式",
        eg: "SetPassive",
        explain: "设置是否使用被动语义（PASV，默认真）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientSetPassive",
        args: [edk::edk_arg!("启用被动模式", SDT_BOOL, ArgState::NONE, "真=PASV，假=优先PORT失败自动回退PASV")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_ftp(s).set_passive(read_bool(args, 1, true));
        }
    }
}

pub mod set_proxy {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::read_text;

    edk::edk_raw_cmd! {
        name: "置代理",
        eg: "SetProxy",
        explain: "为当前 FTP客户端 实例设置 HTTP CONNECT 代理（留空取消代理）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientSetProxy",
        args: [
            edk::edk_arg!("代理地址", SDT_TEXT, ArgState::OPTIONAL, "例如 127.0.0.1:7890，空文本取消代理"),
            edk::edk_arg!("用户名", SDT_TEXT, ArgState::OPTIONAL, "可选代理认证用户名"),
            edk::edk_arg!("密码", SDT_TEXT, ArgState::OPTIONAL, "可选代理认证密码"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_ftp(s).set_proxy(
                &read_text(args, 1),
                &read_text(args, 2),
                &read_text(args, 3),
            );
        }
    }
}

pub mod set_tls_mode {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_bool, read_i32};

    edk::edk_raw_cmd! {
        name: "置TLS模式",
        eg: "SetTlsMode",
        explain: "设置 FTP 加密模式：0=明文 FTP（默认），1=显式 FTPS（AUTH TLS + PROT P）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientSetTlsMode",
        args: [
            edk::edk_arg!("模式", SDT_INT, ArgState::NONE, "0=明文, 1=显式FTPS"),
            edk::edk_arg!("忽略证书错误", SDT_BOOL, ArgState::OPTIONAL, "真=跳过自签名证书校验，默认假"),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_ftp(s).set_tls_mode(read_i32(args, 1, 0), read_bool(args, 2, false));
        }
    }
}

pub mod connect {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_i32, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "以非阻塞协程方式连接并登录 FTP/FTPS 服务器（@异步 + @可错误，失败自动触发 .出错 并带调用栈）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientConnect",
        args: [
            edk::edk_arg!("服务器地址", SDT_TEXT, ArgState::NONE, "FTP 服务器主机名或 IP"),
            edk::edk_arg!("用户名", SDT_TEXT, ArgState::OPTIONAL, "默认 anonymous"),
            edk::edk_arg!("密码", SDT_TEXT, ArgState::OPTIONAL, "登录密码"),
            edk::edk_arg!("端口号", SDT_INT, ArgState::OPTIONAL, "默认 21"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).connect_async(
            read_text(args, 1),
            read_text(args, 2),
            read_text(args, 3),
            read_i32(args, 4, 21),
        );
        write_i64(ret, tid);
    }
}

pub mod disconnect {
    use edk::abi::*;
    use super::ensure_ftp;

    edk::edk_raw_cmd! {
        name: "断开",
        eg: "Disconnect",
        explain: "断开当前 FTP客户端 实例的连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientDisconnect",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_ftp(s).disconnect_sync();
        }
    }
}

pub mod is_connected {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否已连接",
        eg: "IsConnected",
        explain: "返回当前 FTP客户端 实例是否已连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnFtpClientIsConnected",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_ftp(s).is_connected())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod download_file {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_bool, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "下载文件",
        eg: "DownloadFile",
        explain: "从 FTP 服务器异步下载文件到本地路径（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientDownloadFile",
        args: [
            edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "FTP 服务器上的文件路径"),
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "本地保存路径"),
            edk::edk_arg!("ASCII模式", SDT_BOOL, ArgState::OPTIONAL, "默认假（二进制传输）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).download_file_async(
            read_text(args, 1),
            read_text(args, 2),
            read_bool(args, 3, false),
        );
        write_i64(ret, tid);
    }
}

pub mod upload_file {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_bool, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "上传文件",
        eg: "UploadFile",
        explain: "将本地文件异步上传至 FTP 服务器（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientUploadFile",
        args: [
            edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "欲上传的本地文件"),
            edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "FTP 服务器目标路径"),
            edk::edk_arg!("ASCII模式", SDT_BOOL, ArgState::OPTIONAL, "默认假（二进制传输）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).upload_file_async(
            read_text(args, 1),
            read_text(args, 2),
            read_bool(args, 3, false),
        );
        write_i64(ret, tid);
    }
}

pub mod download_bytes {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "下载字节集",
        eg: "DownloadBytes",
        explain: "从 FTP 服务器异步下载文件并直接返回字节集（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BIN,
        symbol: "internet_fnFtpClientDownloadBytes",
        args: [edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "FTP 服务器文件路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).download_bytes_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod upload_bytes {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_bin, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "上传字节集",
        eg: "UploadBytes",
        explain: "将内存字节集直接异步上传至 FTP 服务器指定路径（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientUploadBytes",
        args: [
            edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "欲上传的字节集内容"),
            edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "FTP 服务器目标路径"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).upload_bytes_async(read_bin(args, 1), read_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod delete_file {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "删除文件",
        eg: "DeleteFile",
        explain: "异步删除 FTP 服务器上的指定文件（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientDeleteFile",
        args: [edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "欲删除的远端文件")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).delete_file_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod rename {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "重命名",
        eg: "Rename",
        explain: "异步重命名或移动 FTP 服务器上的文件或目录（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientRename",
        args: [
            edk::edk_arg!("原路径", SDT_TEXT, ArgState::NONE, "原文件或目录路径"),
            edk::edk_arg!("新名称", SDT_TEXT, ArgState::NONE, "目标名称或路径"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).rename_async(read_text(args, 1), read_text(args, 2));
        write_i64(ret, tid);
    }
}

pub mod create_dir {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "创建目录",
        eg: "CreateDir",
        explain: "在 FTP 服务器上异步创建目录（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientCreateDir",
        args: [edk::edk_arg!("目录路径", SDT_TEXT, ArgState::NONE, "欲创建的目录路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).create_dir_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod remove_dir {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "删除目录",
        eg: "RemoveDir",
        explain: "异步删除 FTP 服务器上的指定空目录（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientRemoveDir",
        args: [edk::edk_arg!("目录路径", SDT_TEXT, ArgState::NONE, "欲删除的目录路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).remove_dir_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod set_cwd {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "置现行目录",
        eg: "SetCurrentDir",
        explain: "异步切换当前 FTP客户端 实例的工作目录（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnFtpClientSetCwd",
        args: [edk::edk_arg!("目录路径", SDT_TEXT, ArgState::NONE, "目标目录路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).set_cwd_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod get_cwd {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::write_i64;

    edk::edk_raw_cmd! {
        name: "取现行目录",
        eg: "GetCurrentDir",
        explain: "异步获取当前 FTP客户端 实例的工作目录路径（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnFtpClientGetCwd",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).get_cwd_async();
        write_i64(ret, tid);
    }
}

pub mod list_json {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "列目录JSON",
        eg: "ListDirJson",
        explain: "异步列举 FTP 目录项并返回原生 JSON 数组 [{\"name\",\"is_dir\",\"size\",\"mtime\"}]（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnFtpClientListJson",
        args: [edk::edk_arg!("通配路径", SDT_TEXT, ArgState::OPTIONAL, "目录或通配模式（如 /docs/*.txt），默认当前目录全部项")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).list_json_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod get_size {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::{read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "取文件大小",
        eg: "GetFileSize",
        explain: "异步查询 FTP 服务器上指定文件的字节大小（@异步 + @可错误）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT64,
        symbol: "internet_fnFtpClientGetSize",
        args: [edk::edk_arg!("远端文件路径", SDT_TEXT, ArgState::NONE, "远端文件路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_ftp(s).get_size_async(read_text(args, 1));
        write_i64(ret, tid);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_ftp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回当前 FTP客户端 实例最近一次操作的错误描述文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnFtpClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = args
            .first()
            .map(|s| ensure_ftp(s).last_error())
            .unwrap_or_default();
        write_text(ret, &err);
    }
}
