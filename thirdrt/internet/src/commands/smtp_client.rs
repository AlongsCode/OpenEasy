//! `邮件客户端` (`SmtpClient`) 类方法（槽位 243..=256，共 14 个命令）。


fn ensure_smtp(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::smtp_client::SmtpClientInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::smtp_client::SmtpClientInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::smtp_client::SmtpClientInner,
    init: crate::smtp_client::SmtpClientInner::new(),
    ctor: ("_邮件客户端构造", "SmtpClientCtor", "构造 邮件客户端 对象。", "internet_fnSmtpClientCtor"),
    dtor: ("_邮件客户端析构", "SmtpClientDtor", "析构 邮件客户端 对象。", "internet_fnSmtpClientDtor"),
    copy: ("_邮件客户端复制", "SmtpClientCopy", "复制 邮件客户端 对象引用。", "internet_fnSmtpClientCopy", []),
}

pub mod set_timeout {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::read_i32;

    edk::edk_raw_cmd! {
        name: "置超时",
        eg: "SetTimeout",
        explain: "设置 SMTP 连接与发信的读写超时时间（毫秒，默认 15000）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientSetTimeout",
        args: [edk::edk_arg!("超时毫秒", SDT_INT, ArgState::NONE, "超时毫秒数（500..300000）")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_smtp(s).set_timeout(read_i32(args, 1, 15_000));
        }
    }
}

pub mod set_tls_mode {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::read_i32;

    edk::edk_raw_cmd! {
        name: "置TLS模式",
        eg: "SetTlsMode",
        explain: "设置 SMTP 加密模式：0=自动（465隐式TLS，其余支持STARTTLS则升级），1=强制STARTTLS，2=隐式TLS，3=纯明文。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientSetTlsMode",
        args: [edk::edk_arg!("模式", SDT_INT, ArgState::NONE, "0=自动, 1=强制STARTTLS, 2=隐式TLS, 3=明文")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_smtp(s).set_tls_mode(read_i32(args, 1, 0));
        }
    }
}

pub mod set_insecure_tls {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::read_bool;

    edk::edk_raw_cmd! {
        name: "置忽略证书错误",
        eg: "SetInsecureTls",
        explain: "设置是否忽略自签名或内网中继邮件服务器的 TLS 证书校验错误。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientSetInsecureTls",
        args: [edk::edk_arg!("忽略证书错误", SDT_BOOL, ArgState::NONE, "真=跳过证书校验")],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_smtp(s).set_insecure_tls(read_bool(args, 1, false));
        }
    }
}

pub mod connect {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::{read_i32, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "连接",
        eg: "Connect",
        explain: "以非阻塞协程方式连接并登录 SMTP 发信服务器（@异步 + @可错误，失败自动触发 .出错 并携带调用栈）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientConnect",
        args: [
            edk::edk_arg!("服务器地址", SDT_TEXT, ArgState::NONE, "SMTP 服务器主机名或 IP"),
            edk::edk_arg!("端口号", SDT_INT, ArgState::OPTIONAL, "端口号，默认 25（465 自动启用隐式 TLS，587 自动 STARTTLS）"),
            edk::edk_arg!("用户名", SDT_TEXT, ArgState::OPTIONAL, "登录账号，留空表示匿名发信"),
            edk::edk_arg!("密码", SDT_TEXT, ArgState::OPTIONAL, "登录密码或授权码"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_smtp(s).connect_async(
            read_text(args, 1),
            read_i32(args, 2, 25),
            read_text(args, 3),
            read_text(args, 4),
        );
        write_i64(ret, tid);
    }
}

pub mod disconnect {
    use edk::abi::*;
    use super::ensure_smtp;

    edk::edk_raw_cmd! {
        name: "断开",
        eg: "Disconnect",
        explain: "断开当前邮件客户端的 SMTP 连接。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientDisconnect",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_smtp(s).disconnect_sync();
        }
    }
}

pub mod is_connected {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::write_bool;

