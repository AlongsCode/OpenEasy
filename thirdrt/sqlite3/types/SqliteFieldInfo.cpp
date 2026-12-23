#include "../library.hpp"

// 类型 9「Sqlite字段信息」
#ifndef __E_STATIC_LIB
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "名称", .m_szEgName = "Name",
      .m_szExplain = "字段名称长度不限。", .m_dwState = abi::ElementState::HasDefaultValue,
      .m_nDefault = reinterpret_cast<std::intptr_t>("") },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "类型", .m_szEgName = "Datatype",
      .m_szExplain = "可以为以下值或常量值之一：-1、(主键，整数型自增字段)； 0、(无类型)； 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 10、#文本型； 11、#字节集型； 12、#备注型。",
      .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "最大文本长度", .m_szEgName = "MaxTextLength",
      .m_szExplain = "本成员仅当字段类型为“文本型”时才有效，用作指定文本的“最大可能长度”（数据库不对此长度不作任何限制）；如果本成员值为0，表示该字段可存储任意长度的文本。如果字段类型不为“文本型”，本成员将被忽略。",
      .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "Sqlite字段信息",
    .m_szEgName = "SqliteFieldInfo",
    .m_szExplain = "描述Sqlite字段定义信息，供“Sqlite数据库.创建表()”时使用。因为Sqlite数据库本质上是无类型的数据库，因而您完全可以忽略“类型”“最大文本长度”两个成员，而仅使用“名称”成员。",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 3,
    .m_pElementBegin = elements,
};

} // namespace

EDK_REG_TYPE_RECORD(sqlite3, 9, dataType)
#endif
