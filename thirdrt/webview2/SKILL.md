---
name: easywebview2
description: OpenEasy / 易镜（EasyLens）e26 工程开发与 EasyWebView2 v4.14 支持库统一指南。用于编写、修改或排查 e26 项目（.eproj/.ez/.ui.ez）、e26 语法与并发、AlGUI 全平台界面、Win32 窗体、ERT 核心库与扩展支持库、easycl 编译校验，以及 webview2 支持库的浏览器导航、网络/CDP、定位器与填表、Hook/Worker/签名调试、AppUI 与 JS RPC、Vue 3 / Element Plus 界面和构建排障。
---

# OpenEasy / 易镜程序开发与 EasyWebView2 支持库指南

## 适用范围

当任务涉及 **OpenEasy / 易镜（EasyLens）e26 工程** 或 **EasyWebView2 支持库** 时使用本技能：

- 编写/修改 `.eproj`、`.ez`、`.ui.ez`、`*.win.ez`、`globals.global.ez`、`types.type.ez`、`consts.const.ez`、`extern.extern.ez`
- 使用 e26 现代语法、通用属性、异步/并发、ERT 核心库与官方扩展支持库
- 使用 AlGUI 全平台界面（`UniversalApp`）或传统 Win32 窗体（`WinForm`）
- 使用 `easycl` / MCP 校验、编译、打包、发布
- 使用 `webview2` 支持库控制浏览器、网络/CDP、定位器与自动填表、Hook/Worker/签名调试、AppUI 窗口与 JS RPC、Vue 3 / Element Plus 界面

当前支持库：**EasyWebView2 v4.14.0**，844 条命令、28 个类型、79 个事件、113 个常量。

核心原则：**零臆造 API，先查工程与技能，再改源码，最后校验归零并实际运行验证。**

## 一、开发流程（五步闭环）

1. **先探明工程**：读 `<工程>.eproj` 和 `src/` 现有文件，确认 `standard`、`target`、入口、已启用支持库与命名约定；不要凭印象假设结构。
2. **选对工程类型**：`WinForm` 只能用 Win32 窗体，`UniversalApp` 只能用 AlGUI 窗口/页面，不能混用；`WinConsole` / `LinuxConsole` 以 `_启动子程序` 为入口。
3. **先读技能再查 SDK**：
   - 通用 e26 规则、AlGUI/Win32 界面、ERT、属性与编译排障使用 OpenEasy 内置 `ai/skills/`；
   - 本支持库 API、对象模型与配方先读 `webview2_api.md`；
   - webview2 细节查 [webview2_api.md](webview2_api.md)；
   - 不确认命令名、参数顺序、返回类型时用 `easycl mcp`（`openeasy_search_sdk`）或 `easycl` CLI / `lib.meta.json` 核实，**严禁编造**。
4. **直接编辑纯文本源码**：全部文件为 **UTF-8 无 BOM**；`.eproj` 为 JSONC 清单；源文件直接读写，不要手工破坏 `.ui.ez` 中的布局/样式常量。
5. **校验归零再交付**：修改后执行：
   ```bat
   easycl check <工程.eproj> --x64 --toolchain <OpenEasy根目录>
   easycl compile <工程.eproj> -o out\app.exe --x64 --static --toolchain <OpenEasy根目录>
   ```
   循环修复到 **错误 0 / 警告 0**，再运行产物验证真实行为。

> MCP 方式：`easycl mcp --toolchain <OpenEasy根目录>` 提供 `openeasy_doctor`、`openeasy_list_libraries`、`openeasy_search_sdk`、`openeasy_list_skills`、`openeasy_read_skill`、`openeasy_outline`、`openeasy_source`、`openeasy_search`、`openeasy_check`、`openeasy_compile`。

## 二、e26 工程结构与语法速查

### 1. 工程文件布局

