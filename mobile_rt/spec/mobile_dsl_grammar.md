# OpenEasy Mobile 统一 Easy 语言移动工程与声明式界面语法规范

> **标准版本**：v2.1（支持多页面导航栈、多文件 `sourceDir` 自动发现、表单输入与动态列表渲染、完整循环控制流、`MiniERT` 动态 EDK `.so` 宿主与 `(实验性)` 工程模板声明）  
> **稳定性标识**：**安卓原生程序 (实验性)** · **鸿蒙原生程序 (实验性)** · **移动跨端原生程序（安卓 / 鸿蒙）(实验性)** — *运行时与编译器持续完善中，扩展生态库支持社区通过 `openeasy-bindgen` 或 EDK 原生接入*  
> **配套清单**：[`project_templates.json`](project_templates.json) · [`mobile_core.json`](mobile_core.json) · [`mobile_stdlib.json`](mobile_stdlib.json) · [`ebind_schema.json`](ebind_schema.json) · [Easy 语言语法结构标准](../../docs/Easy语言语法结构标准.md) · [移动原生运行时设计](../../docs/移动原生运行时设计.md)  
> **范例工程**：[移动运行时综合测试 `移动运行时综合测试.eproj`](../examples/移动运行时综合测试/移动运行时综合测试.eproj) · [综合工程 `易镜体态实验室.eproj`](../examples/易镜体态实验室/易镜体态实验室.eproj) · [外部库直调 `外部库直调演示.eproj`](../examples/外部库直调演示/外部库直调演示.eproj) · [体态打卡示例 `体态打卡助手.eproj`](../examples/体态打卡助手/体态打卡助手.eproj)

OpenEasy Mobile 原生遵循 **Easy 语言纯 UTF-8 文本工程标准**，将 **Windows Win32、全平台 AlGUI 与移动端（Android Jetpack Compose + HarmonyOS NEXT ArkUI）** 彻底统一在 **同一套 `*.eproj` + `*.win.ez` + `*.ui.ez` 工程与界面语言** 之下——**零 XML、零第三套割裂 UI 语法、零遗留 Win32 `.e` 二进制负担**。

一份中文工程经 `openeasy-mobilec` 编译后，可同时发射：

- **Android 原生代码**：零反射、强类型的 Kotlin + Jetpack Compose 代码（对接 `com.openeasy.mobile.core`、`com.openeasy.mobile.ui`、`com.openeasy.mobile.stdlib` 与 Rust `libopeneasy_miniert.so` JNI）
- **HarmonyOS NEXT 原生代码**：严格模式 ArkTS（0 `any`、0 `unknown`、0 `var`、0 硬编码主题色）+ ArkUI 声明式页面代码（对接 `@openeasy/mobile-rt`、`@openeasy/mobile-rt/stdlib` 与 Rust `libopeneasy_miniert.so` N-API）

---

## 1. 统一 Easy 移动工程格式（`*.eproj` + `*.win.ez` + `*.ui.ez`）

### 1.1 为什么移动端采用纯文本 `*.eproj` / `*.ez` 而非历史 Win32 `.e` 二进制格式

传统的 `.e` 文件是上世纪面向 Win32 桌面端设计的专有二进制流格式，存在 GBK 编码耦合、依赖支持库列表固定下标、无法做 Git 文本 Diff、难以与现代 AI/CI 工具链协作等历史包袱。因此 **OpenEasy 移动端明确不采用旧式 Win32 `.e` 二进制格式**，而是原生遵循 **Easy 语言纯 UTF-8 文本工程标准**：

- **全程 UTF-8 纯文本**：工程清单（`*.eproj`）、页面逻辑（`*.win.ez` / `*.ez`）与声明式界面（`*.ui.ez`）均为可读 UTF-8 文本（解析器自动剥离可选 BOM，兼容 LF / CRLF），便于 Git Diff、Code Review、多人协作与命令行 CI/CD。
- **单一 `*.ui.ez` 全平台界面语言**：Win32（`@后端: win32`）、AlGUI（`@后端: algui`）与移动端（`@后端: mobile`）共享同一套大括号块状声明式语法，仅通过 `@后端` 头指令切换目标组件集与渲染后端，彻底避免维护三套互不兼容的界面 DSL。
- **向后兼容单文件形式**：对于轻量示例或教学片段，`openeasy-mobilec` 仍兼容内联 `@页面 ... @结束页面` 的单文件格式（`.ez` 或历史 `.e.txt`）；所有正式移动工程统一以 **`*.eproj` + `*.win.ez` + `*.ui.ez`** 为标准规范。

### 1.2 三后端统一 `*.ui.ez` 横向对照（零第三套 UI 语法）

Win32、AlGUI 与 Mobile 使用完全一致的 `@后端` / `@程序集` / `@使用` 头指令与 `<组件类型> <组件名> { 属性: 值 ... }` 嵌套大括号结构：

| 维度 | Win32 桌面窗体 | AlGUI 全平台桌面/轻量移动 | Mobile 原生移动（Android + HarmonyOS） |
| --- | --- | --- | --- |
| 后端声明 | `@后端: win32` | `@后端: algui` | `@后端: mobile` |
| 根节点关键字 | `窗口 _启动窗口 { ... }` | `窗口 主界面 { ... }` | `页面 主页面 { ... }` |
| 配对逻辑文件 | `src/_启动窗口.win.ez` | `src/主界面.win.ez` | `src/主页面.win.ez` |
| 组件声明语法 | `<组件类型> <组件名> { 键: 值 }` | `<组件类型> <组件名> { 键: 值 }` | `<组件类型> <组件名> { 键: 值 }` |
| 渲染管线 | 原生 Win32 HWND | AlGUI (Direct2D / Skia) | 原生 Jetpack Compose / ArkUI |

