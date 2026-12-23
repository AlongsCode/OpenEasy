#include "../components.hpp"

// 命令 53「连接持久文件」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(53, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "连接持久文件",
    .m_szEgName = "ConnectPersist",
    .m_szExplain = "用于连接持久文件，如：用“记录集.保存到XML()”生成的XML文件，或用“记录集.保存到ADTG()”生成的ADTG文件。参见“记录集.打开()”。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eDB, 53, edb_ConnectPersist,
    implement, command)
