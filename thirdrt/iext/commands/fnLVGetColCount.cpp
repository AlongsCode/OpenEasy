#include "../list_view/control.hpp"

// 命令 79「取列数」

namespace {
using namespace iext::list_view;

int getColCount(Control list) {
    return list.columns();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取列数",
    .m_szEgName = "GetColCount",
    .m_szExplain = "返回报表型列表框中列的总数",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext, 79, iext_fnLVGetColCount,
    edk::detail::invoke_thunk<&getColCount>, command)