```text
// ① Win32 桌面端（src/_启动窗口.ui.ez）
@后端: win32
@程序集: 窗口程序集__启动窗口
@使用: iext

窗口 _启动窗口 {
    标题: "体态分析工作站"
    宽: 960
    高: 640

    按钮 按钮_开始 {
        标题: "开始评估"
        左: 24
        顶: 24
        宽: 120
        高: 36
    }
}

// ② AlGUI 全平台（src/主界面.ui.ez）
@后端: algui
@程序集: 窗口程序集_主界面

窗口 主界面 {
    标题: "体态分析工作站"
    布局: "column"

    标签 标签_标题 {
        文本: "体态评估"
    }
    按钮 按钮_开始 {
        标题: "开始评估"
    }
}

// ③ Mobile 原生双端（src/主页面.ui.ez）—— 完全一致的 Easy 大括号语法！
@后端: mobile
@程序集: 窗口程序集_主页面
@使用: 移动核心, 移动界面, 移动标准库, MiniERT

页面 主页面 {
    弹性下拉刷新 刷新容器 {
        正在刷新: 正在刷新
        刷新回调: 触发下拉刷新
        下拉提示: "下拉唤醒弹性脊椎刷新"

        滚动区域 内容区 {
            内边距: 16
            间距: 14

            呼吸光晕评分 主评分 {
                总分: 综合总分
                标签: "POSTURE LAB INDEX"
                等级: 体态评级
            }
            进度条 训练条 {
                进度: 训练进度
                标签: "今日纠偏完成度"
                右侧文字: 到文本 (已完成组数) + " / " + 到文本 (目标组数) + " 组"
            }
            主操作按钮 开始按钮 {
                文字: "开始今日体态纠偏训练"
                点击: 前往训练页
            }
        }
    }

    底部悬浮玻璃导航栏 底部栏 {
        当前索引: 当前页签
        切换回调: 切换页签
        项目: "总览|评估|训练|记录"
    }

    确认弹窗 重置弹窗 {
        显示: 显示重置弹窗
        标题: "重置今日训练进度"
        正文: "确认将今日已完成的纠偏训练组数归零吗？"
        确认回调: 确认重置训练
        取消回调: 取消重置
    }

    顶部轻提示 状态提示 {
        显示: 显示轻提示
        内容: 轻提示内容
        类型: 轻提示类型
        关闭回调: 关闭轻提示
    }
}
```

### 1.3 标准移动工程目录结构与 `*.eproj` 清单 Schema

```text
易镜体态实验室/
├── 易镜体态实验室.eproj        # 移动工程清单（JSONC，standard: "easy"，静默兼容历史 "e26"，target: "MobileApp"）
├── bindings/                   # 可选：openeasy-bindgen 生成的 .ebind.json 与薄封装
├── src/
│   ├── 主页面.ui.ez            # 规范声明式移动界面（@后端: mobile）
│   ├── 主页面.win.ez           # 与同名 .ui.ez 自动配对的页面状态与子程序逻辑
│   └── *.ez                    # 其他业务程序集 / 单文件入口（兼容 .e.txt）
└── out_harmony/                # HarmonyOS NEXT 发射目录（GeneratedMobileApp.ets）
```

**`*.eproj` 清单完整示例（JSONC）：**

```jsonc
{
  "standard": "easy",                 // 统一工程规范标识（读取时静默兼容旧 "e26"；可选 "edition": "e26" | "e27"）
  "name": "易镜体态实验室",
  "version": "1.0.0.0",
  "target": "MobileApp",
  "packageName": "com.openeasy.mobile.posturelab",
  "sourceDir": "src",
  "entry": {
    "page": "主页面",                 // 规范配对入口：自动加载 src/主页面.win.ez + src/主页面.ui.ez
    "source": "src/主页面.win.ez",    // 或显式指定入口源文件（兼容 src/主程序.ez / 主程序.e.txt）
    "ui": "src/主页面.ui.ez"          // 可选：显式指定配对的 .ui.ez 界面文件
  },
  "libraries": [
    { "stem": "mobile_core", "minVersion": "1.0" },
    { "stem": "mobile_ui", "minVersion": "1.0" },
    { "stem": "mobile_stdlib", "minVersion": "1.0" },
    { "stem": "miniert", "minVersion": "0.1" }
  ],
  "externalBindings": [               // 可选：集中声明第三方 .aar / .har 零反射绑定清单
    {
      "alias": "传感器扩展",
      "manifest": "bindings/sensor_kit.ebind.json",
      "platform": "android"
    },
    {
      "alias": "鸿蒙扩展",
      "manifest": "bindings/ohos_kit.ebind.json",
      "platform": "harmony"
    }
  ]
}
```

> **配对规则与多文件 `sourceDir` 自动发现**：
> - **同名配对**：当 `openeasy-mobilec` 接收 `*.eproj` 作为输入时，若存在同名词干的 `<页面名>.win.ez` 与 `<页面名>.ui.ez`（或由 `entry.source` / `entry.ui` 指定），编译器自动将 `.ui.ez` 界面树与 `.win.ez` 中的 `@状态`、`.子程序` 融合为同一份强类型 `Program` AST。
> - **多文件 `sourceDir` 自动发现**：除主入口外，`openeasy-mobilec` 自动扫描 `sourceDir`（默认 `src/`）下的其他伴随逻辑文件（`*.win.ez`、`*.ez`）与多页面声明文件（`*.ui.ez`），按确定性字典序合并所有 `@状态`、`.子程序` 与 `页面 <页面名>` 节点（入口页始终作为根起始页），支持模块化拆分业务与多页面协同工程，可通过 `openeasy-mobilec inspect <App.eproj>` 预览解析后的工程清单与发现文件列表。
> - **工程目标与 `(实验性)` 模板标识**：移动端在易镜 IDE 模板库（[`project_templates.json`](project_templates.json)）中声明为 **`安卓原生程序 (实验性)`**（`target: "AndroidApp"`）、**`鸿蒙原生程序 (实验性)`**（`target: "HarmonyApp"`）与 **`移动跨端原生程序（安卓 / 鸿蒙）(实验性)`**（`target: "MobileApp"`），均标注 `"experimental": true`（运行时与编译器持续完善中，扩展生态库支持社区通过 `openeasy-bindgen` 或 EDK 原生接入）。

---

## 2. 词法约定、文件头指令与外部库直调

### 2.1 词法与书写约定

- **文件编码**：UTF-8（可选 UTF-8 BOM 自动剥离），兼容 LF 与 CRLF 行尾。
- **注释**：支持经典易语言单引号行注释 `' 注释内容` 以及现代 `// 注释内容`。
- **全角/半角标点等价**：词法分析器将以下标点等价识别：
  - 赋值与相等：`＝` ↔ `=` / `==`，不等：`≠` ↔ `<>` ↔ `!=`，比较：`≤` ↔ `<=`、`≥` ↔ `>=`
  - 分隔符：`，` ↔ `,`，`：` ↔ `:`
  - 括号与字符串引号：`（` `）` ↔ `(` `)`，`“` `”` ↔ `"`
- **字面量**：
  - 逻辑字面量：`真`（`true`）、`假`（`false`）
  - 数值字面量：十进制整数（如 `88`、`1_000_000`）、十六进制（如 `0xFF`、`0xFF_00`）、二进制（如 `0b1010_0101`）、浮点小数（如 `47.5`、`3.14_15`）与科学计数法（如 `1e-5`、`2.5E+3`）
  - 文本字面量：`“文本”` 或 `"文本"`（支持 `\n`、`\t`、`\"`、`\\` 转义）
- **标识符**：原生支持中文 Unicode 标识符与 ASCII 标识符（如 `综合总分`、`头前引`、`MiniErtNative`、`E权限`、`E图片工具`、`E蓝牙`），生成代码直接保留中文语义符号，便于跨端调试与源码对照。

### 2.2 文件头指令（Header Directives）

