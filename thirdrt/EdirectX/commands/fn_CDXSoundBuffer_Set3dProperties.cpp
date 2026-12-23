#include "../library.hpp"

// 命令 243「置3d属性」

#ifndef __E_STATIC_LIB
namespace dx_meta_243 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "处理模式",
        .m_szExplain = "3D声音处理模式。可以为以下常量值之一：0、#声音常量.正常3D模式；1、#声音常量.关联3D模式；2、#声音常量.关闭3D模式。默认值为0。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "最小距离",
        .m_szExplain = "默认值为1.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "最大距离",
        .m_szExplain = "默认值为1000000000.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "X速度",
        .m_szExplain = "默认值为1.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Y速度",
        .m_szExplain = "默认值为1.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Z速度",
        .m_szExplain = "默认值为1.0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置3d属性",
    .m_szEgName = "Set3dProperties",
    .m_szExplain = "设置3d声音缓冲的处理模式、最小/最大距离、速率等属性。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 243, edirectx_fn_CDXSoundBuffer_Set3dProperties, dx::entry<243>, dx_meta_243::command)
