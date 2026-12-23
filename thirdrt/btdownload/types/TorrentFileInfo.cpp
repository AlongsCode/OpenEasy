#include "../library.hpp"

// 类型 4「发布文件信息」
namespace {

// 原库成员命令的编号顺序。
constexpr std::int32_t methods[] = {10, 11, 12};

constexpr abi::byte_t element7Dimensions[] = {1, 1, 0, 0, 0};

constexpr abi::byte_t element8Dimensions[] = {1, 1, 0, 0, 0};

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "服务器列表", .m_szEgName = "TrackServerList",
      .m_szExplain = "本参数表示服务器(Tracker)列表，多个服务器用“;”分隔开。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = reinterpret_cast<std::intptr_t>("") },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "注释", .m_szEgName = "Comment",
      .m_szExplain = "本参数表示此文件的注释。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "建立者", .m_szEgName = "CreateBy",
      .m_szExplain = "本参数表示此文件的建立者。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "文件目录或名称", .m_szEgName = "FilesName",
      .m_szExplain = "本参数表示此Torrent包含的文件名称，如果是单文件则就是文件名，如果是多文件则为目录名。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int64, .m_pArySpec = nullptr,
      .m_szName = "文件总长度", .m_szEgName = "FilesLength",
      .m_szExplain = "本参数表示此Torrent包含的文件总长度。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "每块长度", .m_szEgName = "PieceLength",
      .m_szExplain = "本参数表示每一块的长度。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "块数", .m_szEgName = "PieceSize",
      .m_szExplain = "本参数表示本文件一共有多少块。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int64, .m_pArySpec = element7Dimensions,
      .m_szName = "文件长度", .m_szEgName = "FileSize",
      .m_szExplain = "本参数表示如果是多文件时每一个文件的长度，数组下标与“文件名称”相对应。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = element8Dimensions,
      .m_szName = "文件名称", .m_szEgName = "FileName",
      .m_szExplain = "本参数表示如果是多文件时每一个文件的名称，数组下标与“文件长度”相对应。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "效验码", .m_szEgName = "Sha1",
      .m_szExplain = "本参数表示此文件的效验码。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_date_time, .m_pArySpec = nullptr,
      .m_szName = "建立时间", .m_szEgName = "CreateDate",
      .m_szExplain = "本参数表示此文件建立的时间。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "发布文件信息",
    .m_szEgName = "TorrentFileInfo",
    .m_szExplain = "本数据类型包括了发布文件(Torrent)中的信息。",
    .m_nCmdCount = 3,
    .m_pnCmdsIndex = methods,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 11,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(btdownload, 4, dataType)
