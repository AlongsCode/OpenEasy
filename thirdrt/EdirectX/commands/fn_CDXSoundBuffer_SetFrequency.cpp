#include "../library.hpp"

// 命令 239「置频率」

#ifndef __E_STATIC_LIB
namespace dx_meta_239 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "频率",
        .m_szExplain = "用Hz来测量，取值范围：100 -- 100000。声音经常以11kHz、22kHz或44kHz的频率进行记录。例如，将频率设置为15000Hz，这样能有效地放慢一个22kHz的声音。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置频率",
    .m_szEgName = "SetFrequency",
    .m_szExplain = "设置声音缓冲区的频率。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 239, edirectx_fn_CDXSoundBuffer_SetFrequency, dx::entry<239>, dx_meta_239::command)
