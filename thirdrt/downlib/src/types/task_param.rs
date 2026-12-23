//! 数据类型 3「任务参数」 (TaskParam)

use edk::abi::*;

static ELEMENTS: edk::SyncTable<[LibDataTypeElement; 20]> = edk::SyncTable::new([
    edk::edk_struct_field!("类型", "Type", SDT_INT, "指定任务类型 可以为以下常量 #下载 #上传 #覆盖 #续传 #改名 #跳过 #被动选择", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("文件地址", "Url", SDT_TEXT, "本参数指定欲读取文件在互联网上的地址，即（URL）", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("本地文件路径", "LocalFilePath", SDT_TEXT, "本参数指定被下载或待上传文件的本地保存位置，当作为下载文件保存路径使用时。如果没有给定文件名，那必须是一个以“\\”结尾的文件路径。系统会根据“文件地址”指定的的文件名作为本地保存的文件名，系统会处理重定向情况。当收到“下载上传开始”消息后可以通过“取本地文件路径”获得包含文件名的文件路径", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("用户名", "UserName", SDT_TEXT, "需要身份验证时使用的用户名,当前只用做FTP登录时使用", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("用户密码", "PassWord", SDT_TEXT, "需要身份验证时使用的密码,当前只用做FTP登录时使用", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("默认线程数", "InitThreadCount", SDT_INT, "任务启动时默认开启的线程数,默认为1", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("下载速度", "Rate", SDT_INT, "本参数用来限制一个任务的下载速度，如果为0则不做限制。默认为0", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("连接超时", "ConnectionTimeOut", SDT_INT, "连接服务器的超时时间，如果过了这个时间服务器还没有回应则返回，如果用户设置了重试次数，那么会进行指定次数的重试。本参数为毫秒，默认为20000", ElementState::HAS_DEFAULT_VALUE, 20000),
    edk::edk_struct_field!("发送超时", "SendDataTimeOut", SDT_INT, "发送数据的超时时间，如果用户设置了重试次数，那么会进行指定次数的重试。单位为毫秒，默认为20000", ElementState::HAS_DEFAULT_VALUE, 20000),
    edk::edk_struct_field!("接收超时", "RecvDataTimeOut", SDT_INT, "接收数据的超时时间，如果用户设置了重试次数，那么会进行指定次数的重试。单位为毫秒，默认为20000", ElementState::HAS_DEFAULT_VALUE, 20000),
    edk::edk_struct_field!("线程等待超时", "ThreadTimeOut", SDT_INT, "结束线程时等待的时间，单位为毫秒，默认为1000", ElementState::HAS_DEFAULT_VALUE, 1000),
    edk::edk_struct_field!("接收大小", "RecvBlockSize", SDT_INT, "每次接收数据的块大小，通过调节大小可以加快下载速度，但过大会导致意外错误，请根据实际情况调节。本值不能大于初始化库命令中设置的写入文件长度。单位为字节。默认为20480字节", ElementState::HAS_DEFAULT_VALUE, 20480),
    edk::edk_struct_field!("发送大小", "SendBlockSize", SDT_INT, "每次发送数据的块大小，通过调节大小可以加快上传速度，但过大会导致意外错误，请根据实际情况调节。单位为字节。默认为1024字节", ElementState::HAS_DEFAULT_VALUE, 1024),
    edk::edk_struct_field!("日志回调函数", "LogCallBack", SDT_SUB_PTR, "注册一个回调函数，系统产生日志时会调用此函数通知用户。如果为0则不能接收日志，默认为0。回调函数需要有5个参数：第一个参数，线程信息（整数型），可以通过“取线程信息”获得每个上传或下载对象的线程信息，与本参数比较从而确定发送本消息的对象；第二个参数，消息产生的时间（文本型）；第三个参数，消息的正文（文本型）；第四个参数，消息类型（整数型），参见“#传送常量.*”；第五个参数，对象信息（整数型），可以通过“取对象信息()”获得下载或上传对象的信息与本参数比较，从而确定本消息属于哪个对象"),
    edk::edk_struct_field!("交互回调函数", "MutualCallBack", SDT_SUB_PTR, "注册一个回调函数，系统产生需要交互的消息时调用此函数，具体消息请参见传送常量中设置的消息常量。如果为0则不接收，默认为0。回调函数需要有5个参数，一个整数型的返回值。返回值根据消息类型的不同而不同，如果没有说明，则返回值没有意义。参见具体的消息。第一个参数，消息类型（整数型），参见“#传送常量.*”；第二个参数，线程信息（整数型），可以通过”取线程信息“获得每个上传或下载对象的线程信息，与本参数比较从而确定发送本消息的对象，此参数值可能为0，表示不与特定线程有关；第三个参数（整数型）根据消息类型的不同而不同，参见具体的消息；第四个参数（整数型）根据消息类型的不同而不同，参见具体的消息；第五个参数，对象信息（整数型），可以通过“取对象信息()”获得下载或上传对象的信息与本参数比较，从而确定本消息属于哪个对象"),
    edk::edk_struct_field!("备用文件名", "ReFileName", SDT_TEXT, "当类型为“改名“时，本参数为上传时使用的新文件名，默认为空", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("传送类型", "CarryType", SDT_INT, "FTP上传或下载时用来区分传送类型。1 为二进制，2 为文本 3 为根据“类型区分串”选择", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("类型区分串", "CarryTypeStr", SDT_TEXT, "FTP上传或下载时用来区分传送类型的字符串。本字符串由多个通过“|”分割的扩展名组成，如果待下载或上传文件的扩展名被包含在本字符串那么上传的类型为二进制模式否则为ASCII码模式,最大长度为512个字节例如：“.exe|.rar|.zip”.遇到带有上述扩展名的文件则起用二进制模式传送注意：本参数只在“传送类型”为3时有效", ElementState::HAS_DEFAULT_VALUE, 0),
    edk::edk_struct_field!("代理服务器", "ProxyServer", SDT_TEXT, "目前只支持HTTP GET方式的代理服务器, 格式为 IP地址:端口号 如: 192.168.0.1:80"),
    edk::edk_struct_field!("引用", "Referer", SDT_TEXT, "用户可以根据实际情况填写，如果不填系统会自动填充"),
]);

pub fn init_text_defaults(info: &mut LibDataTypeInfo) {
    unsafe {
        let elems = &mut *ELEMENTS.get();
        elems[1].default_value = edk::cstr!("") as isize;
        elems[2].default_value = edk::cstr!("") as isize;
        elems[3].default_value = edk::cstr!("anonymous") as isize;
        elems[4].default_value = edk::cstr!("anonymous@123.com") as isize;
        elems[15].default_value = edk::cstr!("") as isize;
        elems[17].default_value = edk::cstr!(".exe|.rar|.zip|.gif|.jpg|.mp3|.rm") as isize;
        info.element_begin = elems.as_ptr();
    }
}

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("任务参数"),
    eg_name: edk::cstr!("TaskParam"),
    explain: core::ptr::null(),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 20,
    element_begin: core::ptr::null(),
};
