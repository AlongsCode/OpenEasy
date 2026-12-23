#include "../components.hpp"

// 命令 38「移到」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(38, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目标记录号",
        .m_szExplain = "本参数提供目标记录号值，该值从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "移到",
    .m_szEgName = "Move",
    .m_szExplain = "移到指定记录",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 38, edb_Move_RS,
    implement, command)
