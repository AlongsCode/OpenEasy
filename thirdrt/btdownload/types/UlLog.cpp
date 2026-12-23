#include "../library.hpp"

// 类型 3「上传下载日志」
namespace {

constexpr std::array elements{
    edk::enum_item("选择地址失败", "ChoiceIPFailed", 1, "主动连接选择IP地址失败，准备重试。"),
    edk::enum_item("选择地址成功", "ChoiceIPSucceed", 2, "主动连接选择IP地址成功。参数四表示端口号，参数五表示IP地址。"),
    edk::enum_item("拒绝连接", "RefuseConnect", 3, "超过最大连接数，拒绝连接。参数四表示端口号，参数五表示IP地址。"),
    edk::enum_item("选择序号成功", "ChoiceNoSucceed", 4, "选择序号成功。此操作之后序号就唯一的表示了本次连接。参数四表示端口号，参数五表示IP地址。"),
    edk::enum_item("连接失败", "ConnectFailed", 5, "连接失败。"),
    edk::enum_item("握手成功", "HandshakeSucceed", 6, "握手成功。BT通信前必须要经过握手。"),
    edk::enum_item("完成百分比", "DownloadPercent", 7, "对方已经下载完成的百分比。参数四表示下载了百分之几。"),
    edk::enum_item("准备上传", "ReadyUpload", 8, "已经可以上传。"),
    edk::enum_item("准备下载", "ReadyDownload", 9, "已经可以下载。"),
    edk::enum_item("下载", "Download", 10, "本次下载的字节数。参数四表示本次下载的字节数。"),
    edk::enum_item("上传", "Upload", 11, "本次上传的字节数。参数四表示本次上传的字节数。"),
    edk::enum_item("连接完成", "Disconnect", 12, "本次连接完成。"),
    edk::enum_item("写入磁盘", "WriteDisk", 13, "写入磁盘的实际字节数。参数四表示本次写入磁盘的字节数。"),
};

} // namespace

EDK_DEFINE_ENUM(btdownload, 3,
    "上传下载日志", "UlLog", "本数据类型包括了上传下载过程中写入日志的类型。", elements, abi::os_win | abi::os_linux)
