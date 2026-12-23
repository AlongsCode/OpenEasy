#include "command.hpp"

// 命令 4「是否就绪」

namespace {
using namespace htmlview;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    if (auto viewer = Arguments{args, argc}.unit<HtmlViewer>())
        result->m_bool = viewer->browser.ready();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否就绪",
    .m_szEgName = "IsReady",
    .m_szExplain = "如果浏览框当前已经准备就绪，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

HTMLVIEW_COMMAND(4, htmlview_fnIsReady)