每个 `*.win.ez` / `*.ez`（或 `.e.txt`）移动源文件以文件头指令起始；通过 `*.eproj` 编译时，`.移动程序` 的应用名与包名亦可由工程清单提供：

| 指令 | 语法形式 | 必填 | 语义说明 |
| --- | --- | :---: | --- |
| `.版本` | `.版本 2` | 是 | 声明 Easy v2 文本源码格式 |
| `.程序集` / `.类` | `.程序集 窗口程序集_<页面名>` | 规范 `.win.ez` 推荐 | 声明与同名 `<页面名>.ui.ez` 绑定的程序集或类模块（与桌面端写法一致） |
| `.全局变量` / `.程序集变量` | `.全局变量 <名>, <类型> [, 公开] [, "维度"] [, 备注]` | 否 | 标准 5 列模块/全局变量声明，可附加 `.属性 状态` 或 `@状态` 转为响应式状态 |
| `.常量` | `.常量 <名>, <值> [, 公开] [, 备注]` | 否 | 标准只读常量声明 |
| `.数据类型` / `.成员` | `.数据类型 <名> [, 公开]` + `.成员 <名>, <类型>` | 否 | 自定义结构体声明，支持通用 `.属性`（如 `对齐长度`、`JSON名`、`必填`、`忽略JSON`） |
| `.属性` / `@属性` | `.属性 名称 [, 值]` 或前缀 `@名称 [(值)]` | 否 | 通用声明属性（统一支持 `状态`、`启用条件`、`异步`、`可错误`、`易包`、`对齐长度` 等） |
| `.移动程序` | `.移动程序 <应用名>, <包名>` | 单文件必填（`.eproj` 可继承） | 声明移动应用名称及目标包名（同时用于生成 Kotlin `package` 与 ArkUI 组件标识） |
| `.引用支持库` | `.引用支持库 <支持库名>` | 否（可重复） | 声明引入的标准移动库（如 `移动核心`、`移动界面`、`移动标准库`、`MiniERT`） |
| `.引用外部库` | `.引用外部库 <别名>, “<manifest.ebind.json>”` | 否（可重复） | 声明并加载由 `openeasy-bindgen` 从第三方 Android `.aar` 或 HarmonyOS `.har` 生成的 `.ebind.json` 零反射绑定清单 |

**示例：**

```e
.版本 2
.移动程序 易镜体态实验室, com.openeasy.mobile.posturelab
.引用支持库 移动核心
.引用支持库 移动界面
.引用支持库 移动标准库
.引用支持库 MiniERT
.引用外部库 外部加密库, “bindings/crypto_kit.ebind.json”
```

### 2.3 外部原生库（`.aar` / `.har`）零反射直调与 `eproj.externalBindings`

开发者既可以在源码头部使用 **`.引用外部库 <别名>, “<manifest.ebind.json>”`** 声明外部绑定，也可以在工程清单 `*.eproj` 的 **`externalBindings`** 数组中集中管理（两处路径均支持相对工程根目录解析，遵循 [`ebind_schema.json`](ebind_schema.json)）：

1. **调用语法**：
   - 显式类名限定：`<别名>.<原生类名>.<方法名> (实参...)`
   - 无歧义简写：当某方法在该绑定清单中唯一存在时，可直接写作 `<别名>.<方法名> (实参...)`；构造方法兼容中文别名 `创建` / `create`。
2. **编译期严格校验**：
   - `openeasy-mobilec check` 解析 `.ebind.json` 的 `platform`、`classes`、`methods`、`params` 与 `returnType`，静态检查类是否存在、方法是否存在、参数个数（含可选/可变参数与实例接收者）是否合法，以及平台归属是否与当前目标一致。
   - 若某 `.ebind.json` 仅适用于 `"platform": "android"`（`.aar`）或 `"platform": "harmony"`（`.har`），调用点必须置于对应平台的条件编译块内，否则在编译期立即报错。
3. **零反射直接代码发射（Zero-Reflection Codegen）**：
   - **Android (Kotlin)**：自动发射 `import <bindingPackage>.<BindingClass>`（默认 `com.openeasy.binding.<snake_id>.<PascalName>ThinBinding`），调用处直接发射 `<BindingClass>.<ClassObject>.<fn>(...)`，零 `Class.forName`、零 `Method.invoke`。
   - **HarmonyOS (ArkTS)**：自动发射 `import { <Class>Binding } from '<moduleSpecifier>'`（默认 `./<PascalName>ThinBinding`），调用处直接发射 `<Class>Binding.<fn>(...)`，严格保持 0 `any` / 0 `unknown`。

```e
.引用外部库 安卓图表库, “bindings/chart_android.ebind.json”
.引用外部库 鸿蒙图表库, “bindings/chart_harmony.ebind.json”

.子程序 渲染外部图表摘要
.条件判断开始 (安卓)
    摘要 ＝ 安卓图表库.ChartHelper.formatScore (综合总分)
.条件判断 (鸿蒙)
    摘要 ＝ 鸿蒙图表库.ChartHelper.formatScore (综合总分)
.条件判断结束
```

---

## 3. 跨端条件编译（Conditional Compilation）

`openeasy-mobilec` 的预处理器（`preprocess`）在词法与语义分析之前按目标平台执行条件编译裁剪，同时支持 **Easy 标准 `.条件判断开始` 条件块** 与 **历史兼容 `#如果` 指令**。所有指令行与非活跃分支行都会被替换为空行，从而**在后续解析、检查与诊断中严格保持原始 1-based 行号不变**，并彻底消除异构平台死代码。

### 3.1 两种等价书写形式

```e
' 形式一（推荐，与桌面/全平台 Easy 工程完全一致）：
.条件判断开始 (安卓)
    平台标识 ＝ “Android 原生 Compose · JNI”
    权限原文 ＝ E权限.取安卓权限名 (“相机”)
.条件判断 (鸿蒙)
    平台标识 ＝ “HarmonyOS NEXT ArkUI · NAPI”
    权限原文 ＝ E权限.取鸿蒙权限名 (“相机”)
.条件默认
    平台标识 ＝ “其他平台”
.条件判断结束

' 形式二（简洁预编译指令，完全兼容）：
#如果 平台 ＝ 安卓
    平台标识 ＝ “Android 原生 Compose · JNI”
#否则如果 平台 ＝ 鸿蒙
    平台标识 ＝ “HarmonyOS NEXT ArkUI · NAPI”
#否则
    平台标识 ＝ “其他平台”
#结束如果
```

### 3.2 谓词与平台能力检查

