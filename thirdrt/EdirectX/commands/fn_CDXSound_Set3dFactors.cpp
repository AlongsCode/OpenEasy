#include "../library.hpp"

// 命令 218「置3D听者因子」

#ifndef __E_STATIC_LIB
namespace dx_meta_218 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "多普勒因子",
        .m_szExplain = "取值范围：0.0 - 10.0；默认值为1.0。取0.0时表示不计算多普勒效应；取1.0时表示使用真实世界的多普勒效应；大于1.0的值都将合成多普勒效应。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "衰减因子",
        .m_szExplain = "通过调整衰减因子来表示声音的对象和听者之间的距离，取值范围：0.0 - 10.0；默认值为1.0。如果衰减值小于1.0（但大于0.0），表示声音比在真实世界中传播的路程更远。如果衰减值大于1.0，则表示声音比在真实世界中传播的距离短得多。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "距离因子",
        .m_szExplain = "取值范围：1.0 - 1000000000.0，默认值为1。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置3D听者因子",
    .m_szEgName = "Set3dFactors",
    .m_szExplain = "设置3D听者因子。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 218, edirectx_fn_CDXSound_Set3dFactors, dx::entry<218>, dx_meta_218::command)
