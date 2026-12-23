#include "../library.hpp"

// 类型 2「服务器日志」
namespace {

constexpr std::array elements{
    edk::enum_item("服务器地址", "ServerAddress", 1, "得到一个服务器地址。参数三表示服务器地址，参数四表示此服务器的端口。参数五无意义。"),
    edk::enum_item("连接服务器", "ConnectServer", 2, "准备连接服务器。参数三表示服务器地址，参数四表示此服务器的端口。参数五无意义。以后的服务器操作都是针对这个服务器的，必要时可记录参数三和参数四的值，以备后用。"),
    edk::enum_item("连接服务器失败", "ConnectServerFailed", 3, "连接服务器失败。参数三表示服务器地址，参数四表示此服务器的端口。参数五无意义。"),
    edk::enum_item("发送请求", "SendGet", 4, "发送请求。参数三为请求内容，参数四和参数五无意义。"),
    edk::enum_item("发送请求失败", "SendGetFailed", 5, "发送请求失败。参数三为请求内容，参数四和参数五无意义。"),
    edk::enum_item("准备接收数据", "WillRecvData", 6, "准备接收数据。参数三无意义，参数四无意义。参数五无意义。"),
    edk::enum_item("接收数据失败", "RecvDataFailed", 7, "接收数据失败。参数三无意义，参数四无意义。参数五无意义。"),
    edk::enum_item("分析返回数据", "AnaReturnData", 8, "分析返回数据。参数三是服务器返回数据的文本形式，参数四是服务器返回数据的内存地址，参数五是服务器返回数据的数据长度（单位是字节）。考虑到服务器所返回的数据不一定是纯文本，所以额外提供了参数四和参数五，可使用“指针到字节集”命令读取。此处约定的参数含义可能会在后续版本中进行改动。"),
    edk::enum_item("分析返回数据失败", "AnareturnDataFailed", 9, "分析返回数据失败。参数三表示失败原因，参数四和参数五无意义。"),
    edk::enum_item("取到远程客户端", "GetRemoteClient", 10, "取到远程的客户端。参数四表示取到的远程客户端个数。参数三和参数五无意义。"),
    edk::enum_item("设置重试时间", "SetTime", 11, "设置下一次连接该服务器的时间。参数三表示要设置服务器的地址，参数四表示要设置服务器的端口，参数五表示重试时间（单位为毫秒）。"),
    edk::enum_item("重定向", "HTTPRedirect", 12, "在此服务器上发生重定向，后续操作将自动连接重定向后的服务器。参数三和参数四分别表示重定向后的服务器地址和端口。参数五无意义。"),
};

} // namespace

EDK_DEFINE_ENUM(btdownload, 2,
    "服务器日志", "ServerLog", "本数据类型包括了与Tracker服务器通信过程中写入日志的类型。", elements, abi::os_win | abi::os_linux)
