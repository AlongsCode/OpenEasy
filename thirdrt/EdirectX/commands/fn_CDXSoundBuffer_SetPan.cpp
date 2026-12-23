#include "../library.hpp"

// 命令 237「置声道平衡」

#ifndef __E_STATIC_LIB
namespace dx_meta_237 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "声道平衡",
        .m_szExplain = "用dB来测量，取值范围：-10000 -- 10000。负值减小右声道音量，正值则减小左声道音量，0则两个声道以最大的音量播放。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置声道平衡",
    .m_szEgName = "SetPan",
    .m_szExplain = "设置声音缓冲区的声道平衡。设置音量之后才能应用声道平衡。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 237, edirectx_fn_CDXSoundBuffer_SetPan, dx::entry<237>, dx_meta_237::command)
