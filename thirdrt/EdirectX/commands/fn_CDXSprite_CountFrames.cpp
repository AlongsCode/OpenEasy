#include "../library.hpp"

// 命令 256「取祯数」

#ifndef __E_STATIC_LIB
namespace dx_meta_256 {
constexpr abi::cmd_info command{
    .m_szName = "取祯数",
    .m_szEgName = "CountFrames",
    .m_szExplain = "取精灵的祯数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 256, edirectx_fn_CDXSprite_CountFrames, dx::entry<256>, dx_meta_256::command)