- **支持的语法**：
  - 统一条件块：`.条件判断开始 (<条件>)`、`.条件判断 (<条件>)`、`.条件默认`、`.条件判断结束`（完整支持 `且`/`或`/`非`/`!`、`=真`/`=假`、括号分组、`安卓`/`Android`、`鸿蒙`/`Harmony`/`HarmonyOS`、桌面宏及 `平台 ＝ 安卓` 等形式）。
  - `#` 指令：`#如果`、`#否则如果`、`#否则`、`#结束如果`（兼容别名 `#如果结束`），支持任意层级嵌套；左值支持 `平台`/`platform`/`target`，运算符支持 `＝`/`=`/`==`/`≠`/`!=`。
- **作用域**：可出现在顶层声明（`.引用支持库`、`.引用外部库`、`@状态`）、`.子程序` 体内任意语句处，以及 `*.ui.ez` / `@页面` 声明式界面树内部。
- **跨端平台能力检查**：执行 `openeasy-mobilec check` 时，编译器加载 [`mobile_core.json`](mobile_core.json)、[`mobile_stdlib.json`](mobile_stdlib.json) 与已引入的 `.ebind.json` 清单，校验每条命令的 `platforms` 标签；若未包裹在对应平台条件编译块内调用单端独占命令（如 Android 独占的 `取MD5`、`E权限.取安卓权限名`、`E图片工具.压缩JPEG`/`缩放位图`/`读取文件信息`，或 HarmonyOS 独占的 `取SHA256字节集`、`E权限.取鸿蒙权限名`），立即报告带原始行号的平台兼容性错误。

---

## 4. 响应式状态（`@状态`）与基础类型映射

### 4.1 状态声明语法

使用 `@状态` 声明页面级响应式状态变量；在 `.子程序` 中对状态赋值后，Android Compose 与 HarmonyOS ArkUI 自动触发最小粒度局部重绘。

```e
@状态 深色模式, 逻辑型, 假
@状态 当前页签, 整数型, 0
@状态 正在刷新, 逻辑型, 假
@状态 综合总分, 整数型, 86
@状态 训练进度, 小数型, 0.25
@状态 显示重置弹窗, 逻辑型, 假
@状态 显示轻提示, 逻辑型, 假
@状态 轻提示内容, 文本型, “”
```

> 语法格式：`@状态 <状态名>, <类型> [, <初始值表达式>]`；省略初始值时自动赋予类型默认零值。

### 4.2 基础类型双端映射表

| OpenEasy 类型 | 默认零值 | Android Kotlin 类型 | Android Compose 状态容器 | HarmonyOS ArkTS 类型 | HarmonyOS ArkUI 声明 | 说明 |
| --- | --- | --- | --- | --- | --- | --- |
| `整数型` | `0` | `Int` | `mutableIntStateOf(...)` / `mutableStateOf(...)` | `number` | `@State <名>: number = ...` | 32 位有符号整数，适用于索引、计数、评分 |
| `长整数型` | `0L` | `Long` | `mutableLongStateOf(...)` / `mutableStateOf(...)` | `number` | `@State <名>: number = ...` | 64 位整数（ArkTS 侧使用安全整数，适配 Epoch 毫秒时间戳） |
| `小数型` | `0.0f` | `Float` | `mutableFloatStateOf(...)` / `mutableStateOf(...)` | `number` | `@State <名>: number = ...` | 单精度浮点，适配 `临床三色条`、`进度条` 等 UI 数值属性 |
| `双精度小数型` | `0.0` | `Double` | `mutableDoubleStateOf(...)` / `mutableStateOf(...)` | `number` | `@State <名>: number = ...` | 双精度浮点，适配 `EMath` 与 `MiniERT` 原生算法 |
| `文本型` | `“”` | `String` | `mutableStateOf(...)` | `string` | `@State <名>: string = ...` | UTF-8 不可变字符串 |
| `逻辑型` | `假` | `Boolean` | `mutableStateOf(...)` | `boolean` | `@State <名>: boolean = ...` | 布尔状态（`真` → `true`，`假` → `false`） |
| **`文本列表`** | `[]` | `List<String>` / `SnapshotStateList<String>` | `mutableStateListOf(...)` / `mutableStateOf(listOf(...))` | `string[]` | `@State <名>: string[] = [...]` | 响应式有序字符串列表（同期支持 `整数列表`），直接驱动声明式 `循环渲染` 与动态增删改查 |

> **发射约定**：
> - **Android**：在生成的根 `@Composable` 与状态持有器中以 `mutable*StateOf(...)` 声明；当存在名为 `深色模式` 的 `逻辑型` 状态时，自动绑定至顶层 `E易镜主题(深色模式 = 深色模式)`。
> - **HarmonyOS**：在 `@Entry @Component export struct GeneratedMobileApp` 中以 `@State <名>: <类型> = <初值>` 声明，编译器自动为类方法与 `build(): void` 中的状态读写补全 `this.` 限定，并通过 `E浅瓷白主题` / `E暖炭黑主题` 动态提供 `E主题色板`。

---

## 5. 子程序、控制流与标准移动支持库自动导入

业务逻辑、事件回调、核心库计算、标准移动支持库调用与原生核调用均封装在 `.子程序` 中。名为 `初始化` 的无参子程序会自动绑定到页面首次挂载生命周期（Android `LaunchedEffect(Unit)` / HarmonyOS `aboutToAppear(): void`）。

### 5.1 子程序、参数与局部变量声明

| 指令 | 语法形式 | 说明 |
| --- | --- | --- |
| `.子程序` | `.子程序 <名称> [, <返回类型>]` | 省略返回类型表示无返回值（Kotlin `Unit` / ArkTS `void`） |
| `.参数` | `.参数 <参数名>, <类型>` | 声明形参，紧随 `.子程序` 之后 |
| `.局部变量` | `.局部变量 <变量名>, <类型> [, <初始值>]` | 声明子程序作用域局部变量（Kotlin `var` / ArkTS `let`） |

### 5.2 控制流语句与内置转换

| 结构 | 语法 | Android Kotlin 发射 | HarmonyOS ArkTS 发射 |
| --- | --- | --- | --- |
| 单分支判断 | `如果真 (<条件>)` ... `如果真结束` | `if (<cond>) { ... }` | `if (<cond>) { ... }` |
| 多分支判断 | `如果 (<条件>)` ... `[否则如果 (<条件>) ...]` ... `[否则 ...]` `如果结束` | `if (<c1>) { ... } else if (<c2>) { ... } else { ... }` | `if (<c1>) { ... } else if (<c2>) { ... } else { ... }` |
| 计次循环 | `计次循环首 (<次数>, [<计数变量>])` ... `计次循环尾 ()` | `for (<i?> in 1..<n>) { ... }`（1-based） | `for (let <i>: number = 1; <i> <= <n>; <i>++) { ... }` |
| **条件循环** | `判断循环首 (<条件>)` ... `判断循环尾 ()` | `while (<cond>) { ... }` | `while (<cond>) { ... }` |
| **跳出循环** | `跳出循环 ()` | `break` | `break` |
| **继续下轮** | `到循环尾 ()` | `continue` | `continue` |
| 返回语句 | `返回 ([<表达式>])` | `return [<expr>]` | `return [<expr>]` |
| 赋值语句 | `<目标> ＝ <表达式>` | `<target> = <expr>` | `<target> = <expr>` |

