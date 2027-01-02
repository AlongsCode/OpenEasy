# 体态打卡助手（OpenEasy Mobile 跨端中文声明式范例）

本工程采用标准的 Easy 语言移动工程结构（`*.eproj` + `src/*.win.ez` + `src/*.ui.ez`），通过 `openeasy-mobilec` 编译生成两大移动原生平台代码：

- **Android**：原生 Kotlin + Jetpack Compose（依赖 `:core`、`:ui` 与 Rust `libopeneasy_miniert.so` JNI）
- **HarmonyOS NEXT**：原生严格模式 ArkTS + ArkUI（依赖 `@openeasy/mobile-rt` 与 Rust `libopeneasy_miniert.so` N-API）

## 工程结构

```text
体态打卡助手/
├── 体态打卡助手.eproj         # Easy 移动工程清单（standard: "easy"，target: "MobileApp"）
├── src/
│   ├── 主页面.win.ez          # 页面状态、条件编译与业务子程序
│   └── 主页面.ui.ez           # 声明式移动界面描述（@后端: mobile）
├── out_harmony/               # HarmonyOS NEXT 生成目录（GeneratedMobileApp.ets）
└── README.md
```

## 应用特性

- **零硬编码色值**：所有界面颜色均由毛玻璃主题系统（`E易镜主题` / `E当前主题`）提供，支持浅瓷白与暖炭黑一键切换。
- **跨端条件编译**：使用标准 `.条件判断开始 (安卓)` / `.条件判断 (鸿蒙)` / `.条件判断结束` 在编译期区分宿主平台。
- **Rust MiniERT 原生驱动**：实时调用 `MiniErtNative.原生体态评分`、`MiniErtNative.取内核版本` 与 `MiniErtNative.原生SHA256`，经 `EJson` 解析与 `EMath` 舍入后驱动响应式状态更新。
- **三页签毛玻璃界面**：
  - **总览**：弹性下拉刷新、呼吸光晕评分头图、香槟洞察卡、24 刻度长按打卡表盘与主行动按钮。
  - **评估**：头部倾斜角 / 颅椎角 CVA / 胸椎后凸角临床三色条、久坐模拟与黄金中立位切换、正面/侧面双评分环。
  - **内核**：运行时平台标识、MiniERT 版本与原生 SHA-256 指纹自检。

## 使用 `openeasy-mobilec` 编译

### 1. 编译为 Android 原生 Compose 代码

将 `体态打卡助手.eproj` 编译输出到 Android 宿主模块 `mobile_rt/android/generated-app`：

```powershell
openeasy-mobilec compile `
  mobile_rt/examples/体态打卡助手/体态打卡助手.eproj `
  --target android `
  --out-android mobile_rt/android/generated-app/src/main/java/com/openeasy/mobile/generated/GeneratedMobileApp.kt
```

构建并安装 Debug APK 至模拟器或真机：

```powershell
cd mobile_rt/android
.\gradlew.bat :generated-app:assembleDebug
adb install -r .\generated-app\build\outputs\apk\debug\generated-app-debug.apk
adb shell am start -n com.openeasy.mobile.generated/.MainActivity
```

### 2. 编译为 HarmonyOS NEXT 原生 ArkUI 代码

将同一份 `体态打卡助手.eproj` 编译为严格模式 ArkTS / ArkUI 页面：

```powershell
openeasy-mobilec compile `
  mobile_rt/examples/体态打卡助手/体态打卡助手.eproj `
  --target harmony `
  --out-harmony mobile_rt/examples/体态打卡助手/out_harmony/GeneratedMobileApp.ets
```

> 产物直接引用 `@openeasy/mobile-rt`（`mobile_rt/harmony/Index.ets`），无需修改任何业务源码即可在 HarmonyOS NEXT DevEco Studio 中编译运行。
