#include "../library.hpp"

// 命令 231「播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_231 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "循环标记",
        .m_szExplain = "为1时，循环播放Wave文件。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "播放",
    .m_szEgName = "Play",
    .m_szExplain = "播放载入的Wave文件。不带音量、声道和频率参数。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 231, edirectx_fn_CDXSoundBuffer_Play, dx::entry<231>, dx_meta_231::command)
