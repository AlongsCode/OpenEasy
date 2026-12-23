#include "../units/bars.hpp"

// 命令 35「置类型」

namespace {
using namespace iext::units;

void sBSetType(Receiver<Status> c, int index, int value) {
    if (!c->valid(index)) return;
    c->parts[index].style = part_styles[std::clamp(value, 0, 2)];
    c->render();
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
    {
        .m_szName = "外观类型",
        .m_szExplain = "外观类型指定栏目的显示外观，可以为以下常量值之一： 0: #凹入； 1: #无边框； 2: #凸出。如果本参数被省略，默认值为“#凹入”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置类型",
    .m_szEgName = "SetType",
    .m_szExplain = "设置指定栏目的外观类型",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 35, iext_fnSBSetType,
    edk::detail::invoke_thunk<&sBSetType>, command)
