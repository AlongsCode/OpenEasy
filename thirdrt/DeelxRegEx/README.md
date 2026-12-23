# DeelxRegEx（普通填表/DEELX 正则支持库）

基于 DEELX 1.2（r864）的 C++/EDK 实现，保留原版 44 个命令槽与 6 个类型。`CRegexpW` 使用 `char16_t`（起止位置按 UTF-16 码元计数），`分割W` 非空结果统一保留单个结束符；修复 64 位替换长度截断问题。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64|linux-x64-glibc|android> -Libraries DeelxRegEx`（Linux 亦可使用 `bash build-linux.sh`）。
