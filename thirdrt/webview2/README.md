# webview2 — Edge WebView2 浏览器支持库

面向 OpenEasy / 易镜（EasyLens）的 Edge WebView2 支持库。采用类对象 + 事件 + 任务队列模型，无外部运行库依赖，支持 Windows x86 / x64，动态 `.fne` 与静态 `_static.lib` 双模。

## 能力概览

- 浏览器生命周期、配置对象、用户数据 / Profile、Cookie 管理、下载、打印 / PDF、截图、页内查找
- 网络拦截、请求 / 响应对象、资源替换、CDP 通用调用与事件、WebSocket 事件、HAR / 日志脱敏
- 环境模板、登录态导入导出（Cookie / localStorage / sessionStorage / IndexedDB）、弹窗继承环境
- `定位器` 智能元素定位（CSS / XPath / 文本 / role / label / placeholder / testid、iframe、Shadow DOM、自动等待）、现代前端框架兼容填充、批量执行填表、CSV / JSON 数据驱动、重试、续跑与人工接管
- JS Hook 框架（fetch / XHR / WebSocket / crypto.subtle / CryptoJS / JSON.stringify / Date.now / Math.random）、可复现调试、Worker 调试、脚本搜索 / 条件断点 / 黑盒、请求回放与签名计算
- AppUI 应用界面：无边框窗口、JS RPC 桥（`window.epl`）、开发模式、托盘 / 热键 / 通知 / 剪贴板 / 单实例、多窗口与窗口状态
- 任务队列、失败快照与任务轨迹

当前版本 **4.14.0**：844 条命令、28 个类型、79 个事件、113 个常量。完整 API 见 [webview2_api.md](webview2_api.md)。

## 构建

依赖仓库内的 `edk/include` 与 Microsoft Edge WebView2 SDK（CMake 会自动从 NuGet 下载 `Microsoft.Web.WebView2` 并静态链接 `WebView2LoaderStatic.lib`，也可用 `-DWEBVIEW2_SDK_ROOT=...` 指定本地解压目录）：

```powershell
# x64 开发者命令行
.\scripts\build-thirdrt.ps1 -Platform win64 -Libraries webview2

# x86 开发者命令行
.\scripts\build-thirdrt.ps1 -Platform win32 -Libraries webview2
```

构建产物位于 `thirdrt/webview2/out/{win32,win64}/`：

- `webview2.fne`
- `webview2_static.lib`

运行时需要目标机器已安装 Microsoft Edge WebView2 Runtime（Windows 11 通常自带，Windows 10 可安装 Evergreen Runtime）。本库已将 `WebView2LoaderStatic.lib` 静态链接进产物，不需要额外分发 `WebView2Loader.dll`。

## 目录

| 文件 | 说明 |
| --- | --- |
| `webview2.cpp` | 库入口与 `GetNewInf` / 命令表导出 |
| `webview2_meta.inc` / `webview2_version.inc` | 由 `schema.js` 生成的库元数据与版本信息 |
| `webview2_cmd_table.inc` / `webview2_cmd_wrappers.inc` / `webview2_types_table.inc` | 命令表、包装函数与类型表（由 `schema.js` 生成） |
| `wv_*.inc` | 基础、对象、事件、网络、填表、定位器、Hook/Worker、AppUI 等实现 |
| `schema.js` | 命令 / 类型 / 事件 / 常量单一来源；修改后执行 `node schema.js` |
| `webview2_api.md` | 自动生成的 API 参考 |
| `SKILL.md` | 易镜内置 AI 的支持库随带技能 |

## 使用提示

- 在 `.eproj` 的 `libraries` 中启用 `webview2`（以及 `ert`、`win32` 等基础库）。
- 组件名为 `WebView2浏览器1` 时，事件子程序按 `_WebView2浏览器1_<事件名>` 命名。
- 本库的浏览器控制建议在 Owner（UI）线程调用；后台线程通过 `任务_提交` 执行。

示例工程与独立版本仓库：<https://github.com/winxp001/EasyWebView2>

## 许可证与归属

- 作者：winxp001（QQ：182325228）
- 提交到 OpenEasy `thirdrt/` 的版本按 OpenEasy 对应目录的 **MPL-2.0** 分发。
- 独立版 EasyWebView2 仓库同时以 **MIT License** 发布。
- 运行时依赖 Microsoft Edge WebView2；WebView2 SDK 头文件与 loader 由构建期从 Microsoft 官方 NuGet 包获取，遵循 Microsoft WebView2 SDK 许可。
