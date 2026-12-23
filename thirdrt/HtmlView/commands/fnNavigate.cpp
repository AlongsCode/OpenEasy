#include "command.hpp"

// 命令 1「跳转」

namespace {
using namespace htmlview;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments command{args, argc};
    const auto viewer = command.unit<HtmlViewer>();
    if (!viewer) return;
    if (!command.text(2).empty()) {
        edk::host::report_error("WebView2 无法直接打开 CHM 中的页面。");
        return;
    }
    viewer->navigate(command.text(1), command.text(3));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲打开文档地址",
        .m_szExplain = "指定文档位于互联网或本机上的地址",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "CHM文件名称",
        .m_szExplain = "如果欲打开文档处于 .CHM 文件内，本参数提供该 CHM 文件的名称。如果本参数被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "目标窗口名称",
        .m_szExplain = "指定文档是否在单独窗口中打开，相同的名称指定相同的窗口。如果欲在浏览框内部打开，提供空文本参数值即可。如果本参数被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "跳转",
    .m_szEgName = "Navigate",
    .m_szExplain = "打开互联网或者本机上指定位置处的文档",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

HTMLVIEW_COMMAND(1, htmlview_fnNavigate)
