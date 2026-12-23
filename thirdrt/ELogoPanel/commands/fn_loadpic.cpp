#include "../components.hpp"

// 命令 35「载入图片」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "图片",
        .m_szExplain = "参数名称为“图片数据”，数据类型为“通用型（all）”。注明：参数值可以为 .JPG、.GIF、.BMP、.DIB 等等被支持格式的图片数据、图片资源或图片文件名",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "图片画出横坐标",
        .m_szExplain = "图片画出横坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "图片画出竖坐标",
        .m_szExplain = "图片画出竖坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "图片画出宽度",
        .m_szExplain = "如果本参数被省略，则使用图片本身的宽度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图片画出高度",
        .m_szExplain = "如果本参数被省略，则使用图片本身的高度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "方式",
        .m_szExplain = "0 为拉伸，1 为居中，2 为平铺",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "载入图片",
    .m_szEgName = "loadpic",
    .m_szExplain = "载入一幅图片，并在指定位置显示",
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

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 35, elogopanel_fn_loadpic,
    support_components::logo_command<support_components::LogoCommand::loadpic>, command)
