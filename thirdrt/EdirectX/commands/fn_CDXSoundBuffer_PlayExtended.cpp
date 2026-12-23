#include "../library.hpp"

// 命令 232「播放扩展」

#ifndef __E_STATIC_LIB
namespace dx_meta_232 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "声道平衡",
        .m_szExplain = "用dB来测量，取值范围：-10000 -- 10000。负值减小右声道音量，正值则减小左声道音量，0则两个声道以最大的音量播放。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "音量",
        .m_szExplain = "用dB来测量，取值范围：0 -- -10000。0为正常声音。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "频率",
        .m_szExplain = "用Hz来测量，取值范围：100 -- 100000。声音经常以11kHz、22kHz或44kHz的频率进行记录。例如，将频率设置为15000Hz，这样能有效地放慢一个22kHz的声音。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "循环标记",
        .m_szExplain = "为1时，循环播放Wave文件。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "播放扩展",
    .m_szEgName = "PlayExtended",
    .m_szExplain = "播放载入的Wave文件。带音量、声道和频率参数。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 232, edirectx_fn_CDXSoundBuffer_PlayExtended, dx::entry<232>, dx_meta_232::command)
