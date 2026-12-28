#include "../list_view/window.hpp"

// 命令 92「导入数据」

namespace {
using namespace iext::list_view;

int import_data(Control list, std::string_view path, std::optional<bool> first_row_title) {
    if (path.empty()) return 0;
    return import_table(list, edk::os::decode_to_ostring(path), first_row_title.value_or(false));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件名",
        .m_szExplain = "指定要导入的数据文件名，包含完整路径。文件分隔符自动识别（逗号或制表符），编码支持 GBK、UTF-8 和 UTF-16",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "首行为标题",
        .m_szExplain = "指定数据文件的第一行是否为列标题，如果为真则跳过第一行。如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "导入数据",
    .m_szEgName = "ImportData",
    .m_szExplain = "清除列表框中已有的全部表项，然后从数据文件中导入表项，第一列作为表项标题，其余列作为子项。成功返回导入的表项数目",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 92, iext_fnLVImportData,
    edk::detail::invoke_thunk<&import_data>, command)
