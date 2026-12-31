# 易码灵枢 · 使用指南

## 启动与目录布局

双击 `EasyLens.exe` 启动易镜，新建工程默认使用 ERT：Windows 工程默认加载 `win32` 基础库，全平台程序使用 `algui`。复制整个发行目录即可迁移使用；`EasyLens` 与 `easycl` 共用目录内的支持库。示例工程均以「一例程一目录」的 `e26` 文本工程结构存放在 `examples/<例程名>/<例程名>.eproj`。升级旧 `krnln` 工程才需要 `easy_migrate.exe` 和 `ToBeDel`。缺少运行库或目标组件时可通过「工具 → 工具链管理器」或 `tools/easy_toolchain.exe` 补齐。

Windows 可执行程序与 Android APK 默认使用内置应用图标，工程或打包配置指定的图标优先，修改后需重新编译。

## 工程类型、编译目标与支持库

「程序配置」决定工程的窗口体系（Win32 或 AlGUI）；工具栏切换 Windows、Linux、Android 仅改变输出目标，不会自动转换布局。

| 操作 | 行为 |
| --- | --- |
| Windows 窗口程序改为 DLL | 在「程序配置」中选择动态链接库。窗口与事件保留，可省略启动子程序，但须有可导出的公开子程序 |
| Windows 工程切至 Linux 控制台或易模块 | 直接切换；Win32 窗口保留在工程中，Linux 目标下隐藏设计页并跳过相关窗口程序集，切回 Windows 恢复 |
| 编译为易包 | Windows 输出 PE、Linux 输出 ELF，均使用 `.epk` 并附同名 `.ec`（建议分目录保存）；Android 输出 APK |

「工具 → 支持库配置」支持按平台、启用状态和名称组合筛选，并可「扫描全部」补齐平台元数据。ERT 始终启用；核心运行时与当前窗口体系必需的库不随“全不选”移除。切至 Linux 后，普通程序集里若仍有 Windows 专用调用，编译时会报错，可用 `.属性 启用条件, Windows` 隔离，或另提供 `_启动子程序`。

在全平台工程中同时勾选 `win32` 时，组件箱仍只显示 AlGUI 组件，可用「启用条件」为同一子程序提供多平台实现：

~~~text
.子程序 弹出提示
    .属性 启用条件, Windows
信息框 (“操作成功”, 0, )

.子程序 弹出提示
    .属性 启用条件, Linux 或 Android
弹出消息框 (“操作成功”)
~~~

`Windows` 涵盖 x86/x64，`Win32` 仅指 Windows x86。同名命令可用 `win32::信息框`、`algui::弹出消息框`、`模块名::命令` 或 `普通程序集名::公开子程序` 消歧；`载入` 和 `是否已创建` 由工程窗口体系决定。

## 同一子程序中按目标选择代码

用 `条件判断`（复制文本时写作 `.条件判断开始`）按目标筛选分支，条件表达式与「启用条件」一致，从上到下只编译首个成立的分支（可嵌套，`.条件默认` 可省）：

~~~text
.条件判断开始 (Windows 且 x64)
    标准输出 (1, “Windows 64 位”)
.条件判断 (Windows)
    标准输出 (1, “Windows 32 位”)
.条件判断 (Linux)
    标准输出 (1, “Linux”)
.条件默认
    标准输出 (1, “其他目标”)
.条件判断结束
~~~

## 全平台界面、多窗口与页面

全平台程序的布局和样式保存在工程的长文本常量中，编译时自动注册事件。代码直接通过 `组件名.属性` 读写属性；组件事件按所在窗口/页面程序集与子程序名（如 `_按钮1_被单击`）绑定，改名或删除即解绑，不同窗口/页面可用同名组件与事件。详细用法见源码仓库 `docs/全平台界面设计器.md`。

