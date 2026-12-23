#include "../units/bars.hpp"

// 命令 30「取栏目宽度」

namespace {
using namespace iext::units;

int sBGetWidth(Receiver<Status> c, int index) {
    auto r = c->rect(index);
    return r.right - r.left;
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
    .m_szName = "取栏目宽度",
    .m_szEgName = "GetWidth",
    .m_szExplain = "取回指定栏目在状态条中显示区域的宽度，单位为像素",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 30, iext_fnSBGetWidth,
    edk::detail::invoke_thunk<&sBGetWidth>, command)
