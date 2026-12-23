#include "../units/bars.hpp"

// 命令 36「置图片」

namespace {
using namespace iext::units;

void sBSetImageIndex(Receiver<Status> c, int index, int value) {
    if (!c->valid(index)) return;
    c->parts[index].image = value;
    c->render();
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
    {
        .m_szName = "图片索引",
        .m_szExplain = "图片索引用于指定图片组属性中的某张图片，该图片将被显示在栏目的首部。索引值从 0 开始，-1 表示无图片。如果本参数被省略，默认值为 -1 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置图片",
    .m_szEgName = "SetPic",
    .m_szExplain = "设置指定栏目的图片索引，图片索引指向图片组属性中的某一图片，从 0 开始，-1 表示本栏目无图片标志",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 36, iext_fnSBSetImageIndex,
    edk::detail::invoke_thunk<&sBSetImageIndex>, command)
