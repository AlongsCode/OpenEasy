#include "../components.hpp"

// 命令 54「置命令超时」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(54, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "超时时间",
        .m_szExplain = "单位为秒。0表示超时时间为无限长。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置命令超时",
    .m_szEgName = "SetCommandTimeout",
    .m_szExplain = "用于限制数据库操作命令的最长执行时间，以秒为单位，若时间超出，则命令执行失败并提前返回",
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

EDK_DEFINE_NAMED_RAW_CMD(eDB, 54, edb_SetCommandTimeout_DB,
    implement, command)
