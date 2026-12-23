#include "../library.hpp"

// 命令 8「取下载速度」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取下载速度",
    .m_szEgName = "GetDownloadRate",
    .m_szExplain = "获得下载速度，本命令获得的速度为即时速度。如，每间隔1秒调用一次本命令，那么获得的值表示1秒内收到的数据，间隔2秒则表示2秒内收到的数据。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 8, btdownload_fnBTGetDownloadRate,
    bt::command<8>, command)
