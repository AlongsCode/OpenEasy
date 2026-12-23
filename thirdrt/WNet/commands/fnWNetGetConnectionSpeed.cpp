#include "../library.hpp"

// 命令 4「取连接速度」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲测试的资源路径",
        .m_szExplain = "可以为局域网中的共享文件夹路径，比如“\\\\Prog5\\共享测试”，也可以为映射到本地的网络驱动器名称，比如“Y:”",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取连接速度",
    .m_szEgName = "GetConnectionSpeed",
    .m_szExplain = "取出与局域网内指定的共享资源（共享目录或共享打印机等）之间的连接速度。以“100比特/秒（bit/s）”为单位。如果该命令执行出错，按原版返回 4294967295（无符号 32 位的 -1）；如果无法取出连接速度，返回0。注意，该命令取出的速度为大概值，可能有误差，仅供参考",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int64,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 4, wnet_fnWNetGetConnectionSpeed,
    wnet::invoke<wnet::Command::Speed>, command)
