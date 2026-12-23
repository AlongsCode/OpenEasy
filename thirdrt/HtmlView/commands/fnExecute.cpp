#include "command.hpp"

// 命令 0「执行命令」

namespace {
using namespace htmlview;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments command{args, argc};
    if (auto viewer = command.unit<HtmlViewer>())
        viewer->browser.execute(command.integer(1, -1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲执行的命令",
        .m_szExplain = "指定欲执行命令的类型，为以下常量值之一： 0: #前进； 1: #后退； 2: #到首页； 3: #到搜索页； 4: #刷新； 5: #停止； 6: #另存为； 7: #打印； 8: #打印预览； 9: #页面设置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "执行命令",
    .m_szEgName = "Execute",
    .m_szExplain = "执行指定的浏览器命令",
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

HTMLVIEW_COMMAND(0, htmlview_fnExecute)
