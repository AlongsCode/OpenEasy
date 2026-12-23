#include "arguments.hpp"
#include "../units/units.hpp"

// 命令 6「存入文件」

namespace {
void fnSaveToFile(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    jedi::Arguments arguments{args, argc};
    if (auto component = arguments.unit<jedi::TipOfDay>())
        result->m_bool = component->save(arguments.text(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件名",
        .m_szExplain = "路径加文件名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "存入文件",
    .m_szEgName = "SaveToFile",
    .m_szExplain = "将提示内容保存到指定文件中",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(jedi, 6, jedi_SaveToFile, jedi::run_command<&fnSaveToFile>, command)
