# 底座能力综合测试（OpenEasy Mobile Phase 4 Foundation Verification App）

> **实验性目标说明**：本示例工程面向 **安卓原生程序 (实验性)** 与 **鸿蒙原生程序 (实验性)** 双端原生移动目标，作为 OpenEasy `e26` 移动端 Phase 4 全底座能力的一体化验证工程。

## 工程结构

```text
底座能力综合测试/
├── 底座能力综合测试.eproj     # e26 移动工程清单（含 mobile_* + MiniERT + nativeEdkDelegated 声明）
├── src/
│   ├── 主页面.win.ez          # 入口逻辑程序集（@状态 / 文本列表 / .条件判断开始 / 跨页导航 / 回调）
│   ├── 算法模块.ez            # 独立第二 .ez 模块（判断循环首 / 到循环尾 / 跳出循环 / 否则如果）
│   ├── 主页面.ui.ez           # 主页面声明式界面（@后端: mobile，含 输入框 / 开关 / 滑块 / 循环渲染）
│   └── 详情页.ui.ez           # 第二页面声明式界面（跨页状态汇总、算法结果展示与 返回上页 CTA）
└── README.md
```

## 覆盖的 Phase 4 底座能力矩阵

| 能力维度 | 验证内容 | 对应文件 |
| --- | --- | --- |
| **统一 `e26` 多文件工程** | `*.eproj` 自动发现并合并 `src/` 下多 `.ez` 与多 `.ui.ez` 文件 | `底座能力综合测试.eproj` |
| **原生 EDK 支持库路由声明** | 校验 `nativeEdkDelegated`（`internet`、`esql`）跨端支持库声明不报错、不重复造轮子 | `底座能力综合测试.eproj`、`src/主页面.win.ez` |
| **`e26` 条件编译** | `.条件判断开始 (安卓)` / `.条件判断 (鸿蒙)` / `.条件判断结束` 分别输出「安卓原生程序 (实验性)」与「鸿蒙原生程序 (实验性)」 | `src/主页面.win.ez` |
| **跨文件控制流与循环语句** | 独立模块 `计算累加阈值` 覆盖 `判断循环首`、`到循环尾 ()`、`跳出循环 ()`、`如果 / 否则如果 / 否则 / 如果结束` | `src/算法模块.ez` |
| **响应式列表与表单交互控件** | `@状态 文本列表`、`循环渲染`、`输入框`、`开关`、`滑块` 及参数化回调（`更新用户名` / `切换通知` / `更新灵敏度`） | `src/主页面.win.ez`、`src/主页面.ui.ez` |
| **多页面导航栈** | `页面 主页面` ↔ `页面 详情页`，覆盖 `进入页面 (“详情页”)`、`返回上页 ()`、`取当前页面 ()`、`取页面层数 ()` | `src/主页面.ui.ez`、`src/详情页.ui.ez` |
| **Rust MiniERT 与移动端标准库** | 调用 `MiniErtNative.取内核版本`、`MiniErtNative.原生SHA256`、`E权限.取权限状态摘要`、`E图片工具.计算缩放采样率`、`E蓝牙.取信号等级文本` | `src/主页面.win.ez` |
| **Pulsr 液态玻璃主题系统** | 浅瓷白 / 暖炭黑一键切换（`深色模式`），零硬编码色值 | `src/主页面.ui.ez`、`src/详情页.ui.ez` |

## 本地编译与校验命令

### 1. 检查工程元数据与双端静态语义

```powershell
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- inspect mobile_rt/examples/底座能力综合测试/底座能力综合测试.eproj
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- check mobile_rt/examples/底座能力综合测试/底座能力综合测试.eproj --target both
```

### 2. 编译直出 Android Compose 与 HarmonyOS NEXT 严格 ArkTS

```powershell
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- compile mobile_rt/examples/底座能力综合测试/底座能力综合测试.eproj `
  --target both `
  --out-android mobile_rt/target/verify_foundation/android `
  --out-harmony mobile_rt/target/verify_foundation/harmony
```

### 3. 校验生成的 HarmonyOS NEXT 严格 ArkTS 代码

```powershell
node mobile_rt/harmony/tests/verify_generated_ets.mjs mobile_rt/target/verify_foundation/harmony/GeneratedMobileApp.ets
```
