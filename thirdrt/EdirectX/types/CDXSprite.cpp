#include "../library.hpp"

// 类型 9「精灵」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "CDXSprite对象句柄", .m_szEgName = "CDXSprite Ojbect",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "精灵",
    .m_szEgName = "CDXSprite",
    .m_szExplain = "本数据类型提供了对活动精灵的支持。",
    .m_nCmdCount = 39,
    .m_pnCmdsIndex = methods,
    .m_dwState = abi::DataTypeState::Hidden | static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 1,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(EdirectX, 9, dataType)
