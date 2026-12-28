#include "../list_view/window.hpp"

// 命令 91「导出数据」

namespace {
using namespace iext::list_view;

bool export_data(Control list, std::string_view path, std::optional<int> format, std::optional<bool> header) {
    if (path.empty()) return false;
    export_table(list, edk::os::decode_to_ostring(path), std::clamp(format.value_or(0), 0, 1),
        header.value_or(true));
    return true;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件名",
        .m_szExplain = "指定导出到的数据文件名，包含完整路径",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "格式",
        .m_szExplain = "指定导出格式，0：逗号分隔的 CSV 文件，1：制表符分隔的文本文件。文件以 GBK 编码保存，可直接用 Excel 打开。如果本参数被省略，默认值为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否包含表头",
        .m_szExplain = "指定导出内容中是否包含第一行列标题。如果本参数被省略，默认值为真",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "导出数据",
    .m_szEgName = "ExportData",
    .m_szExplain = "将列表框中的所有表项导出为逗号分隔或制表符分隔的数据文件（GBK 编码），成功返回真",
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

EDK_DEFINE_NAMED_RAW_CMD(iext, 91, iext_fnLVExportData,
    edk::detail::invoke_thunk<&export_data>, command)
