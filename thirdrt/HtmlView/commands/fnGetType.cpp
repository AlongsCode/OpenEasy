#include "command.hpp"

// 命令 2「取文档类型」

namespace {
using namespace htmlview;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    if (auto viewer = Arguments{args, argc}.unit<HtmlViewer>())
        result->m_pText = edk::host::clone_text(edk::os::from_wide(viewer->browser.document_type()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取文档类型",
    .m_szEgName = "GetType",
    .m_szExplain = "返回超文本浏览框中现行文档的类型文本",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

HTMLVIEW_COMMAND(2, htmlview_fnGetType)
