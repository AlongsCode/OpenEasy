#include "../library.hpp"

// 原版保留槽。
#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "",
    .m_szEgName = "",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
}

EDK_REG_CMD_RECORD(HtmlView, 5, 0, (::edk::cmd_slot{command, nullptr, nullptr}))
EDK_REG_CMD_RECORD(HtmlView, 6, 0, (::edk::cmd_slot{command, nullptr, nullptr}))
EDK_REG_CMD_RECORD(HtmlView, 7, 0, (::edk::cmd_slot{command, nullptr, nullptr}))
EDK_REG_CMD_RECORD(HtmlView, 9, 0, (::edk::cmd_slot{command, nullptr, nullptr}))
EDK_REG_CMD_RECORD(HtmlView, 10, 0, (::edk::cmd_slot{command, nullptr, nullptr}))
#endif
