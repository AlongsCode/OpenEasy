#include "arguments.hpp"
#include "../units/units.hpp"

// 命令 0「开始」

namespace {
void fnStart(abi::mdata_inf *, int argc, abi::mdata_inf *args) {
    jedi::Arguments arguments{args, argc};
    if (auto component = arguments.unit<jedi::CaptionButton>())
        component->start(arguments.integer(1), arguments.integer(2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "鼠标横向位置",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "鼠标纵向位置",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "开始",
    .m_szEgName = "Start",
    .m_szExplain = "开始处理鼠标手势。当在本组件上按下鼠标左键时，会自动调用本方法",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(jedi, 0, jedi_Start, jedi::run_command<&fnStart>, command)
