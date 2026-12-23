#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 109「置写出位置」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    s.canvas.cursor = {a.integer(1), a.integer(2)};
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向写出位置",
        .m_szExplain = "如果本参数被省略，则使用现行横向写出位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "纵向写出位置",
        .m_szExplain = "如果本参数被省略，则使用现行纵向写出位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置写出位置",
    .m_szEgName = "SetWritePos",
    .m_szExplain = "设置下次使用“写文本行”或“写出”命令输出数据时的位置",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 109, iext2_fnCartoonSetWritePos, iext2::run_command<implement>, command)
