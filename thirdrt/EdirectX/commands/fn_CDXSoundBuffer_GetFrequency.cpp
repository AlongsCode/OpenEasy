#include "../library.hpp"

// 命令 240「取频率」

#ifndef __E_STATIC_LIB
namespace dx_meta_240 {
constexpr abi::cmd_info command{
    .m_szName = "取频率",
    .m_szEgName = "GetFrequency",
    .m_szExplain = "取声音缓冲区的频率。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 240, edirectx_fn_CDXSoundBuffer_GetFrequency, dx::entry<240>, dx_meta_240::command)
