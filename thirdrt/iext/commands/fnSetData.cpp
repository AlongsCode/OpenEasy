#include "../units/tree.hpp"

// 命令 9「置项目数值」

namespace {
using namespace iext::units;

bool setData(Receiver<Tree> c, int index, std::optional<int> value) {
    TVITEMW item{};
    item.hItem = c->at(index);
    item.mask = TVIF_PARAM;
    item.lParam = value.value_or(0);
    return c->set(item);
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
    {
        .m_szName = "欲置入的项目数值",
        .m_szExplain = "该数值与指定项目相关联。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置项目数值",
    .m_szEgName = "SetData",
    .m_szExplain = "设置与指定项目相关联的数值。成功返回真，失败返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 9, iext_fnSetData,
    edk::detail::invoke_thunk<&setData>, command)
