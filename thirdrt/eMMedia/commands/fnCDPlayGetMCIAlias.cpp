#include "../components.hpp"

// 命令 55「取别名」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(55, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取别名",
    .m_szEgName = "GetMCIAlias",
    .m_szExplain = "获取当前对象使用的MCI控制别名",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 55, emmedia_fnCDPlayGetMCIAlias,
    implement, command)
