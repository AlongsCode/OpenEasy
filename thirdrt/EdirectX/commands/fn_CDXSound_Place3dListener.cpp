#include "../library.hpp"

// 命令 219「置3D听者位置」

#ifndef __E_STATIC_LIB
namespace dx_meta_219 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "X坐标",
        .m_szExplain = "",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "Y坐标",
        .m_szExplain = "",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "Z坐标",
        .m_szExplain = "",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "前向量X坐标",
        .m_szExplain = "前向量从听者脸的外部向前指，默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "前向量Y坐标",
        .m_szExplain = "前向量从听者脸的外部向前指，默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "前向量Z坐标",
        .m_szExplain = "前向量从听者脸的外部向前指，默认值为1。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "顶向量X坐标",
        .m_szExplain = "顶向量指向上，默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "顶向量Y坐标",
        .m_szExplain = "顶向量指向上，默认值为1。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "顶向量Z坐标",
        .m_szExplain = "顶向量指向上，默认值为0。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "定位向量",
        .m_szExplain = "是否定位向量，默认值为假。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置3D听者位置",
    .m_szEgName = "Place3dListener",
    .m_szExplain = "设置3D听者的详细位置。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 219, edirectx_fn_CDXSound_Place3dListener, dx::entry<219>, dx_meta_219::command)
