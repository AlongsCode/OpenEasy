#include "arguments.hpp"
#include "../units/units.hpp"

// 命令 1「结束」

namespace {
void fnEnd(abi::mdata_inf *, int argc, abi::mdata_inf *args) {
    jedi::Arguments arguments{args, argc};
    if (auto component = arguments.unit<jedi::CaptionButton>())
        component->end();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "结束",
    .m_szEgName = "End",
    .m_szExplain = "鼠标手势结束。在本组件上放开鼠标左键时，会自动调用本方法",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(jedi, 1, jedi_End, jedi::run_command<&fnEnd>, command)
