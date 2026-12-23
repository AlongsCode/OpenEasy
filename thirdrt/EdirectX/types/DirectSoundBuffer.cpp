#include "../library.hpp"

// 类型 8「WAVE声音」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "CDXSoundBuffer对象句柄", .m_szEgName = "CDXSoundBuffer Ojbect",
      .m_szExplain = "", .m_dwState = abi::ElementState::Hidden, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "WAVE声音",
    .m_szEgName = "DirectSoundBuffer",
    .m_szExplain = "本数据类型封装了DirectSoundBuffer对象，提供了在游戏中播放WAVE声音文件的支持。",
    .m_nCmdCount = 17,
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

EDK_REG_TYPE_RECORD(EdirectX, 8, dataType)