**内置类型转换与逻辑取反**：`到文本(值)`、`到整数(值)`、`到小数(值)`、`到双精度(值)`、`取反(条件)`。运算符支持算术 `+ - * / %`、比较 `＝`/`=`/`<>`/`!=`/`≠`/`<`/`<=`/`≤`/`>`/`>=`/`≥`、逻辑 `且`（`&&`）与 `或`（`||`）。

### 5.3 多页面导航栈内置指令

当工程在主文件或 `sourceDir` 下的多个 `*.ui.ez` 文件中声明了多张 `页面 <页面名> { ... }` 时，`openeasy-mobilec` 自动为双端生成响应式页面导航栈（Android 侧绑定 `mutableStateListOf<String>` 与系统返回键 `BackHandler`，HarmonyOS 侧绑定 `@State` 路由栈），提供 5 个内置跨端导航指令：

| 内置指令 | 语法签名 | 语义说明 | Android 发射 | HarmonyOS 发射 |
| --- | --- | --- | --- | --- |
| **`进入页面`** | `进入页面 (<页面名: 文本型>)` | 将目标页面压入导航栈顶并立即切换视图（编译期校验目标页面存在） | `state.进入页面(<页面名>)` | `this.进入页面(<页面名>)` |
| **`返回上页`** | `返回上页 () -> 逻辑型` | 弹出当前栈顶页面返回上一页并返回是否成功；若当前已在根页面（层数 = 1）则安全返回 `假` | `state.返回上页()` | `this.返回上页()` |
| **`返回首页`** | `返回首页 ()` | 一次性清空中间路由，直接回到初始根页面（导航栈层数重置为 1） | `state.返回首页()` | `this.返回首页()` |
| **`取当前页面`** | `取当前页面 () -> 文本型` | 返回当前处于导航栈顶的活跃页面名称 | `state.取当前页面()` | `this.取当前页面()` |
| **`取页面层数`** | `取页面层数 () -> 整数型` | 返回当前页面导航栈深度（根页面为 `1`） | `state.取页面层数()` | `this.取页面层数()` |

### 5.4 核心运行库、OS 原生移动标准库自动导入与原生 EDK 复用边界

OpenEasy Mobile 遵循 **原生能力分层与跨平台复用边界**：

- **移动端 `:stdlib` ↔ `@openeasy/mobile-rt/stdlib`（4 个 OS 原生模块）**：仅封装强绑定移动操作系统硬件权限、位图/媒体管线、蓝牙外设与原生毛玻璃浮层的 4 类能力（`permission`、`media`、`bluetooth`、`dialogs`），由 `openeasy-mobilec` 根据实际引用按需零冗余自动导入。
- **跨平台原生 EDK 库直接复用（`mobile_stdlib.json#nativeEdkDelegated`，8 个全平台库）**：HTTP 网络（`thirdrt/internet`）、统一 SQL（`thirdrt/esql`）、SQLite3（`thirdrt/sqlite3`）、ONNX 推理（`thirdrt/eonnx`）、Protobuf（`thirdrt/eproto`）、对象存储（`thirdrt/es3`）、消息队列（`thirdrt/emq`）与可观测性（`thirdrt/eobs`）**不在移动端 `:stdlib` 中重复编写第二套 Kotlin/ArkTS 实现**，而是声明多平台支持标签 `["windows", "linux", "android", "harmony"]`，直接经 `MiniERT` EDK ABI 全平台共用。

| 模块类别 | 可直接引用的中文命名空间 / 类型 | Android 自动导入包 / 运行时 | HarmonyOS 自动导入包 / 运行时 | 典型自动适配行为 |
| --- | --- | --- | --- | --- |
| 核心运行库 | `EMath`, `EText`, `EBytes`, `EDateTime`, `E列表`, `E字典`, `EJson`, `EAsync`, `E本地配置`, `E文件`, `ESystem`, `E水平仪传感器` | `com.openeasy.mobile.core.*` | `@openeasy/mobile-rt` | 自动补全无限定核心命令前缀、安全类型强转 |
| MiniERT 原生核 | `MiniErtNative`（鸿蒙别名 `MiniErtNapi`；支持 `加载EDK支持库` / `调用EDK文本命令` / `卸载EDK支持库` / `已加载EDK库数`） | `com.openeasy.mobile.core.MiniErtNative` | `@openeasy/mobile-rt` | JNI / N-API 同名调用，零反射衔接 Rust `.so` 与运行时 `dlopen` 动态 EDK 支持库 |
| **OS 原生 · 权限** | `E权限`, `E权限类型` | `com.openeasy.mobile.stdlib.E权限` 等 | `@openeasy/mobile-rt`（子模块 `@openeasy/mobile-rt/stdlib`） | `是否已授权` / `取权限状态摘要`；Android 自动注入 `context`，单端原生权限名受条件编译检查保护 |
| **OS 原生 · 图像** | `E图片工具`, `E图片信息` | `com.openeasy.mobile.stdlib.E图片工具` 等 | `@openeasy/mobile-rt`（子模块 `@openeasy/mobile-rt/stdlib`） | `计算缩放采样率` 双端同构；`压缩JPEG` / `缩放位图` / `读取文件信息` 为 Android 专用 |
| **OS 原生 · 蓝牙** | `E蓝牙`, `E蓝牙设备` | `com.openeasy.mobile.stdlib.E蓝牙` 等 | `@openeasy/mobile-rt`（子模块 `@openeasy/mobile-rt/stdlib`） | `是否支持BLE` / `是否已开启` / `取信号等级文本`；Android 自动注入 `context` |
| **OS 原生 · 弹窗与进度** | `E确认弹窗`, `E底部玻璃弹窗`, `E顶部轻提示`, `E进度条`, `E加载等待遮罩` | `com.openeasy.mobile.stdlib.*` | `@openeasy/mobile-rt`（子模块 `@openeasy/mobile-rt/stdlib`） | 声明式 DSL 使用 `确认弹窗` / `顶部轻提示` / `进度条` / `加载等待遮罩` 自动按需导入 |
| **跨平台原生 EDK 委托** | `internet`, `esql`, `sqlite3`, `eonnx`, `eproto`, `es3`, `emq`, `eobs` | `MiniERT` EDK ABI（`thirdrt/<name>`） | `MiniERT` EDK ABI（`thirdrt/<name>`） | 声明 `["windows", "linux", "android", "harmony"]` 多平台标签，零重复实现 |

---

## 6. 声明式界面树（规范 `*.ui.ez` 与单文件内联 `@页面`）

OpenEasy Mobile 提供两种完全同构于同一棵 `UiNode` AST 的界面书写形态：

