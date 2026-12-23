#include "../units/bars.hpp"

// 命令 26「取类型」

namespace {
using namespace iext::units;

int sBGetType(Receiver<Status> c, int index) {
    if (!c->valid(index)) return -1;
    int style = c->parts[index].style;
    return style & SBT_NOBORDERS ? 1 : style & SBT_POPOUT ? 2 : 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "栏目索引",
        .m_szExplain = "0 为栏目一，1 为栏目二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取类型",
    .m_szEgName = "GetType",
    .m_szExplain = "取回指定栏目的外观类型，返回值为以下常量值之一： 0: #凹入； 1: #无边框； 2: #凸出",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 26, iext_fnSBGetType,
    edk::detail::invoke_thunk<&sBGetType>, command)
