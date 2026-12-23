#include "../units/tree.hpp"

// 命令 15「进入编辑」

namespace {
using namespace iext::units;

void edit(Receiver<Tree> c, int index) {
    if (auto h = c->at(index)) TreeView_EditLabel(c->window, h);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "0 为项目一，1 为项目二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "进入编辑",
    .m_szEgName = "Edit",
    .m_szExplain = "让指定项目进入编辑状态，执行本命令成功的前提是“允许编辑”属性为真",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 15, iext_fnEdit,
    edk::detail::invoke_thunk<&edit>, command)
