#include "../library.hpp"

// 类型 5「其它日志」
namespace {

constexpr std::array elements{
    edk::enum_item("检查完整性后", "CheckWhole", 1, "检查后传回已下载了多少。参数三表示下载了百分之几，参数四表示已写入硬盘的千字节数(KB)。"),
    edk::enum_item("远程客户端", "RemoteClient", 2, "主动连接获得一个远程客户端。参数三表示端口，参数四无意义，参数五表示IP地址，参数六表示本客户端的唯一标识符（可能为空）。"),
    edk::enum_item("监听端口", "ListenPort", 3, "监听端口成功。参数三表示监听的端口。"),
    edk::enum_item("检查完整性中", "CheckWholeIng", 4, "检查完整性中,每检查完一片，就发送一次本日志。参数三表示检查完第几片，参数四表示一共有几片。"),
    edk::enum_item("下载已全部停止", "DownloadStop", 5, "表示下载已全部停止。参数三表示退出原因。0:正常退出。-1:解码发布文件失败。-2:建立或打开本地文件失败。-3:对本地文件进行分片失败。-4:准备上传失败。-5:与Tracker服务器通讯失败。"),
};

} // namespace

EDK_DEFINE_ENUM(btdownload, 5,
    "其它日志", "OtherLog", "本数据类型包括了其它日志的类型。", elements, abi::os_win | abi::os_linux)
