#include "../components.hpp"

// 命令 1「释放」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(1, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "释放",
    .m_szEgName = "CloseSpeech",
    .m_szExplain = "支持库升级后会自动释放语音引擎，因而此命令已被取消。如果您打开了以前的源代码，由于此命令不存在而编译失败，请直接删除对此命令的调用即可。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 1, espeechengine_fnCloseSpeech,
    implement, command)
