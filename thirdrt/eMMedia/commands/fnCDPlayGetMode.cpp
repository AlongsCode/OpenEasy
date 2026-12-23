#include "../components.hpp"

// 命令 44「取状态」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(44, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取状态",
    .m_szEgName = "GetMode",
    .m_szExplain = "返回当前光驱的状态，为以下常量值之一：0、#未知状态；1、#播放状态；2、#停止状态；3、#弹出状态和无光盘状态",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 44, emmedia_fnCDPlayGetMode,
    implement, command)
