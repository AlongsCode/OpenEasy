#include "../library.hpp"

// 命令 235「置音量」

#ifndef __E_STATIC_LIB
namespace dx_meta_235 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "音量",
        .m_szExplain = "用dB来测量，取值范围：0 -- -10000。0为正常声音。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置音量",
    .m_szEgName = "SetVolume",
    .m_szExplain = "设置声音缓冲区的音量。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 235, edirectx_fn_CDXSoundBuffer_SetVolume, dx::entry<235>, dx_meta_235::command)
