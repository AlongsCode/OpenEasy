#include "../components.hpp"

// 命令 14「打开」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(14, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "命令文本",
        .m_szExplain = "本参数可以是SQL语句、数据表名、XML或ADTG持久文件名，或存储过程调用语句，具体视参数“命令类型”而定。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "命令类型",
        .m_szExplain = "本参数提供指定命令文本的类型，可以为以下常量或数值之一：1、#SQL语句；2、#数据表名；4、#存储过程；256、持久文件名。如果要打开持久文件，与本记录集绑定的数据库连接可先调用“数据库连接.连接持久文件()”。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "游标类型",
        .m_szExplain = "可以为以下常量或数值之一：1、#无游标；2、#服务器端游标；3、#客户端游标。如果此参数被省略，默认为 #客户端游标。以上三个常量分别对应ADO中CursorLocationEnum类型常量 adUseNone, adUseServer, adUseClient，如不理解请保持默认值不变。在某些情况下设置为 #服务器端游标 可解决对Access数据库执行SQL语句不能应用like操作符的错误。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "打开",
    .m_szEgName = "Open",
    .m_szExplain = "打开记录集。根据参数“命令类型”的不同，可以打开SQL记录集、数据库表、XML或ADTG持久文件，或执行存储过程。执行成功返回真，否则返回假。注意：必须先使用“数据库连接”连接数据库，再用“记录集.置连接()”关联数据库连接，然后才能打开记录集进行数据操作。",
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

EDK_DEFINE_NAMED_RAW_CMD(eDB, 14, edb_Open_RS,
    implement, command)