    edk::edk_raw_cmd! {
        name: "是否已连接",
        eg: "IsConnected",
        explain: "返回当前邮件客户端是否处于已连接状态。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnSmtpClientIsConnected",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_smtp(s).is_connected())
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod add_attachment_file {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "添加附件文件",
        eg: "AddAttachmentFile",
        explain: "向当前邮件客户端实例的附件列表添加本地文件（实例隔离，不影响其他实例）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnSmtpClientAddAttachmentFile",
        args: [edk::edk_arg!("本地文件路径", SDT_TEXT, ArgState::NONE, "欲附加的本地文件路径")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_smtp(s).add_attachment_file(&read_text(args, 1)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod add_attachment_data {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::{read_bin, read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "添加附件数据",
        eg: "AddAttachmentData",
        explain: "向当前邮件客户端实例的附件列表添加内存字节集附件。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnSmtpClientAddAttachmentData",
        args: [
            edk::edk_arg!("附件数据", SDT_BIN, ArgState::NONE, "附件字节集内容"),
            edk::edk_arg!("附件文件名", SDT_TEXT, ArgState::NONE, "附件显示文件名"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let ok = args
            .first()
            .map(|s| ensure_smtp(s).add_attachment_data(&read_bin(args, 1), &read_text(args, 2)))
            .unwrap_or(false);
        write_bool(ret, ok);
    }
}

pub mod clear_attachments {
    use edk::abi::*;
    use super::ensure_smtp;

    edk::edk_raw_cmd! {
        name: "清除附件",
        eg: "ClearAttachments",
        explain: "清空当前邮件客户端实例的待发送附件列表。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientClearAttachments",
        args: [],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        if let Some(s) = args.first() {
            ensure_smtp(s).clear_attachments();
        }
    }
}

pub mod send {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::{read_bool, read_text, write_i64};

    edk::edk_raw_cmd! {
        name: "发送",
        eg: "Send",
        explain: "以非阻塞协程方式发送纯文本或 HTML 邮件（含本实例已添加的全部附件；@异步 + @可错误，失败自动触发 .出错）。",
        category: -1,
        state: CommandState(CommandState::ASYNC.raw() | CommandState::FALLIBLE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_NULL,
        symbol: "internet_fnSmtpClientSend",
        args: [
            edk::edk_arg!("主题", SDT_TEXT, ArgState::NONE, "邮件主题（自动 UTF-8 编码）"),
            edk::edk_arg!("正文", SDT_TEXT, ArgState::NONE, "邮件正文内容"),
            edk::edk_arg!("收信人", SDT_TEXT, ArgState::NONE, "收信人地址列表，逗号或分号分隔，支持“昵称<a@b.com>”格式"),
            edk::edk_arg!("发信人", SDT_TEXT, ArgState::NONE, "发信人邮件地址"),
            edk::edk_arg!("抄送", SDT_TEXT, ArgState::OPTIONAL, "抄送地址列表，默认空"),
            edk::edk_arg!("暗送", SDT_TEXT, ArgState::OPTIONAL, "暗送地址列表，默认空"),
            edk::edk_arg!("回复地址", SDT_TEXT, ArgState::OPTIONAL, "默认与发信人相同"),
            edk::edk_arg!("是否HTML", SDT_BOOL, ArgState::OPTIONAL, "真=text/html，假=text/plain（默认假）"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_i64(ret, 0);
            return;
        };
        let tid = ensure_smtp(s).send_async(
            read_text(args, 1),
            read_text(args, 2),
            read_text(args, 3),
            read_text(args, 4),
            read_text(args, 5),
            read_text(args, 6),
            read_text(args, 7),
            read_bool(args, 8, false),
        );
        write_i64(ret, tid);
    }
}

pub mod get_last_error {
    use edk::abi::*;
    use super::ensure_smtp;
    use crate::runtime::write_text;

    edk::edk_raw_cmd! {
        name: "取最后错误",
        eg: "GetLastError",
        explain: "返回当前邮件客户端最近一次操作的错误描述文本。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnSmtpClientGetLastError",
        args: [],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let err = args
            .first()
            .map(|s| ensure_smtp(s).last_error())
            .unwrap_or_default();
        write_text(ret, &err);
    }
}
