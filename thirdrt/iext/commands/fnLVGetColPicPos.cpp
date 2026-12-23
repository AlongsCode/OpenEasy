#include "../list_view/control.hpp"

// 命令 75「图片是否居右」

namespace {
using namespace iext::list_view;

bool getColPicPos(Control list, int column) {
    return (list.column(column, LVCF_FMT).fmt & LVCFMT_BITMAP_ON_RIGHT) != 0;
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
    .m_szName = "图片是否居右",
    .m_szEgName = "GetColPicPos",
    .m_szExplain = "如果报表型列表框中指定列的图片居右显示，返回真，否则返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 75, iext_fnLVGetColPicPos,
    edk::detail::invoke_thunk<&getColPicPos>, command)
