#include "../units/tree.hpp"

// 命令 89「置检查框状态」

namespace {
using namespace iext::units;

void tVSetStateImageIndex(Receiver<Tree> c, int index, int state, std::optional<bool> children) {
    c->set_check(index, state, children.value_or(false));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "项目索引",
        .m_szExplain = "0 为项目一，1 为项目二，如此类推。在参数“连同子项目”为真的情况下，此参数可为-1，表示设置所有项目的检查框状态。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "检查框状态",
        .m_szExplain = "此参数对应“检查框图片组”中某个图片的索引，从0开始。默认情况下，0表示未选中，1表示已选中，2表示半选中。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "连同子项目",
        .m_szExplain = "如果此参数为真，则参数“项目索引”所指定项目的所有子项目也被一并设置其检查框状态。默认为假。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置检查框状态",
    .m_szEgName = "SetStateImageIndex",
    .m_szExplain = "设置项目的检查框状态",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 89, iext_fnTVSetStateImageIndex,
    edk::detail::invoke_thunk<&tVSetStateImageIndex>, command)
