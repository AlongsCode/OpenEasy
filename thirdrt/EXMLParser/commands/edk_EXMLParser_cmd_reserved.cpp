#include "../library.hpp"

// 原库保留的空槽位：动态表 m_pCmdsFunc 与 NL_GET_CMD_FUNC_NAMES 对应项均为 nullptr。
#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info reserved{
    .m_szName = "???",
    .m_szEgName = "",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace

EDK_REG_CMD_RECORD(EXMLParser, 24, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(EXMLParser, 25, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(EXMLParser, 26, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(EXMLParser, 27, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(EXMLParser, 28, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(EXMLParser, 29, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
#endif