| 文件 | 用途 |
| --- | --- |
| `<工程名>.eproj` | JSONC 工程清单：`standard: "e26"`、`name`、`target`、`entry`、`libraries` |
| `src/*.ez` | 普通程序集源码 |
| `src/*.cls.ez` | 类模块源码 |
| `src/*.win.ez` + `src/*.ui.ez` | 窗口程序集与界面描述（Win32 / AlGUI） |
| `src/globals.global.ez` / `types.type.ez` / `consts.const.ez` / `extern.extern.ez` | 全局变量 / 自定义数据类型 / 常量 / DLL 命令 |
| `assets/`、`forms/` | 资源文件、Win32 控件私有属性旁路 |

- `.eproj` 的 `libraries` 必须列出源码真实用到的支持库短名，例如 `["ert", "win32", "webview2"]`；漏写会导致类型/命令未定义。
- 同目录多工程可用 `sourceDir` / `formsDir` / `assetsDir` 隔离；`.easy/<name>.workspace.json` 为本地 IDE 状态，一般不提交 Git。
- 支持库元数据 `lib.meta.json` 是离线索引来源；只有当前工程启用的支持库才能出现在 IDE 菜单中。

### 2. 精确语法

```e
.版本 2

.程序集 窗口程序集_主界面
.程序集变量 计数, 整数型

.子程序 _主界面_创建完毕
计数 ＝ 0

.子程序 计算总价, 整数型, 公开
.参数 单价, 整数型
.参数 数量, 整数型, 可空
.局部变量 实际数量, 整数型

如果真 (是否为空 (数量))
    实际数量 ＝ 1
如果真结束
返回 (单价 × 实际数量)
```

- 文件首行 `.版本 2`；声明顺序必须为 `.程序集` → `.程序集变量` → `.子程序`；每个子程序内先 `.参数`，再 `.局部变量`，最后语句体（否则报 `E1005` / `E1008`）。
- 声明列用英文逗号 `,` 分隔，缺省列留空；参数支持 `参考`、`可空`、`数组`；局部变量支持 `静态` 和数组维数。
- 全角写法：`＝`、`＋`、`－`、`×`、`÷`、`≠`、`＜`、`＞`、`≤`、`≥`、`“文本”`、`真` / `假`；注释以 `'` 开头。
- 数组下标 **从 1 开始**；常量 `#常量名`；子程序指针 `&子程序名`；支持 `0x` / `0b` 字面量、`+=`、`-=`、`*=`、`/=`、`\=`、`%=`、`++`、`--`。
- 数据类型：`字节型`、`短整数型`、`整数型`、`长整数型`、`小数型`、`双精度小数型`、`逻辑型`、`日期时间型`、`文本型`、`字节集`、`子程序指针`；ERT 还内置 `JSON`、`错误信息`、`定时器`。

| 流程结构 | 起始 | 分支 / 循环控制 | 结束 |
| --- | --- | --- | --- |
| 单分支 | `如果真 (条件)` | — | `如果真结束` |
| 双分支 | `如果 (条件)` | `否则` | `如果结束` |
| 多分支 | `判断开始 (条件1)` | `判断 (条件2)` / `默认` | `判断结束` |
| 计次循环 | `计次循环首 (次数, 循环变量)` | `到循环尾 ()` / `跳出循环 ()` | `计次循环尾 ()` |
| 前测循环 | `判断循环首 (条件)` | `到循环尾 ()` / `跳出循环 ()` | `判断循环尾 ()` |
| 后测循环 | `循环判断首 ()` | `到循环尾 ()` / `跳出循环 ()` | `循环判断尾 (条件)` |
| 变量循环 | `变量循环首 (起始, 目标, 递增, 变量)` | `到循环尾 ()` / `跳出循环 ()` | `变量循环尾 ()` |

### 3. 命名空间、窗口限定与编码

