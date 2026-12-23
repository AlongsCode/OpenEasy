# EVectorAFrame（矢量动画框支持库）

C++/EDK 实现，保留原版 125 个命令槽（22 个 `暂空` 保留槽合并于 `commands/reserved.cpp`）。支持 EVA v2 存档解码/GDI 绘制与基础 FWS/CWS 无脚本 SWF 转换（渐变/位图/描边/脚本/声音尚不完整）。仅支持 Windows MSVC。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64> -Libraries EVectorAFrame`
