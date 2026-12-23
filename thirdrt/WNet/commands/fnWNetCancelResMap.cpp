#include "../library.hpp"

// 命令 6「断开映射」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲断开的映射驱动器",
        .m_szExplain = "本参数指定欲断开连接的映射驱动器（或打印机）名称。比如“X:”或“LPT1”",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否永久断开",
        .m_szExplain = "本参数指定是否永久断开该映射驱动器。永久断开的映射驱动器在下次登录时不会自动重新连接",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否强制断开",
        .m_szExplain = "如果本参数为“真”，即使本映射驱动器正在使用，也立即强制断开",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "断开映射",
    .m_szEgName = "CancelResMap",
    .m_szExplain = "断开一个映射到本地驱动器的共享资源。成功返回“真”，失败返回“假”",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 6, wnet_fnWNetCancelResMap,
    wnet::invoke<wnet::Command::Cancel>, command)
