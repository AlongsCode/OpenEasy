#include "../library.hpp"

// 命令 247「创建精灵对象」

#ifndef __E_STATIC_LIB
namespace dx_meta_247 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "屏幕句柄",
        .m_szExplain = "显示精灵的屏幕句柄。",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "精灵位图文件名",
        .m_szExplain = "保存精灵的位图文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "动画祯宽度",
        .m_szExplain = "一个动画祯的宽度。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "动画祯高度",
        .m_szExplain = "一个动画祯的高度。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "动画祯数",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "内存类型",
        .m_szExplain = "创建页面的内存类型。为以下三个常量值之一：0、CDXMEM_VIDEOONLY；1、CDXMEM_SYSTEMONLY；2、CDXMEM_VIDTHENSYS。默认值为2。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建精灵对象",
    .m_szEgName = "Create",
    .m_szExplain = "根据指定的屏幕句柄和位置文件创建精灵对象。创建成功返回真；否则返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 247, edirectx_fn_CDXSprite_Create, dx::entry<247>, dx_meta_247::command)
