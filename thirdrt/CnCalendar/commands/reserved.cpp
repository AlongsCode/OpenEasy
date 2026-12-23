#include "../library.hpp"

// 5.9 原库的保留槽。
#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info reserved{
    .m_szName = "",
    .m_szEgName = "",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace

EDK_REG_CMD_RECORD(CnCalendar, 15, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 16, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 17, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 18, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 19, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 20, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 21, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 22, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 23, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 24, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 25, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 26, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 27, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 28, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 29, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 35, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 36, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 37, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 38, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 39, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 40, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 41, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 42, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 43, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 44, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 45, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 46, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 47, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 48, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(CnCalendar, 49, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
#endif