1. **规范 Easy 界面文件（推荐标准：`*.ui.ez` + `@后端: mobile`）**：
   - 使用与 Win32、AlGUI 统一的 `页面 <页面名> { <组件类型> <组件名> { 属性: 表达式 ... } }` 大括号块结构，支持容器自由嵌套子组件块与条件编译块，IDE 可视化设计器与文本源码双向无损同步。
2. **单文件内联页面（向后兼容：`@页面 <页面名> ... @结束页面`）**：
   - 适合单文件 `.ez` / `.e.txt` 示例；容器组件写作 `<组件名> (属性 ＝ 值)` ... `结束<组件名>`，叶子组件写作单行 `<组件名> (属性 ＝ 值)`。

事件回调属性（`点击`、`刷新回调`、`确认回调`、`取消回调`、`关闭回调`、`切换回调`）在两种形态下均直接引用配对逻辑文件中的 `.子程序` 名称。

### 6.1 容器组件 1:1 跨端映射表（共 8 个）

| # | 组件类型名 | 单文件闭合标记 | 常用属性 | Android Jetpack Compose 映射 | HarmonyOS NEXT ArkUI 映射 | 说明 |
| :-: | --- | --- | --- | --- | --- | --- |
| 1 | `弹性下拉刷新` | `结束弹性下拉刷新` | `正在刷新`, `刷新回调`, `下拉提示`, `松手提示`, `刷新中提示` | `E弹性下拉刷新(正在刷新 = ..., 刷新回调 = { ... }, ...)` | `E弹性下拉刷新({ 主题: this.当前主题(), 正在刷新: ..., 刷新回调: () => { ... }, ... })` | 双端 1:1 同构 Pulsr 弹性下拉刷新容器 |
| 2 | `滚动区域` | `结束滚动区域` | `内边距`, `间距` | `Column(Modifier.fillMaxSize().verticalScroll(...).padding(...dp), Arrangement.spacedBy(...dp))` | `Scroll() { Column({ space: ... }) { ... }.width('100%').padding(...) }` | 纵向可滚动内容区，保留系统原生阻尼与高刷回弹 |
| 3 | `纵向布局` | `结束纵向布局` | `间距`, `内边距`, `居中` | `E纵向布局(间距 = ...dp, ...)`（`Column`） | `Column({ space: ... }) { ... }` | 垂直线性容器 |
| 4 | `横向布局` | `结束横向布局` | `间距`, `两端对齐`, `居中` | `E横向布局(间距 = ...dp, 横向排列 = ..., ...)`（`Row`） | `Row({ space: ... }) { ... }.justifyContent(...)` | 水平线性容器，支持两端对齐与居中排列 |
| 5 | `毛玻璃卡片` | `结束毛玻璃卡片` | `圆角`（默认 `24`）, `内边距`, `间距`, `点击` | `E毛玻璃卡片(圆角 = ...dp, onClick = ...) { ... }` | `E毛玻璃卡片({ 主题: this.当前主题(), 圆角: ..., 内边距: ..., 点击回调: ... }) { ... }` | 顶部高光边框 + 柔光阴影半透明毛玻璃卡片（兼容别名 `半透明卡片` / `毛玻璃` 及旧版卡片名称） |
| 6 | `条件渲染` | `结束条件渲染` | `条件`（逻辑表达式） | `if (<条件>) { ... }` | `if (<条件>) { ... }` | 声明式条件子树挂载（常用于多页签视图切换） |
| 7 | `层叠布局` | `结束层叠布局` | `居中`, `内边距` | `E层叠布局 { ... }`（`Box`） | `Stack() { ... }` | 层叠重叠容器（常用于浮层、徽章与表盘叠放） |
| 8 | **`循环渲染`** | `结束循环渲染` | `列表`（`文本列表` / `整数列表` 表达式）, `项名`（当前项局部变量名，默认 `项`） | `for (<项名> in <列表>) { ... }` | `ForEach(<列表>, (<项名>: string, _idx: number) => { ... })` | 声明式动态列表渲染容器，响应 `文本列表` 增删变化自动增量更新 |

> 另在标准库 `dialogs` 模块中提供原生抽屉容器 `E底部玻璃弹窗`（`显示`, `标题`, `关闭回调` + 内容槽），详见 [`mobile_stdlib.json`](mobile_stdlib.json)。

### 6.2 叶子、表单、浮层与进度组件 1:1 跨端映射表（共 17 个：基础展示 10 个 + 浮层与进度 4 个 + 表单控件 3 个）

