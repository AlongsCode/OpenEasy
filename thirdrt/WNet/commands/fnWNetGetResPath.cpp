#include "../library.hpp"

// 命令 9「取对应资源」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "网络驱动器名称",
        .m_szExplain = "本参数指定欲取其对应的资源路径的网络驱动器，比如“X:”",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取对应资源",
    .m_szEgName = "GetResPath",
    .m_szExplain = "取得指定的网络驱动器所对应的共享资源路径。失败返回空文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 9, wnet_fnWNetGetResPath,
    wnet::invoke<wnet::Command::GetPath>, command)
