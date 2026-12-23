#include "../library.hpp"

// 类型 5「CD音乐」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {201, 202, 203, 204, 205, 206, 207, 208, 209, 210};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "CDXMusicCd对象句柄", .m_szEgName = "CDXMusicCd Object",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "CD音乐",
    .m_szEgName = "CDXMusicCd",
    .m_szExplain = "本数据类型支持在游戏中打开和播放CD音乐。",
    .m_nCmdCount = 10,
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

EDK_REG_TYPE_RECORD(EdirectX, 5, dataType)
