#include "../library.hpp"

// 命令 12「取子匹配文本」
// 所属类 edk_lib::regex_lib::SearchResult

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const std::int32_t sub_idx = rx::get_int_arg(args, argc, 2, -1);
        rx::extract_capture_to_result(result, args, argc, 1, sub_idx, 3);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("SearchResult GetSubMatchText: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

const abi::arg_info arguments[] = {
    {
        .m_szName = "被搜索的文本",
        .m_szExplain = "应该使用和所属的“正则表达式.搜索”命令同样的参数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "子表达式索引",
        .m_szExplain = "欲取其值的子表达式。该参数对应与正则表达式中的一个子表达式（以圆括号标记）。索引从1开始",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始位置",
        .m_szExplain = "该命令调用成功后，本参数存放取得的子文本在整个被搜索文本中的起始位置",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子匹配文本",
    .m_szEgName = "GetSubMatchText",
    .m_szExplain = "取得与正则表达式中某个子表达式匹配的子文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 12, regex_fnMatchResultsGetSubMatchPos, implement, command)
