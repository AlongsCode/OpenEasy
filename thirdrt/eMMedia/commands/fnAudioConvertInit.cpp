#include "../components.hpp"

// 命令 71「初始化」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(71, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "初始化",
    .m_szEgName = "Init",
    .m_szExplain = "初始化音频转换。成功返回真，失败返回假。在使用本对象前，必须保证成功调用过本方法",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 71, emmedia_fnAudioConvertInit,
    implement, command)
