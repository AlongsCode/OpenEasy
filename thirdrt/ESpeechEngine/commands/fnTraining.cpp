#include "../components.hpp"

// 命令 13「训练」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(13, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "训练",
    .m_szEgName = "Training",
    .m_szExplain = "通过训练可以提高系统语音识别引擎的识别精确度，训练越多，识别系统对训练人的语音辨认越好，退出程序后，该训练结果仍然保留",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ESpeechEngine, 13, espeechengine_fnTraining,
    implement, command)
