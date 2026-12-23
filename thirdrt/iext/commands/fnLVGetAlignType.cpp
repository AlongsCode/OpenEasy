#include "../list_view/control.hpp"

// 命令 72「取列对齐方式」

namespace {
using namespace iext::list_view;

int getAlignType(Control list, int column) {
    const auto format = list.column(column, LVCF_FMT).fmt & LVCFMT_JUSTIFYMASK;
    return format == LVCFMT_CENTER ? 1 : format == LVCFMT_RIGHT ? 2 : 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列索引",
        .m_szExplain = "用作指定报表型列表框中项目所处的列，索引值从 0 开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取列对齐方式",
    .m_szEgName = "GetAlignType",
    .m_szExplain = "取回报表型列表框中指定列的对齐方式。返回值为以下常量之一： 0：#左对齐； 1：#中间对齐； 2：#右对齐",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 72, iext_fnLVGetAlignType,
    edk::detail::invoke_thunk<&getAlignType>, command)
