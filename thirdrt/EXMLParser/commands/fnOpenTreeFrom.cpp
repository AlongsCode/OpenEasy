#include "../library.hpp"
#include "../exml_api.hpp"

// 命令 1「导入」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::exml_lib::cmd_OpenTreeFrom(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "XML文件名或字节集",
        .m_szExplain = "指定欲导入的XML文件名称或欲导入的XML字节集数据。如果参数类型为“文本型”，则从文件导入（文件名可以是绝对路径名，也可以是相对路径名）；如果参数类型为“字节集型”，则从字节集导入；其它类型不予处理。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "导入",
    .m_szEgName = "LoadFrom",
    .m_szExplain = "从XML文件或字节集中导入数据，并根据该数据重建XML树（如果XML树已经创建，则自动释放当前XML树，然后执行导入操作）。该方法执行成功返回真，执行失败返回假。本方法将对导入的数据进行必要的语法检查，如果发现非法的数据格式，将直接返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EXMLParser, 1, exmlparser_fnOpenTreeFrom,
    implement, command)
