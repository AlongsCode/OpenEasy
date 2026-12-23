#include "../components.hpp"

// 命令 15「是否可用」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(15, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否可用",
    .m_szEgName = "IsValid",
    .m_szExplain = "返回真表示文本到语音引擎已安装并初始化成功，本对象可正常工作；返回假表示本对象目前无法工作（通常是因为没有安装 MS Speech SDK 5.1），所有方法都将直接返回而不执行任何功能。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 15, espeechengine_fnIsETextToSpeechInitOK,
    implement, command)
