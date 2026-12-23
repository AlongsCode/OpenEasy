#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 34「取内容高度」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto source = a.unit<CartoonObject>();
    if (!source)
        return;
    Sprite obj;
    obj.init(*source);
    auto rc = obj.bounds();
    r->m_int = rc.bottom - rc.top;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取内容高度",
    .m_szEgName = "GetContextHeight",
    .m_szExplain = "返回当前文字或图片内容的显示高度，单位为像素点",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 34, iext2_fnCartoonObjectGetHeight, iext2::run_command<implement>, command)
