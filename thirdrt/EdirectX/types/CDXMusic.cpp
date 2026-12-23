#include "../library.hpp"

// 类型 4「MIDI音乐」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {193, 194, 195, 196, 197, 198, 199, 200};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "CDXMusic对象句柄", .m_szEgName = "CDXMusic Object",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "MIDI音乐",
    .m_szEgName = "CDXMusic",
    .m_szExplain = "本数据类型支持在游戏中打开和播放MIDI音乐。",
    .m_nCmdCount = 8,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win)),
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

EDK_REG_TYPE_RECORD(EdirectX, 4, dataType)
