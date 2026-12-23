#include "command.hpp"

// 命令 8「提交数据」

namespace {
using namespace htmlview;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments command{args, argc};
    if (auto viewer = command.unit<HtmlViewer>()) {
        const auto payload = command.bytes(2);
        std::vector<unsigned char> data;
        if (!payload.empty()) data.assign(payload.begin(), payload.end());
        result->m_bool = viewer->navigate(command.text(1), {}, true, command.text(3), std::move(data));
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "URL",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数据",
        .m_szExplain = "",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数据头",
        .m_szExplain = "每项数据的格式为“名称: 值”，各项之间以 #换行符 分隔。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "提交数据",
    .m_szEgName = "HttpPost",
    .m_szExplain = "使用HTTP POST方式提交数据",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

HTMLVIEW_COMMAND(8, htmlview_fnHttpPost)
