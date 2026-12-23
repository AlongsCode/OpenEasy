#include "../units/arguments.hpp"

// 命令 67「禁止子夹」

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
    page->enabled = a.integer(2, 1) == 0;
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲禁止的子夹。子夹索引从0开始。如果本参数被省略或值为-1，表示禁止当前子夹。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否禁止",
        .m_szExplain = "指定禁止还是取消禁止子子夹。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "禁止子夹",
    .m_szEgName = "DisablePage",
    .m_szExplain =
        "禁止或取消禁止指定子夹。被禁止的子夹将不接受鼠标点击，但可以通过“现行子夹”属性将其设置为当前子夹。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 67, iext3_fn_PageCtrl_DisablePage, iext3::run_command<&implement>, command)
