#include "../library.hpp"

// 原库保留的空槽位：动态表 m_pCmdsFunc 与 NL_GET_CMD_FUNC_NAMES 对应项均为 nullptr。
#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info reserved{
    .m_szName = "???",
    .m_szEgName = "???",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace

EDK_REG_CMD_RECORD(commobj, 0, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 1, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 2, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 3, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 4, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 5, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 6, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 7, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 8, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 9, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 10, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 11, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 12, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 13, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 14, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 15, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 16, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 17, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 18, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 19, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 30, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 31, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 32, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 33, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 39, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 40, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 41, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 42, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 43, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 44, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 53, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 54, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 55, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 56, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 57, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 58, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 59, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 60, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 61, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 62, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 63, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 64, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 65, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 68, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 69, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 74, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 75, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 76, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 77, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 78, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 79, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 91, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 92, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 93, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 99, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 100, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 101, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 102, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 103, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 104, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 105, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 106, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 107, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 108, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 109, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 110, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 111, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 112, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 113, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 114, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 115, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 116, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 117, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 118, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 119, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 120, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 121, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 122, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 123, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 124, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 125, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 128, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 129, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 134, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 135, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 136, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 137, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 138, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
EDK_REG_CMD_RECORD(commobj, 139, -1, (::edk::cmd_slot{reserved, nullptr, nullptr}))
#endif
