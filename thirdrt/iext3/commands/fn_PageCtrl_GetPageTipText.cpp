#include "../units/arguments.hpp"

// 命令 50「取子夹提示文本」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    auto page = at(u->pages, u->resolve(a.integer(1, -1)));
    if (!page)
        return;
    r->m_pText = edk::host::clone_text(page->tip);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲取其提示文本的子夹。子夹索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子夹提示文本",
    .m_szEgName = "GetPageTipText",
    .m_szExplain = "取指定子夹的提示文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 50, iext3_fn_PageCtrl_GetPageTipText, iext3::run_command<&implement>, command)
