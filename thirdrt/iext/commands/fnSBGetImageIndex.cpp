#include "../units/bars.hpp"

// 命令 27「取图片」

namespace {
using namespace iext::units;

int sBGetImageIndex(Receiver<Status> c, int index) { return c->valid(index) ? c->parts[index].image : -1; }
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
    .m_szName = "取图片",
    .m_szEgName = "GetPic",
    .m_szExplain = "取回指定栏目的图片索引，图片索引指向图片组属性中的某一图片，从 0 开始，-1 表示本栏目无图片标志",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 27, iext_fnSBGetImageIndex,
    edk::detail::invoke_thunk<&sBGetImageIndex>, command)
