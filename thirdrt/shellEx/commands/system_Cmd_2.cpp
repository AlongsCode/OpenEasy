#include "../runtime.hpp"

// 命令 13「执行子程序」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    if(!result)return;
    *result={};
    if(!args||argc<1||!args[0].m_dwSubCodeAdr)return;
    using Callback=int (EDK_WINAPI*)(std::intptr_t);
    auto call=reinterpret_cast<Callback>(args[0].m_dwSubCodeAdr);
    result->m_int=call(argc>1?args[1].m_intptr:0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "指针地址",
        .m_szExplain = "指针的地址",
        .m_dtType = abi::sdt_sub_ptr,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "参数",
        .m_szExplain = "参数",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "执行子程序",
    .m_szEgName = "CallPtr",
    .m_szExplain = "执行一个易语言的子程序。",
    .m_shtCategory = 4,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(shellEx, 13, shellex_system_Cmd_2,
    implement, command)