- **同名消歧**：多个支持库/程序集有同名命令时必须写 `支持库短名::命令名`（如 `algui::载入` / `ert::载入`）或 `程序集名::子程序名`。
- **显式根窗口限定**：窗口程序集中必须写 `_启动窗口.宽度`、`主界面.销毁 ()` 等，禁止裸写 `宽度`、`销毁 ()`，防止 `W2001` / `D1011`。
- **纯 UTF-8 运行时**：普通业务、界面文本、文件与 JSON 无需 GBK 转码；只有调用非 UTF-8 外部 DLL，或直接操作旧窄字节布局的 `置入代码` 叶子子程序时，才挂 `.属性 @边界编码, GBK`。
- **异步/可错误红线**：窗口事件子程序和类生命周期钩子（`_初始化` / `_销毁`）禁止标 `@异步` / `@可错误`（`E2010` / `E2011`）；`@异步, 真` 子程序禁止 `参考` 参数（`E2012`）；`.并发` 内禁止提前返回、嵌套 `.并发`/`.尝试` 或跨行读写依赖。
- 声明式路由/RPC/MQ 注解（`@GET`、`@eRPC服务`、`@消费流` 等）必须放在普通 `.ez` 程序集，不能放进类模块 `*.cls.ez`。

### 4. 工程类型边界

- **`UniversalApp` 全平台程序**：依赖 `ert` + `algui`，只允许 AlGUI 窗口/页面，禁止混入 Win32 窗体；界面 JSON/CSS 规则见 OpenEasy 内置 `ai/skills/algui-ui-design`。
- **`WinForm` Windows 窗口程序**：依赖 `ert` + `win32`，只允许 Win32 窗体；规则见 OpenEasy 内置 `ai/skills/win32-classic-ui`。
- **`WinConsole` / `LinuxConsole` 控制台程序**：入口为 `_启动子程序`，使用 `标准输出行` / `标准错误行` / `标准输入`。
- 安卓/鸿蒙原生程序为实验性移动目标；统一使用 `.ui.ez` 界面语法，详见 OpenEasy 内置 `ai/skills/` 与源码文档。

## 三、EasyWebView2 支持库

### 1. 接入方式

在 `.eproj` 的 `libraries` 中启用 `ert`、`win32`（或 `algui`）与 `webview2`，必要时加 `ethread`：

```jsonc
{
  "standard": "e26",
  "name": "my_app",
  "target": "WinForm",
  "libraries": [
    { "stem": "ert", "minVersion": "1.0" },
    { "stem": "win32", "minVersion": "1.0" },
    { "stem": "webview2", "minVersion": "3.0" }
  ]
}
```

组件名为 `WebView2浏览器1` 时，事件子程序命名为 `_WebView2浏览器1_浏览器创建完毕`、`_WebView2浏览器1_浏览器导航完成`、`_WebView2浏览器1_JS调用` 等；参数按 `webview2_api.md` 的事件表声明。浏览器对象也可作为参数传给其他命令。

### 2. 对象模型

| 类 | 获取方式 | 用途 |
| --- | --- | --- |
| 浏览器 | `主浏览器` 或组件名 | 导航、配置、脚本、CDP、任务、环境模板、登录态、批量填表 |
| 浏览器配置 | `主浏览器.取配置 ()` | 缓存、Profile、UA、Zoom、静音、下载目录、新窗口模式 |
| 用户数据 | `主浏览器.取用户数据 ()` | Profile、下载目录、主题、权限、扩展、清理浏览数据 |
| Cookie管理器 | `主浏览器.取Cookie管理器 ()` | Cookie 读写、查找、全量 JSON |
| 自动化 | `主浏览器.取自动化 ()` | 页面脚本、注入、消息、截图、PDF、元素快捷操作 |
| 填表框架 | `主浏览器.取主填表框架 ()` | 元素读写、事件触发、定位器、批量填表 |
| 定位器 | `框架.创建定位器 (描述)` | CSS/XPath/文本/角色/Label/iframe/Shadow DOM 定位与等待 |
| 高级控制器 | `主浏览器.取高级控制器 ()` | 资源拦截、CDP、Hook、Worker、回放、签名计算、日志/性能 |
| 开发者DOM | `主浏览器.取开发者DOM ()` | CDP DOM 域节点查询/修改 |
| 环境模板 | 局部变量 `环境模板` | 环境打包、JSON/文件保存、应用到浏览器 |
| 应用界面 | `主浏览器.取应用界面 ()` | 窗口控制、无边框、主题、RPC 桥、开发模式、系统集成 |
| 键值表 / 列表 | 局部变量 `键值表` / `列表` | 构造/解析 JSON，避免手拼复杂 JSON |

