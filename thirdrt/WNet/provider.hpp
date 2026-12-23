#pragma once
#include <windows.h>
#include <winnetwk.h>

namespace wnet {
// Production binds directly to Mpr.dll. Offline tests supply functions with
// the same Win32 signatures and never modify the desktop's network mappings.
struct Api {
    decltype(&WNetOpenEnumW) open = WNetOpenEnumW;
    decltype(&WNetEnumResourceW) next = WNetEnumResourceW;
    decltype(&WNetCloseEnum) close = WNetCloseEnum;
    decltype(&MultinetGetConnectionPerformanceW) performance = MultinetGetConnectionPerformanceW;
    decltype(&WNetGetResourceInformationW) info = WNetGetResourceInformationW;
    decltype(&WNetUseConnectionW) connect = WNetUseConnectionW;
    decltype(&WNetCancelConnection2W) cancel = WNetCancelConnection2W;
    decltype(&WNetConnectionDialog1W) map_dialog = WNetConnectionDialog1W;
    decltype(&WNetDisconnectDialog) disconnect_dialog = WNetDisconnectDialog;
    decltype(&WNetGetConnectionW) mapped = WNetGetConnectionW;
    decltype(&WNetGetUniversalNameW) universal = WNetGetUniversalNameW;
    decltype(&WNetGetLastErrorW) extended_error = WNetGetLastErrorW;
};
} // namespace wnet
