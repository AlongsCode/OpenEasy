#include "../units/tree.hpp"

// 命令 17「删除项目」

namespace {
using namespace iext::units;

bool deleteItem(Receiver<Tree> c, int index) {
    auto h = c->at(index);
    return h && TreeView_DeleteItem(c->window, h);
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
    .m_szName = "删除项目",
    .m_szEgName = "Delete",
    .m_szExplain = "删除树型框中的指定项目。成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 17, iext_fnDelete,
    edk::detail::invoke_thunk<&deleteItem>, command)
