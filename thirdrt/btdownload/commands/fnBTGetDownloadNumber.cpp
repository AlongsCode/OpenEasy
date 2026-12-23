#include "../library.hpp"

// 命令 23「取下载号」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取下载号",
    .m_szEgName = "GetDownloadNumber",
    .m_szExplain = "取当前下载对象的下载号。主要用于各种日志的第一个参数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int_ptr,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 23, btdownload_fnBTGetDownloadNumber,
    bt::command<23>, command)
