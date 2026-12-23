#include "../units/bars.hpp"

// 命令 47「去除状态」

namespace {
using namespace iext::units;

void tBRemoveState(Receiver<Toolbar> c, int index, int flags) {
    if (!c->valid(index)) return;
    auto current = SendMessageW(c->window, TB_GETSTATE, index + 1, 0) ^ TBSTATE_ENABLED;
    BYTE value = BYTE((current & ~flags) ^ TBSTATE_ENABLED);
    SendMessageW(c->window, TB_SETSTATE, index + 1, value);
    c->buttons[index].state = value;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "按钮索引",
        .m_szExplain = "0 为按钮一，1 为按钮二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "按钮状态",
        .m_szExplain = "本参数指定按钮的存在状态。状态值为 0 或者以下常量值任意组合(相加)： 1: #选中； 2: #按下； 4: #禁止； 8: #隐藏； 16: #变灰。 其中“选中”状态在类型为多选按钮或单选按钮时有效，“按下”状态在类型为普通按钮时有效。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "去除状态",
    .m_szEgName = "RemoveState",
    .m_szExplain = "从按钮的存在状态中去除指定状态值",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 47, iext_fnTBRemoveState,
    edk::detail::invoke_thunk<&tBRemoveState>, command)