| 示例工程 | 演示内容 |
| --- | --- |
| `examples/全平台-计数器/全平台-计数器.eproj` | 基础控件、属性表、JSON/CSS 同步与预览 |
| `examples/全平台-双窗口留言板/全平台-双窗口留言板.eproj` | 多窗口间读写属性、`载入` / `是否已创建` / `销毁` |
| `examples/全平台-模态窗口/全平台-模态窗口.eproj` | 模态子窗、父窗遮罩与 `可否被关闭` 拦截（含 Android 返回键） |
| `examples/全平台-日和咖啡/全平台-日和咖啡.eproj` | 多页面导航（`进入页面` / `返回上页` / `重置页面`）与响应式布局（依赖 `EDataStructure`） |
| `examples/全平台-旅行手册与嵌套页面/全平台-旅行手册与嵌套页面.eproj` | 多级嵌套页面容器的返回栈 |
| `examples/全平台-中文输入法/全平台-中文输入法.eproj` | 主窗与子窗内编辑框中文输入法与 `内容被改变` 事件 |

## 命令行跨平台构建

在发行目录运行 PowerShell：

~~~powershell
$t = (Get-Location).Path
$src = "$t\examples\全平台-计数器\全平台-计数器.eproj"
New-Item -ItemType Directory -Force .\out | Out-Null
.\easycl\easycl.exe compile $src --static --toolchain $t -o .\out\counter-x86.exe
.\easycl\easycl.exe compile $src --static --x64 --toolchain $t -o .\out\counter-x64.exe
.\easycl\easycl.exe compile $src --static --linux-x64 --toolchain $t -o .\out\counter-linux
.\tools\easy_android.exe --project $src --toolchain $t --abi x86_64 --output .\out\counter-x64.apk
.\tools\easy_android.exe --project $src --toolchain $t --abi arm64-v8a --output .\out\counter-arm64.apk
~~~

- **Android 依赖**：JDK 17、Android SDK Platform、Build Tools、NDK（打包工具 `tools/easy_android.exe` 为原生程序，不依赖 Python）。配置 `ANDROID_HOME`、`ANDROID_NDK_HOME`（或在本机写入一行路径到 `tools/android-ndk.path`）。默认调试密钥在 `~/.android/openeasy-debug.p12`；加 `--device <序列号>` 可直接安装。
- **Linux 目标**：ELF 需赋予执行权限，图形程序需 X11 环境。可选 `linux-ide` 中 `EasyLens` 须与 `libalgui.so` 同目录。

## 异步连接与文件传输（Windows / Linux）

在标注 `@异步` 的子程序中以下命令挂起协程，在同步子程序中阻塞等待；失败经 `.尝试 / .出错` 或 `@可错误` 抛出：

| 命令 | 返回 | 说明 |
| --- | --- | --- |
| `请求客户端.协程连接` | `逻辑型` | 参数：端口、地址、可选请求方式/处理函数/超时毫秒（默认 10 s）；请求方式为假须传处理函数 |
| `保密客户端.协程连接` | `逻辑型` | 先置连接公钥；参数：地址、端口、处理函数、可选参数/超时毫秒（正数为总时限，否则建连与握手各 15 s） |
| `下载对象.等待完成` | `长整数型` | `增加新任务` / `继续下载任务` 成功后调用，返回文件总字节数 |
| `FTP上传对象.等待完成` | `长整数型` | `上传文件` 成功后调用，返回文件总字节数 |

~~~text
.尝试
    客户.协程连接 (9000, “127.0.0.1”, 真, , 3000)
    结果 ＝ 客户.调用 (“server.status”, , 5000)
.出错 (错误)
    标准错误行 (错误.代码, “ ”, 错误.信息)
.尝试结束
~~~

任务结束后可重复等待；中止请调用原有停止命令，切勿在传输回调中等待自身。常见错误码：`400` 参数无效、`408` 超时、`409` 状态冲突、`499` 已停止、`502` 握手失败、`503` 连接/传输失败。

## Android 原生支持库

`static_lib/android-arm64-v8a/` 与 `static_lib/android-x86_64/` 提供 ERT、AlGUI 与 26 个原生扩展：

| 分类 | 支持库 |
| --- | --- |
| 网络与远程服务 | `internet`、`sock`、`Exmlrpc`、`ESSLayer`、`downlib`、`pop3` |
| 数据库 | `sqlite3`、`mysql` |
| 数据结构、计算与日期 | `EDataStructure`、`eCalc`、`CnCalendar` |
| 文本、正则与 XML | `cncnv`、`iconv`、`RegEx`、`DeelxRegEx`、`EXMLParser` |
| 图像与压缩 | `BmpOperate`、`eImgConverter`、`eCompress` |
| 线程、进程与其他 | `EThread`、`EInterProcess`、`commobj`、`console`、`dp1`、`eAPI`、`spec` |

