#include "../units/tree.hpp"

// 命令 5「取项目数值」

namespace {
using namespace iext::units;

int getData(Receiver<Tree> c, int index) { return static_cast<int>(c->get(c->at(index), TVIF_PARAM).lParam); }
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
    .m_szName = "取项目数值",
    .m_szEgName = "GetData",
    .m_szExplain = "返回与指定项目相关联的数值。如果该项目不存在，将返回 0 ",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 5, iext_fnGetData,
    edk::detail::invoke_thunk<&getData>, command)
