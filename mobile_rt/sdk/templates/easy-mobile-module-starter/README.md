# 纯中文 `e26` 移动复用模块模板（`easy-mobile-module-starter`）

> **适用目标**：**`安卓原生程序 (实验性)`**（`AndroidApp`） · **`鸿蒙原生程序 (实验性)`**（`HarmonyApp`） · **`移动跨端原生程序（安卓 / 鸿蒙）(实验性)`**（`MobileApp`）

无需编写任何 **Kotlin**、**ArkTS** 或 **Rust**，社区开发者即可使用纯中文 `e26` 源码（`*.ez`）封装可复用的业务逻辑、数据格式化、校验器或领域计算模块，并由 `openeasy-mobilec` 编译为 **Android 与 HarmonyOS 100% 同构的原生代码**。

---

## 目录结构

```text
easy-mobile-module-starter/
├── README.md                 # 模块开发与接入说明
├── 格式工具模块.e.d.txt        # 易镜 IDE 补全与接口声明存根
└── src/
    └── 格式工具模块.ez        # 纯中文跨端复用子程序（基于 EMath / EText）
```

---

## 一、工作原理：`sourceDir` 多文件自动发现

在 `e26` 移动工程（`*.eproj`）中，`openeasy-mobilec` 会自动扫描 `sourceDir`（默认 `src/`）及其子目录下的所有附加 `*.ez` 文件，将其 `.子程序` 合并进当前工程并同步完成双端类型与平台能力校验：

1. 将本模板的 `src/格式工具模块.ez` 复制到你的移动工程 `src/`（或 `src/modules/`）目录。
2. 在页面逻辑文件（如 `src/主页面.win.ez`）中直接调用模块导出的中文子程序：

```e
.子程序 更新评估摘要
    .局部变量 评级文本, 文本型
    .局部变量 完成率文本, 文本型
    .局部变量 标题文本, 文本型
    评级文本 ＝ 格式化分数等级 (88)
    完成率文本 ＝ 格式化百分比 (3.0, 4.0)
    标题文本 ＝ 规范化标签文本 (“  每日体态训练打卡记录  ”, 8)
    状态提示 ＝ 标题文本 + “ · ” + 评级文本 + “ · ” + 完成率文本
```

3. 照常运行 `openeasy-mobilec check` / `compile`，即可一键生成 Android Jetpack Compose 与 HarmonyOS NEXT 严格模式 ArkTS 原生代码：

```powershell
openeasy-mobilec check <你的应用.eproj> --target both
openeasy-mobilec compile <你的应用.eproj> --target both `
  --out-android <android_out> --out-harmony <harmony_out>
```

---

## 二、随包提供 `.e.d.txt` 声明存根

`格式工具模块.e.d.txt` 以纯文本描述模块版本号、目标平台与每个 `.子程序` 的参数和返回类型，供易镜 IDE 代码提示、文档索引与社区包审核工具直接读取。

---

## 三、编写跨端纯中文模块的 4 条规范

1. **优先调用双端同构核心库**：`EMath`、`EText`、`EBytes`（不含单端独占命令）、`EDateTime`、`E列表`、`E字典`、`EJson` 与 `MiniErtNative` 均在安卓与鸿蒙保持 1:1 语义一致。
2. **单端命令必须加条件编译门禁**：若模块内需调用平台独占命令，必须包裹在 `.条件判断开始 (安卓)` / `.条件判断 (鸿蒙)` / `.条件判断结束`（或 `#如果 平台 ＝ 安卓`）内。
3. **保持函数无副作用**：纯逻辑模块只定义 `.子程序`（避免擅自引入顶层 `@状态` 或硬编码任何主题色值），便于被多个不同页面自由复用。
4. **双端提交前执行静态校验**：放入示例工程后执行 `openeasy-mobilec check <工程.eproj> --target both` 确认零诊断错误。