- 网络/远程服务 6 库及 `mysql`、`eAPI` 链接时自动声明 `android.permission.INTERNET`（库级粒度）。
- 平台差异：`EThread` 不支持强杀线程；`CnCalendar` 仅提供日历计算（不含 Win32 控件）；`eAPI` 仅开放图像宽高、主机/IP 查询、端口检测与格式化文本；`spec` 仅开放已实现命令；`EInterProcess` 使用应用缓存目录。`ERawSock`（原始套接字权限受限）与 `btdownload`（缺 Android 依赖构建）不支持 Android。

## Android 打包、权限与发布签名

在已保存的全平台工程中通过「程序配置 → Android 打包」或「编译 → Android 打包设置」配置应用名、包名、版本、图标（PNG/WebP/JPEG/Vector XML）、打包方式、编译 SDK、权限与签名，保存为工程同名 `.android.json`（相对路径以配置文件目录为准，禁止写入密码）。

- **打包方式**：默认自动走轻量打包；用到带 Gradle 插件的支持库、SDK 配置文件或附加构建脚本时自动切换 Gradle（可用 `--backend auto|light|gradle` 覆盖，缓存就绪后可加 `--offline`）。示例见 `examples/安卓-离线名片/安卓-离线名片.eproj`。
- **权限**：合并工程、支持库与 AAR 声明；相机、麦克风等危险权限仍需运行时申请。
- **发布签名**：支持已有 JKS/P12 或新建密钥库（密码 ≥ 6 位；P12 私钥密码留空）。密码仅驻留本次会话，自动化构建通过环境变量 `EASY_ANDROID_STORE_PASSWORD` 与可选 `EASY_ANDROID_KEY_PASSWORD` 提供。F5 始终使用调试签名，F7 使用所选签名。

```json
{
  "appId": "com.example.camera",
  "label": "随手拍",
  "versionCode": 2,
  "versionName": "1.1",
  "permissions": ["android.permission.CAMERA"],
  "signing": { "mode": "release", "keystore": "../keys/camera.p12", "alias": "camera" }
}
```

~~~powershell
.\tools\easy_android.exe --generate-keystore ..\keys\camera.p12 --key-alias camera
.\tools\easy_android.exe --project .\examples\全平台-计数器\全平台-计数器.eproj --abi arm64-v8a --toolchain . --release --keystore ..\keys\camera.p12 --key-alias camera -o .\out\release.apk
~~~

已有发布配置时可省去签名参数；`--debug-sign` 临时切回调试签名，`--permission` 可重复传参（不改写配置）。

## 多端源码调试（Windows / Linux / Android）

| 快捷键 | 操作 |
| --- | --- |
| `F7` | 构建无调试探针的常规包 / APK |
| `F9` / `Ctrl+F9` | 切换断点 / 设置条件或跳过次数 |
| `F5` / `Ctrl+F5` | 启动调试（暂停时继续）/ 停止调试并清理转发 |
| `F8` / `Shift+F8` / `Ctrl+Shift+F8` | 步过 / 步入 / 步出 |
| `Ctrl+F8` | 运行到光标处 |
| `Shift+F9` | 在当前选中线程与调用层求值 |
| `Ctrl+.` | 跳回暂停点线程 `#0` 栈顶 |

