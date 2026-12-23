#include "command.hpp"

// 命令 3「是否正在下载」

namespace {
using namespace htmlview;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    if (auto viewer = Arguments{args, argc}.unit<HtmlViewer>())
        result->m_bool = viewer->browser.busy();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否正在下载",
    .m_szEgName = "GetBusy",
    .m_szExplain = "如果当前正在下载文档或执行页面跳转，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

HTMLVIEW_COMMAND(3, htmlview_fnGetBusy)