### 3. 通用规则

1. **线程规则**：大部分命令必须在 Owner（UI）线程调用；后台线程用 `任务_提交`，由 Owner 线程执行，再用 `任务_等待` / `任务_取结果` 获取结果。
2. **异步等待**：`导航`、脚本、CDP 都是异步触发；等页面就绪用 `测试_等待事件` / `执行脚本_等待` 或 `浏览器导航完成` 事件，不要只依赖固定 `延时`。
3. **JSON 字符串**：EPL 中用 `#引号` 拼 JSON，或用 `键值表`/`列表` 构造；Windows 路径写进 JSON 必须用 `/` 或 `\\`。
4. **方法名唯一性**：填表框架批量方法是 `批量填表`；浏览器级批量任务是 `批量执行填表`，不要混用。
5. **事件队列**：普通事件异步派发；需要同步拦截的（导航/资源/权限/JS 调用）在事件内直接调用对象命令（如 `请求.取消`、`界面.回复JS`）。
6. **配置改动**：`应用配置` 修改缓存目录/启动参数/Profile/无痕模式等会重建控制器；修改前保存当前 URL 与状态。

### 4. 常用配方

**浏览器基础与配置**

```e
.局部变量 配置, 浏览器配置
主浏览器.导航 ("https://example.com")
主浏览器.置UserAgent ("MyApp/1.0")
配置 ＝ 主浏览器.取配置 ()
配置.置禁用缓存 (真)
配置.置下载目录 ("C:/temp/downloads")
主浏览器.应用配置 (配置)
```

页面结构/文本读取优先用 `执行脚本_等待` / `执行脚本_JSON`；注入脚本用 `注入脚本`，移除用 `移除注入`。

**定位器与声明式填表**

```e
.局部变量 框架, 填表框架
.局部变量 定位, 定位器

框架 ＝ 主浏览器.取主填表框架 ()
定位 ＝ 框架.创建定位器 ("#user")
定位.置超时 (3000)
定位.等待元素 (3000)
定位.填充 ("张三")
定位.点击 ()

字段JSON ＝ "[{\"selector\":\"#user\",\"type\":\"text\",\"value\":\"李四\"},{\"selector\":\"#agree\",\"type\":\"checkbox\",\"value\":\"true\"}]"
结果 ＝ 框架.批量填表 (字段JSON, 4000)
```

定位描述可用纯 CSS 或 JSON：`{"kind":"label","value":"用户名"}`、`{"kind":"role","role":"button","name":"保存"}`、`{"frames":[{"kind":"css","value":"#fr"}],"kind":"placeholder","value":"内层输入"}`、`{"kind":"css","value":".inner","shadow":true}`。字段 `type` 支持 `text/fill`、`select`、`checkbox/check/radio`、`click`、`file`、`trigger`、`wait/none`；定位支持 `selector`、`xpath`、`text`、`role`+`name`、`placeholder`、`label`、`testid`、`locator`、`frames`、`index`、`shadow/pierce`、`exact`。

**浏览器级批量任务**

```e
选项 ＝ "{\"url\":\"http://local.test/form.html\",\"waitSelector\":\"#user\",\"checkScript\":\"document.querySelector('#user').value==='{name}'\",\"retry\":1,\"waitMs\":120,\"resultPath\":\"C:/temp/batch_result.json\"}"
汇总 ＝ 主浏览器.批量执行填表 (行JSON或CSV路径, 字段JSON, 选项)
```

字段与脚本模板中的 `{列名}` 按当前行替换；`resultPath` 配合 `resume:true` 续跑；`snapshotDir` 保存失败截图；`manualOnFail:true` 失败时进入 `人工接管暂停`。

**环境模板与登录态**

```e
.局部变量 模板, 环境模板
模板.置UserAgent ("MyApp/1.0")
模板.置语言 ("zh-CN")
模板.置时区 ("Asia/Shanghai")
模板.置视口 (1280, 720, 1, 假)
模板.置附加请求头JSON ("{\"X-Test\":\"1\"}")
模板.保存到文件 ("C:/temp/env.json")
模板.应用到浏览器 (主浏览器)

状态 ＝ 主浏览器.导出登录态JSON ()
主浏览器.导入登录态JSON (状态, 假)
```

