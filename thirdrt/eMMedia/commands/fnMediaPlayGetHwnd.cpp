#include "../components.hpp"

// 命令 59「取句柄」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(59, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取句柄",
    .m_szEgName = "GetHwnd",
    .m_szExplain = "获取当前视频播放窗口的Windows 窗口句柄",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 59, emmedia_fnMediaPlayGetHwnd,
    implement, command)
