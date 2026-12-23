#include "arguments.hpp"
#include "../units/units.hpp"

// 命令 4「按下」

namespace {
void fnDoClick(abi::mdata_inf *, int argc, abi::mdata_inf *args) {
    jedi::Arguments arguments{args, argc};
    if (auto component = arguments.unit<jedi::DirectoryEdit>())
        component->click();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "按下",
    .m_szEgName = "DoClick",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(jedi, 4, jedi_DoClick_2, jedi::run_command<&fnDoClick>, command)