| # | 组件类型名 | 所属库 | 常用属性 | Android Jetpack Compose 映射 | HarmonyOS NEXT ArkUI 映射 | 说明 |
| :-: | --- | :---: | --- | --- | --- | --- |
| 1 | `呼吸光晕评分` | `:ui` | `总分`, `标签`, `等级`, `左指标名`, `左指标值`, `左副标题`, `右指标名`, `右指标值`, `右副标题`, `刷新键`, `单位`, `变化值` | `E呼吸光晕评分(...)` | `E呼吸光晕评分({ 主题: this.当前主题(), ... })` | Pulsr 三层丝绸呼吸光晕球 + 58sp 大数字 + 双列玻璃指标胶囊 |
| 2 | `临床三色条` | `:ui` | `当前值`, `最小值`, `最大值`, `正常阈值`, `严重阈值`, `越高越好`, `左标签`, `中标签`, `右标签` | `E临床三色条(...)` | `E临床三色条({ 主题: this.当前主题(), ... })` | 翡翠绿 / 琥珀金 / 珊瑚红三区临床阈值渐变轨道 |
| 3 | `香槟洞察卡` | `:ui` | `标题`, `正文`, `操作文字`, `标签列表`, `点击` | `E香槟洞察卡(...)` | `E香槟洞察卡({ 主题: this.当前主题(), ... })` | Pulsr 暖香槟语义卡（浅瓷白 `#EBE2CE` / 暖炭黑 `#3A3323`） |
| 4 | `主操作按钮` | `:ui` | `文字`, `副标题`, `眉标`, `启用`, `圆角`, `点击` | `E主操作按钮(...)` | `E主操作按钮({ 主题: this.当前主题(), ... })` | 曜石黑 / 象牙白单色主行动按钮，含眉标/副标题自动切换 Hero 样式 |
| 5 | `胶囊标签` | `:ui` | `文字`, `高亮`, `点击` | `E胶囊标签(...)` | `E胶囊标签({ 主题: this.当前主题(), ... })` | 紧凑型圆角状态胶囊，`高亮 ＝ 真` 自动绑定主题强调色 |
| 6 | `长按确认表盘` | `:ui` | `标签`, `已确认标签`, `尺寸`, `长按毫秒`, `确认回调` | `E长按确认表盘(...)` | `E长按确认表盘({ 主题: this.当前主题(), ... })` | 瑞士腕表表冠风格 24 刻度径向长按充能确认表盘 |
| 7 | `评分环` | `:ui` | `分数`, `标签`, `单位`, `尺寸`, `副标题`, `刷新键` | `E评分环(...)` | `E评分环({ 主题: this.当前主题(), ... })` | 双端 1:1 环形分值 Canvas 指示器，自动应用临床强调色 |
| 8 | `文本` | `:ui` | `内容`, `样式`（`“标题”` / `“副标题”` / `“正文”` / `“说明”` / `“强调”`） | `Text(text = ..., color = E当前主题.*)` | `Text(...).fontColor(this.当前主题().*)` | 语义分级文本节点，严禁硬编码裸色值 |
| 9 | `间距` | `:ui` | `高度`, `宽度` | `E间距(高度 = ...dp, 宽度 = ...dp)` | `Blank().height(...).width(...)` | 声明式布局留白间隔 |
| 10 | `底部悬浮玻璃导航栏` | `:ui` | `当前索引`, `切换回调`, `项目`（如 `“总览\|评估\|训练\|记录”`） | `E底部悬浮玻璃导航栏(...)` | `E底部悬浮玻璃导航栏({ 主题: this.当前主题(), ... })` | 999dp 悬浮毛玻璃胶囊底部导航栏，含激活态指示胶囊（别名 `底部悬浮导航栏` / `底部导航栏`） |
| 11 | **`确认弹窗`** | `:stdlib` | `显示`, `标题`, `正文`, `确认文字`, `取消文字`, `确认回调`, `取消回调` | `E确认弹窗(显示 = ..., 标题 = ..., 正文 = ..., 确认文字 = ..., 取消文字 = ..., 确认回调 = { ... }, 取消回调 = { ... })` | `E确认弹窗({ 主题: this.当前主题(), 显示: ..., 标题: ..., 正文: ..., 确认文字: ..., 取消文字: ..., 确认回调: () => { ... }, 取消回调: () => { ... } })` | 28dp 圆角毛玻璃居中模态确认弹窗 |
| 12 | **`顶部轻提示`** | `:stdlib` | `显示`, `内容`, `类型`（`“info”` / `“success”` / `“warning”` / `“error”`）, `关闭回调` | `E顶部轻提示(显示 = ..., 内容 = ..., 类型 = ..., 关闭回调 = { ... })` | `E顶部轻提示({ 主题: this.当前主题(), 显示: ..., 内容: ..., 类型: ..., 关闭回调: () => { ... } })` | 顶部悬浮毛玻璃胶囊通知条，按语义绑定青碧/翡翠/琥珀/珊瑚色令牌 |
| 13 | **`进度条`** | `:stdlib` | `进度`（`0.0..1.0`）, `标签`, `右侧文字` | `E进度条(进度 = ..., 标签 = ..., 右侧文字 = ...)` | `E进度条({ 主题: this.当前主题(), 进度: ..., 标签: ..., 右侧文字: ... })` | 圆角平滑动画线性进度条，双色翡翠/青碧渐变轨道 |
| 14 | **`加载等待遮罩`** | `:stdlib` | `显示`, `提示文字` | `E加载等待遮罩(显示 = ..., 提示文字 = ...)` | `E加载等待遮罩({ 主题: this.当前主题(), 显示: ..., 提示文字: ... })` | 全屏半透明蒙层 + 居中毛玻璃加载卡，自动拦截底层重复点击 |
| 15 | **`输入框`** | `:ui` | `内容`, `变更回调`, `标签`, `占位提示`, `密码模式`, `单行`, `启用` | `E输入框(内容 = ..., 变更回调 = { ... }, 标签 = ..., 占位提示 = ..., 密码模式 = ...)` | `E输入框({ 主题: this.当前主题(), 内容: ..., 标签: ..., 占位提示: ..., 密码模式: ..., 变更回调: (v: string) => { ... } })` | 毛玻璃效果原生表单输入框，支持密码遮罩、单/多行与焦点边框 |
| 16 | **`开关`** | `:ui` | `已开启`, `切换回调`, `标签`, `副标题`, `启用` | `E开关(已开启 = ..., 切换回调 = { ... }, 标签 = ..., 副标题 = ...)` | `E开关({ 主题: this.当前主题(), 已开启: ..., 标签: ..., 副标题: ..., 切换回调: (v: boolean) => { ... } })` | 毛玻璃风格胶囊开关控件，含触觉反馈与自动半透明行卡片包装 |
| 17 | **`滑块`** | `:ui` | `当前值`, `变更回调`, `最小值`, `最大值`, `标签`, `单位`, `启用` | `E滑块(当前值 = ..., 变更回调 = { ... }, 最小值 = ..., 最大值 = ..., 标签 = ..., 单位 = ...)` | `E滑块({ 主题: this.当前主题(), 当前值: ..., 最小值: ..., 最大值: ..., 标签: ..., 单位: ..., 变更回调: (v: number) => { ... } })` | 毛玻璃风格连续值滑块卡片，右上角实时展示格式化读数胶囊 |

> **主题色约束**：所有组件背景、边框、文字与强调色均由 `E当前主题`（Android）与 `E主题色板`（HarmonyOS `E浅瓷白主题` / `E暖炭黑主题`）驱动，并由 `mobile_rt/harmony/tests/verify_generated_ets.mjs` 在 CI 中强制扫描校验。

---

## 7. 形式化语法摘要（EBNF）

### 7.1 规范 Easy 移动界面文件（`*.ui.ez`，`@后端: mobile`）

```ebnf
MobileUiFile    = { UiHeaderDir | Comment } , { MobilePageBlock } ;
UiHeaderDir     = "@后端" , ":" , "mobile"
                | "@程序集" , ":" , Ident
                | "@使用" , ":" , Ident , { "," , Ident } ;

MobilePageBlock = "页面" , Ident , "{" , { UiBlockItem | CondBlock } , "}" ;
UiBlockItem     = WidgetType , [ Ident ] , "{" , { UiPropEntry | UiBlockItem | CondBlock } , "}" ;
UiPropEntry     = Ident , ( ":" | "：" ) , Expr ;
WidgetType      = ContainerName | LeafWidget ;
```

### 7.2 逻辑文件（`*.win.ez` / `*.ez`）与兼容单文件（`.e.txt`）

