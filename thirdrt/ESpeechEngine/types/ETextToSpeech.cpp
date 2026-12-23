#include "../library.hpp"

// 类型 0「机读文本」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {0, 1, 15, 2, 3, 4, 5, 6, 7, 8, 9, 10, 16};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "ETextToSpeechObjectData*", .m_szEgName = "",
      .m_szExplain = "", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "notuse", .m_szEgName = "",
      .m_szExplain = "不再使用，为了向下兼容必须保留", .m_dwState = abi::ElementState::HasDefaultValue | abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "机读文本",
    .m_szEgName = "ETextToSpeech",
    .m_szExplain = "该数据类型提供文本数据转换成语音或声音文件输出。本类型对象会自动创建、初始化和销毁。",
    .m_nCmdCount = 13,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 2,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(ESpeechEngine, 0, dataType)
