#include "../library.hpp"

// 命令 238「取声道平衡」

#ifndef __E_STATIC_LIB
namespace dx_meta_238 {
constexpr abi::cmd_info command{
    .m_szName = "取声道平衡",
    .m_szEgName = "GetPan",
    .m_szExplain = "取声音缓冲区的声道平衡音量。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 238, edirectx_fn_CDXSoundBuffer_GetPan, dx::entry<238>, dx_meta_238::command)
