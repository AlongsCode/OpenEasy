#include "../components.hpp"

// 命令 53「取重复次数」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(53,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取重复次数",
    .m_szEgName = "GetReaptCount",
    .m_szExplain = "取精灵播放的重复次数，-1一表示一直重复。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 53, evectoraframe_fn_Sprite_GetRepeatCount,
    implement, command)
