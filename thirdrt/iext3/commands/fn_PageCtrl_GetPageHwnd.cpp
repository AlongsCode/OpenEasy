#include "../units/arguments.hpp"

// 命令 61「取子夹句柄」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    // 原接口返回 32 位窗口句柄。有效子夹共享容器窗口。
    if (at(u->pages, u->resolve(a.integer(1, -1))))
        r->m_int = HandleToLong(u->window);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain =
            "指定欲取其窗口句柄的子夹。子夹索引从0开始。如果本参数被省略或值为-1，表示取当前子夹的窗口句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子夹句柄",
    .m_szEgName = "GetPageHwnd",
    .m_szExplain = "取指定子夹的窗口句柄。如果省略参数，或参数值为-1，表示取当前子夹的窗口句柄。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 61, iext3_fn_PageCtrl_GetPageHwnd, iext3::run_command<&implement>, command)
