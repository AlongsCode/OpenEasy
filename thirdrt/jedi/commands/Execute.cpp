#include "arguments.hpp"
#include "../units/units.hpp"

// 命令 7「打开」

namespace {
void fnExecute(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    jedi::Arguments arguments{args, argc};
    if (auto component = arguments.unit<jedi::TipOfDay>())
        result->m_bool = component->execute();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "打开",
    .m_szEgName = "Execute",
    .m_szExplain = "启动提示窗口",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(jedi, 7, jedi_Execute, jedi::run_command<&fnExecute>, command)
