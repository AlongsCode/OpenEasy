#include "../components.hpp"

// 命令 4「执行SQL」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(4, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "SQL语句",
        .m_szExplain = "本参数提供要执行的SQL语句。有关SQL语句的具体内容请参看SQL的专业手册",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "超时时间",
        .m_szExplain = "单位为秒，用于设定本命令最长执行时间，超时后直接返回假。本命令执行后将自动恢复先前的超时时间。如果本参数被省略或为-1，表示不设置超时时间（即自动采用先前设置的超时时间，或数据库默认的超时时间）。如果本参数为0，表示设置超时时间为无限长。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "执行SQL",
    .m_szEgName = "ExecuteSQL",
    .m_szExplain = "执行参数指定的SQL语句或存储过程调用，执行成功返回真，否则返回假。另请参考“记录集.打开()”。",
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

EDK_DEFINE_NAMED_RAW_CMD(eDB, 4, edb_Execute_DB,
    implement, command)
