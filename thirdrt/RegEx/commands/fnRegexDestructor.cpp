#include "../library.hpp"

// 命令 2「析构函数」

namespace {

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) *result = {};
    try {
        if (auto* box = rx::get_regex_box(args, argc, 0)) {
            delete box->expr;
            box->expr = nullptr;
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("regex Destructor: unhandled exception");
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {

constexpr abi::cmd_info command{
    .m_szName = "析构函数",
    .m_szEgName = "Desstructor",
    .m_szExplain = "“正则表达式”类型的析构函数。隐藏",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree
        | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_unix)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};

} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(RegEx, 2, regex_fnRegexDestructor, implement, command)
