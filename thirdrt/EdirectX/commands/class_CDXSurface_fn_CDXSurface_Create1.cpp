#include "../library.hpp"

// 命令 110「建空页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_110 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "屏幕",
        .m_szExplain = "欲创建页面的屏幕",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "宽度",
        .m_szExplain = "欲创建页面的宽度值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "高度",
        .m_szExplain = "欲创建页面的高度值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "内存种类",
        .m_szExplain = "欲创建的页面所在的位置，默认采用优化选择方式",
        .m_dtType = abi::local_type(15),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "建空页面",
    .m_szEgName = "Create1",
    .m_szExplain = "根据参数创建一个空的页面",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 110, edirectx_fn_CDXSurface_Create1, dx::entry<110>, dx_meta_110::command)
