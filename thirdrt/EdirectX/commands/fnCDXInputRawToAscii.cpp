#include "../library.hpp"

// 命令 49「键值到标准码」

#ifndef __E_STATIC_LIB
namespace dx_meta_49 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "要转换的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "键值到标准码",
    .m_szEgName = "RawToAscii",
    .m_szExplain = "键值转换为标准码(ASCII)。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 49, edirectx_fnCDXInputRawToAscii, dx::entry<49>, dx_meta_49::command)
