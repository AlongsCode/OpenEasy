#include "../units/bars.hpp"

// 命令 42「取类型」

namespace {
using namespace iext::units;

int tBGetType(Receiver<Toolbar> c, int index) {
    if (!c->valid(index)) return -1;
    auto style = c->buttons[index].style;
    for (int type = 4; type > 0; --type)
        if ((style & button_styles[type]) == button_styles[type]) return type;
    return 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "按钮索引",
        .m_szExplain = "0 为按钮一，1 为按钮二，如此类推",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取类型",
    .m_szEgName = "GetType",
    .m_szExplain = "取回指定按钮的类型，返回值为以下常量值之一： 0: #普通按钮； 1: #多选按钮； 2: #单选按钮； 3: #下拉按钮； 4: #分隔条",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 42, iext_fnTBGetType,
    edk::detail::invoke_thunk<&tBGetType>, command)