```ebnf
Program         = { HeaderDir | CondBlock | StateDecl | SubDecl | ShorthandPage | Comment } ;

HeaderDir       = ".版本" IntLit
                | ".程序集" Ident
                | ".移动程序" Ident "," PackageName
                | ".引用支持库" Ident
                | ".引用外部库" Ident "," StringLit ;

CondBlock       = DotCondBlock | HashCondBlock ;
DotCondBlock    = ".条件判断开始" "(" CondExpr ")" { Item }
                  { ".条件判断" "(" CondExpr ")" { Item } }
                  [ ".条件默认" { Item } ]
                  ".条件判断结束" ;
HashCondBlock   = "#如果" PlatformCond { Item }
                  { "#否则如果" PlatformCond { Item } }
                  [ "#否则" { Item } ]
                  ( "#结束如果" | "#如果结束" ) ;
PlatformCond    = [ "(" | "（" ] ( "平台" | "platform" | "target" )
                  ( "＝" | "=" | "==" | "≠" | "!=" )
                  ( "安卓" | "android" | "鸿蒙" | "harmony" | "harmonyos" )
                  [ ")" | "）" ] ;

StateDecl       = "@状态" Ident "," TypeName [ "," Expr ] ;
TypeName        = "整数型" | "长整数型" | "小数型" | "双精度小数型" | "文本型" | "逻辑型" | "文本列表" | Ident ;

SubDecl         = ".子程序" Ident [ "," TypeName ] { ParamDecl } { LocalDecl } { Stmt } ;
ParamDecl       = ".参数" Ident "," TypeName ;
LocalDecl       = ".局部变量" Ident "," TypeName [ "," Expr ] ;

Stmt            = AssignStmt | CompoundAssignStmt | CallStmt | IfTrueStmt | IfElseStmt
                | LoopStmt | WhileLoopStmt | TryCatchStmt | ReturnErrorStmt
                | BreakStmt | ContinueStmt | ReturnStmt | CondBlock ;
CompoundAssignStmt = LValue ( "+=" | "-=" | "*=" | "/=" | "%=" ) Expr | LValue ( "++" | "--" ) ;
TryCatchStmt    = ".尝试" { Stmt } ".出错" [ "(" Ident ")" ] { Stmt } ".尝试结束" ;
ReturnErrorStmt = "返回错误" "(" Expr [ "," Expr ] ")" ;
IfTrueStmt      = "如果真" "(" Expr ")" { Stmt } "如果真结束" ;
IfElseStmt      = "如果" "(" Expr ")" { Stmt }
                  { "否则如果" "(" Expr ")" { Stmt } }
                  [ "否则" { Stmt } ]
                  "如果结束" ;
LoopStmt        = "计次循环首" "(" Expr [ "," Ident ] ")" { Stmt } "计次循环尾" "(" ")" ;
WhileLoopStmt   = "判断循环首" "(" Expr ")" { Stmt } "判断循环尾" "(" ")" ;
BreakStmt       = "跳出循环" "(" ")" ;
ContinueStmt    = "到循环尾" "(" ")" ;
ReturnStmt      = "返回" "(" [ Expr ] ")" ;

(* 单文件内联页面：与 *.ui.ez 共享同一棵 UiNode AST *)
ShorthandPage   = "@页面" Ident { ShorthandUiNode | CondBlock } "@结束页面" ;
ShorthandUiNode = ContainerOpen { ShorthandUiNode | CondBlock } ContainerClose
                | LeafWidget "(" [ PropList ] ")" ;
ContainerOpen   = ContainerName "(" [ PropList ] ")" ;
ContainerClose  = "结束" ContainerName ;
ContainerName   = "弹性下拉刷新" | "滚动区域" | "纵向布局" | "横向布局"
                | "毛玻璃卡片" | "条件渲染" | "层叠布局" | "循环渲染" ;
                (* 兼容别名: "半透明卡片" | "毛玻璃" 及历史卡片旧名 -> "毛玻璃卡片" *)
LeafWidget      = "呼吸光晕评分" | "临床三色条" | "香槟洞察卡" | "主操作按钮" | "胶囊标签"
                | "长按确认表盘" | "评分环" | "文本" | "间距" | "底部悬浮玻璃导航栏"
                | "确认弹窗" | "顶部轻提示" | "进度条" | "加载等待遮罩"
                | "输入框" | "开关" | "滑块" ;
PropList        = PropAssign { "," PropAssign } ;
PropAssign      = Ident ( "＝" | "=" ) Expr ;
```

---

## 8. 完整编译示例与 CLI 用法

`openeasy-mobilec` 原生支持输入 **标准 Easy 工程清单（`*.eproj`）** 以及 **单文件源码（`*.ez` / 历史 `.e.txt`）**，一键完成静态/跨端/外部库检查并同时发射 Android Jetpack Compose（`GeneratedMobileApp.kt`）与 HarmonyOS NEXT 严格 ArkUI（`GeneratedMobileApp.ets`）：

```powershell
# 1. 编译综合 Easy 工程（易镜体态实验室：*.eproj + *.win.ez + *.ui.ez）
openeasy-mobilec check mobile_rt/examples/易镜体态实验室/易镜体态实验室.eproj --target both
openeasy-mobilec compile mobile_rt/examples/易镜体态实验室/易镜体态实验室.eproj `
    --target both `
    --out-android mobile_rt/android/posturelab-easy/src/main/java/com/openeasy/mobile/posturelab `
    --out-harmony mobile_rt/examples/易镜体态实验室/out_harmony

# 2. 编译外部 AAR/HAR 零反射直调示例工程（验证 .引用外部库 与 eproj.externalBindings）
openeasy-mobilec check mobile_rt/examples/外部库直调演示/外部库直调演示.eproj --target both
openeasy-mobilec compile mobile_rt/examples/外部库直调演示/外部库直调演示.eproj `
    --target both `
    --out-android mobile_rt/target/verify_binddemo/android `
    --out-harmony mobile_rt/target/verify_binddemo/harmony

# 3. 编译体态打卡助手标准工程（体态打卡助手/体态打卡助手.eproj）
openeasy-mobilec check mobile_rt/examples/体态打卡助手/体态打卡助手.eproj `
    --spec mobile_rt/spec/mobile_core.json `
    --target both
openeasy-mobilec compile mobile_rt/examples/体态打卡助手/体态打卡助手.eproj `
    --spec mobile_rt/spec/mobile_core.json `
    --target both `
    --out-android mobile_rt/android/generated-app/src/main/java/com/openeasy/mobile/generated `
    --out-harmony mobile_rt/examples/体态打卡助手/out_harmony

# 4. 检视并编译「移动运行时综合测试」示例工程（多页面导航 + 表单控件 + 文本列表/循环渲染 + 多文件发现）
openeasy-mobilec inspect mobile_rt/examples/移动运行时综合测试/移动运行时综合测试.eproj
openeasy-mobilec check mobile_rt/examples/移动运行时综合测试/移动运行时综合测试.eproj --target both
openeasy-mobilec compile mobile_rt/examples/移动运行时综合测试/移动运行时综合测试.eproj `
    --target both `
    --out-android mobile_rt/target/verify_foundation/android `
    --out-harmony mobile_rt/target/verify_foundation/harmony

# 5. 导出目标平台裁剪后的类型化 AST
openeasy-mobilec ast mobile_rt/examples/易镜体态实验室/易镜体态实验室.eproj --target android
```