- **Android**：需开启设备 USB 调试并授权（`adb devices -l` 检查；仅支持 arm64-v8a 与 x86_64）。调试经 ADB reverse 回环通信，无需网络权限与 JDWP 端口；多设备在线时弹出列表选择。
- **Linux x64**：在 Windows IDE 选择 Linux x64 + Debug 按 F5，经本机 WSL 启动临时 ELF 并连接（图形程序需 WSLg 或 X11）。F7 直接交叉编译，无需启动 WSL。
- **多线程与调用栈**：每次暂停最多收集 256 个 OS 线程（Linux/Android 最多等待其他线程 40 ms 到达下一语句；`@异步` 协程不单独列线程，暂不支持协程体内断点）。切换线程或调用层时，变量、悬停、监视和 `Shift+F9` 随选中层更新，但不改变单步目标；仅暂停点线程允许改值。示例见 `examples/全平台-源码调试/全平台-源码调试.eproj`、`examples/全平台-多线程调试/全平台-多线程调试.eproj`。
- **变量查看与修改**：支持展开数组（1 基，>100 项分组）、结构、类实例（`_自身`）及修改整数、浮点、逻辑值和可写文本（UTF-8 ≤ 16 KiB，不含 NUL；支持空文本扩容，旧值延后回收，Windows 32 槽，Linux/Android 每线程 128 局部 + 128 共享槽）。指针、日期、支持库私有对象与借用文本只读。
- **Java/Kotlin JDWP 调试**：在打包设置填入 JDWP 端口（如 `8701`）后按 F5，或命令行使用 `--adb-debug --debug-port 8701`，再用 Android Studio / `jdb -connect "com.sun.jdi.SocketAttach:hostname=127.0.0.1,port=8701"` 附加。

## Android 系统库与 Java / Kotlin 扩展

| 用途 / 示例 | 文档与入口 |
| --- | --- |
| 文件、分享、系统服务（`examples/安卓-文件管理与分享/安卓-文件管理与分享.eproj`） | [安卓系统](tools/java-edk/libraries/android_system.md)、[安卓存储](tools/java-edk/libraries/android_storage.md)、[安卓服务](tools/java-edk/libraries/android_service.md) |
| Java/Kotlin 混编与第三方 AAR（`examples/安卓-Java与Kotlin/安卓-Java与Kotlin.eproj`、`examples/安卓-二维码生成/安卓-二维码生成.eproj`、`examples/安卓-相机与扫码/安卓-相机与扫码.eproj`） | [Java EDK 说明](tools/java-edk/README.md)（支持 `--maven` 解析依赖、`--manifest-overlay` / `--manifest-placeholder` 定制清单） |
| 已有普通 JAR 导入为中文命令 | [静态方法导入工具](tools/java-edk/JAR导入.md) |
| 将易语言 DLL 工程导出为 AAR（`examples/安卓-导出计算库/安卓-导出计算库.eproj`） | [导出 AAR 说明](tools/java-edk/导出AAR.md) |

## 升级旧工程

打开旧 `krnln` 工程（源码版本 < `5.1` 且 0 号库为 `krnln`）时，确认升级会在原件旁生成 `名称.ert.e` 与 `名称.ert.e.migration.json`，不覆盖原文件。ERT 占 0 号库位，Windows 工程在依赖表末尾追加 `win32`，其余支持库索引与版本保持不变。旧窗体仍使用 Win32；需提取窗体布局时单独运行 `layout`（私有属性与事件须手工复核）。

~~~powershell
.\easy_migrate.exe inspect D:\projects\demo.e
.\easy_migrate.exe convert D:\projects\demo.e --legacy-dir .\ToBeDel --target-dir .\lib\win32 --out .\out\demo.ert.e --report .\out\demo.json
.\easy_migrate.exe layout D:\projects\demo.e --legacy-dir .\ToBeDel --report .\out\layout.json
~~~

`convert` 退出码：`0` 成功、`1` 阻断、`2` 含待修复项。`ToBeDel` 仅放 x86 `krnln.fne`（可用 `EASYCORE_LEGACY_LIB_DIR` 指定目录；读取 FNE 元数据会执行其初始化代码）。加密工程需先在原版工具链导出未加密副本。

## 运行时版本与已知缺口

ERT 1.0（431 条具名命令）与 Win32 1.0（354 条）使用独立 GUID 与符号，新工程与静态/动态产物均不依赖转换器和旧库；新建支持库宿主版本为 `6.0`、最低 ERT 版本 `1.0`。

当前未覆盖：加密模块与闭源 FNE 自动转换、大型多模块工程切换与调试、实体打印、ARM64 真机输入法/权限/旋转/生命周期全量验证、HWND 与自定义消息自动迁移、iOS 输出（可参考 AlGUI 的 UIKit 示例起步）。仓库构建与裁剪装配脚本说明见仓库根目录 `README.md`。