登录态包含 Cookie、localStorage、sessionStorage、IndexedDB（Blob 仅保留元信息）。弹窗事件可用 `新窗口请求.在指定浏览器打开` / `在指定标识浏览器打开`；子浏览器用 `继承来源浏览器环境 (主浏览器, 真, 真)` 继承标识/UA/代理/登录态。

**JS Hook / Worker / 签名调试**

```e
.局部变量 高级, 高级控制器
高级 ＝ 主浏览器.取高级控制器 ()

' 目标必须显式给出；空列表不会 Hook
高级.启用Hook框架 ("fetch,json,date,random,subtle,ws,xhr", 假)
高级.置Hook替换函数 ("date.now", "return 1700000000001;")
记录 ＝ 高级.取Hook记录JSON ()

' 可复现调试：固定时间 + 随机种子
高级.启用Hook框架 ("fetch,json", 真, "1700000000000", 42)

' 签名计算、导出与复用
签名 ＝ 高级.计算签名 ("function(a,b){return 'S-'+a+'-'+b;}", "[1,2]")
高级.导出签名计算器 ("calcSign", "function(a,b){return 'S-'+a+'-'+b;}", "[1,2]", "C:/temp/sign.json")
结果 ＝ 高级.运行签名文件 ("C:/temp/sign.json", "[3,4]")

' Worker：先启用再创建 Worker
高级.启用Worker调试 (真)
状态 ＝ 高级.取Worker状态JSON ()
高级.Worker执行JS (会话ID, "1+1")
高级.搜索Worker脚本 (会话ID, "sign")
高级.关闭Worker调试 ()
```

- `Date.now` / `Math.random` 的 Hook 记录会采样；替换函数优先于复现值之外的默认行为。
- `JSON.stringify` Hook 有防递归保护；目标为空时不会捕获。
- 页面脚本搜索/调试：`高级_调试启用` → `搜索页面脚本`、`取页面脚本源码`、`设置条件断点 (地址, 行号, 条件, 日志消息)`、`取暂停调用栈JSON`、`取暂停帧局部变量JSON`、`设置黑盒脚本`。
- 回放/对比：`回放请求 (请求JSON)`、`回放对比 (A, B)`。

**AppUI 与 Vue 界面**

```e
.局部变量 界面, 应用界面
界面 ＝ 主浏览器.取应用界面 ()
界面.置无边框 (真)
界面.置暗色标题栏 (真)
界面.置背景色 ("#0f172a")
界面.置主题 (2)
界面.置允许域名 ("ui.local,localhost,127.0.0.1")
界面.置外部打开 (真)
界面.注册JS方法 ("app.info")
界面.加载应用 (根目录 ＋ "\web\vue_ui", "ui.local", "index.html")
界面.置窗口标识 ("main")
界面.置窗口状态文件 (根目录 ＋ "\window_state.json")
界面.置RPC默认超时 (15000)
界面.开启开发模式 (真, 800)
界面.居中 ()
```

`加载应用` 把本地目录映射为虚拟域名、导航入口并安装 `window.epl` 桥。前端调用 `window.epl.invoke("app.info", params)` 触发组件事件 `JS调用(浏览器, 请求ID, 方法名, 参数JSON)`，在事件中处理并 `界面.回复JS (请求ID, 真, 结果JSON, "")`；未注册方法自动拒绝。还支持 `request(method, params, {timeoutMs, onProgress})`、`cancel`、`推送RPC进度`、`分段回复JS`、`setMaxButtonRect`、`beginResize`/`setEdgeResize`。

AppUI 其他能力：托盘图标/菜单/提示、全局热键、文件/保存/目录对话框、系统通知、剪贴板、单实例检测与命令唤醒、命令行参数、多窗口标识/属主/模态/窗口消息、窗口状态保存、`生成JSSDK` / `生成TS声明`、开发模式自动刷新与 `界面脚本错误` 事件。

