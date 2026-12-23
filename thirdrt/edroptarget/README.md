# edroptarget（拖放支持库）

C++/EDK 实现 OLE 拖放组件，保留 2 个命令、12 个属性与 4 个事件（统一返回 UTF-8 文本，单次拖放按文件 > URL > HTML > 纯文本顺序派发首个已启用事件）。仅支持 Windows MSVC。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64> -Libraries edroptarget`
