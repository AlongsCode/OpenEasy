#include "../library.hpp"

// 命令 11「取浏览器对象」

namespace {
// 保留原编号供已有工程加载和链接。
void implement(abi::mdata_inf* result, int, abi::mdata_inf*) {
    if (result) *result = {};
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取浏览器对象",
    .m_szEgName = "GetBrowser",
    .m_szExplain = "已废弃。原命令返回 IE 的 IWebBrowser2 对象。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::Error,
    .m_dtRetValType = 0x00010030u,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(HtmlView, 11, htmlview_fnGetBrowser,
    implement, command)
