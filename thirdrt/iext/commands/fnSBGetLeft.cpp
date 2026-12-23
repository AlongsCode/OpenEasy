#include "../units/bars.hpp"

// 命令 28「取栏目左边」

namespace {
using namespace iext::units;

int sBGetLeft(Receiver<Status> c, int index) {
    auto r = c->rect(index);
    return r.left;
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
    .m_szName = "取栏目左边",
    .m_szEgName = "GetLeft",
    .m_szExplain = "取回指定栏目在状态条中显示区域的左边位置，单位为像素",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 28, iext_fnSBGetLeft,
    edk::detail::invoke_thunk<&sBGetLeft>, command)
