#include "../components.hpp"

// 命令 0「创建」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(0, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建",
    .m_szEgName = "StartSpeech",
    .m_szExplain = "支持库升级后会自动创建语音引擎，因而此命令已被取消。如果您打开了以前的源代码，由于此命令不存在而编译失败，请直接删除对此命令的调用即可。如果需要重新创建语音引擎，请调用“重新创建并初始化()”。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 0, espeechengine_fnStartSpeech,
    implement, command)