**任务队列与失败快照**

```e
任务ID ＝ 主浏览器.任务_提交 ("exec", "document.title", "", "", "")
测试_等待事件 (20)
状态 ＝ 主浏览器.任务_取状态 (任务ID)
结果 ＝ 主浏览器.任务_取结果 (任务ID)
主浏览器.任务_释放 (任务ID)

主浏览器.任务_置失败快照目录 (根目录 ＋ "\task_snap")
主浏览器.任务_置失败快照配置 (真, 真, 真, 524288)
轨迹 ＝ 主浏览器.任务_导出轨迹 ()
```

任务操作名：`ping` / `navigate` / `exec` / `getURL` / `getTitle` / `getHTML` / `click` / `input` / `getText` / `getAttr` / `exists` / `wait` / `cdp` / `cookieGet` / `screenshot` / `pdf`。后台线程只应调用任务接口和只读查询类命令。

### 5. 关键事件

- 生命周期：`浏览器创建完毕`、`浏览器即将导航`、`浏览器导航完成`、`浏览器内容加载完成`、`浏览器即将关闭`
- 网络：`浏览器即将加载资源`、`浏览器响应资源`、`浏览器获取资源过滤器`、`网络请求发起`、`网络重定向`、`网络加载完成`、`网络加载失败`、`WebSocket创建/帧发送/帧接收/关闭`
- 调试：`CDP事件`、`CDP结果`、`控制台消息`、`脚本异常`、`调试暂停`、`JS钩子命中`、`JS调用`、`JS调用取消`、`界面脚本错误`
- 交互/对象：`下载即将开始`、`下载状态改变`、`脚本对话框打开`、`权限请求`、`认证请求`、`证书错误`、`菜单请求`、`文件选择请求`、`另存为界面显示`、`人工接管请求`、`窗口消息`、`托盘事件`、`热键按下`、`单实例命令`

完整签名见 [webview2_api.md](webview2_api.md) 的“事件”章节。

## 四、资源索引

**EasyWebView2 支持库**

- [webview2_api.md](webview2_api.md)：完整 API（844 命令 / 28 类型 / 79 事件 / 113 常量），按类名/命令名搜索
- [EasyWebView2 RECIPES](https://github.com/winxp001/EasyWebView2/blob/main/skills/easywebview2/references/RECIPES.md)：完整可复用配方
- [EasyWebView2 TROUBLESHOOTING](https://github.com/winxp001/EasyWebView2/blob/main/skills/easywebview2/references/TROUBLESHOOTING.md)：编译、链接、方法找不到、无响应、填表/窗口/Hook 排障

**OpenEasy / 易镜通用开发**

- 通用 e26 语法、AlGUI/Win32 界面、ERT、属性、并发与编译排障请直接使用 OpenEasy 内置 `ai/skills/` 中的同名技能；本支持库 API、对象模型与配方见上。

## 五、交付要求

- 修改 e26 代码后运行 `easycl check <工程.eproj>` 确认 **错误 0 / 警告 0**，再编译运行验证真实行为；不要只报告代码写完。
- 修改命令/类型/事件/常量时只改本目录 `schema.js`，执行 `node schema.js` 重新生成元数据并通过 CMake 构建 x86/x64；旧 `.fne` 与旧 `lib.meta.json` 不匹配会导致“方法不存在”或调用错位。
- 不要手改 `webview2_meta.inc`、`webview2_cmd_table.inc`、`webview2_cmd_wrappers.inc`、`webview2_types_table.inc`、`webview2_version.inc`。
- OpenEasy thirdrt 构建会静态链接 WebView2Loader 与静态 CRT；独立版 EasyWebView2 仍支持无 CRT 构建，新增代码应保持兼容（避免超 4KB 栈帧、x86 64 位辅助函数和浮点 JSON 直接格式化）。
- 版权与联系：作者 winxp001（QQ：182325228）· 独立版仓库 https://github.com/winxp001/EasyWebView2（MIT）· 本目录随 OpenEasy `thirdrt/` 按 MPL-2.0 分发
