# EdirectX（DirectX 2D 支持库）

C++/EDK 实现，保留原版 GUID、16 个类型、284 个命令槽及输入设备事件。图形基于 32 位 DIB + WIC（全屏以客户区缩放呈现，不切换显示模式），输入基于窗口消息与 XInput，音频基于 DirectSound / MCI / WinMM。仅支持 Windows MSVC。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64> -Libraries EdirectX`
