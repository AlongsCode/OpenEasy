#include "../library.hpp"

// 命令 236「取音量」

#ifndef __E_STATIC_LIB
namespace dx_meta_236 {
constexpr abi::cmd_info command{
    .m_szName = "取音量",
    .m_szEgName = "GetVolume",
    .m_szExplain = "取声音缓冲区的音量。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 236, edirectx_fn_CDXSoundBuffer_GetVolume, dx::entry<236>, dx_meta_236::command)
