#include "../library.hpp"

// 类型 6「下载设置信息」
namespace {

const abi::lib_data_type_element elements[] = {
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "每地址连接数", .m_szEgName = "PerAddressConnects",
      .m_szExplain = "本参数表示一个IP地址最多允许同时有几个连接。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 1 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "开始监听端口", .m_szEgName = "StartListenPort",
      .m_szExplain = "本参数表示监听的端口开始值。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 9001 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "结束监听端口", .m_szEgName = "EndListenPort",
      .m_szExplain = "本参数表示监听的端口结束值。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 9100 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "阻塞值", .m_szEgName = "ChokeValue",
      .m_szExplain = "本参数表示当上传比下载大多少时，就阻塞对方(不给对方上传)。单位为:千字节(KB)注：在下载完成后，本参数失效。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 2048 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "连接超时", .m_szEgName = "ConnectTimeOut",
      .m_szExplain = "本参数表示在一条连接上多长时间没有发生数据交换就断开此连接。单位为毫秒。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 60000 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "代理服务器类型", .m_szEgName = "ProxyType",
      .m_szExplain = "本参数表示代理服务器的类型0为不使用，1为HTTP1.1, 2为SOCKS5。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "代理服务器地址", .m_szEgName = "ProxyAddress",
      .m_szExplain = "本参数表示代理服务器的IP地址。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "代理服务器端口", .m_szEgName = "ProxyPort",
      .m_szExplain = "本参数表示代理服务器的端口。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "用户名", .m_szEgName = "ProxyUser",
      .m_szExplain = "本参数表示代理服务器需要验证的用户名。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_text, .m_pArySpec = nullptr,
      .m_szName = "口令", .m_szEgName = "ProxyPassword",
      .m_szExplain = "本参数表示代理服务器需要验证的口令。", .m_dwState = abi::ElementState::None, .m_nDefault = 0 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "连接服务器超时", .m_szEgName = "ConnectServerTimeOut",
      .m_szExplain = "本参数表示连接Tracker服务器时的超时。单位为毫秒。注：本超时不能低于10秒。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 30000 },
    { .m_dtType = abi::sdt_int, .m_pArySpec = nullptr,
      .m_szName = "连接下载者超时", .m_szEgName = "ConnectPeerTimeOut",
      .m_szExplain = "本参数表示连接其它下载者时的超时。单位为毫秒。注：本超时不能低于20秒。", .m_dwState = abi::ElementState::HasDefaultValue, .m_nDefault = 30000 },
};

constexpr abi::lib_data_type_info dataType{
    .m_szName = "下载设置信息",
    .m_szEgName = "GlobleInfo",
    .m_szExplain = "设置下载参数的信息",
    .m_nCmdCount = 0,
    .m_pnCmdsIndex = nullptr,
    .m_dwState = static_cast<abi::DataTypeState>(abi::dt_os(abi::os_win | abi::os_linux)),
    .m_dwUnitBmpID = 0u,
    .m_nEventCount = 0,
    .m_pEventBegin = nullptr,
    .m_nPropertyCount = 0,
    .m_pPropertyBegin = nullptr,
    .m_pfnGetInterface = nullptr,
    .m_nElementCount = 12,
    .m_pElementBegin = elements
};

} // namespace

EDK_REG_TYPE_RECORD(btdownload, 6, dataType)
