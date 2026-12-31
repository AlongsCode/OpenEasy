# 体态打卡助手（OpenEasy Mobile 跨端中文声明式范例）

本目录包含一份纯中文 OpenEasy Mobile 声明式源码 [`主程序.e.txt`](主程序.e.txt)，使用 **OpenEasy Mobile Declarative `.e.txt` v1** 语法编写，通过 `openeasy-mobilec` 单源编译发射至两大移动原生平台：

- **Android**：原生 Kotlin + Jetpack Compose（依赖 `:core`、`:ui` 与 Rust `libopeneasy_miniert.so` JNI）
- **HarmonyOS NEXT**：原生严格模式 ArkTS + ArkUI（依赖 `@openeasy/mobile-rt` 与 Rust `libopeneasy_miniert.so` N-API）

## 应用亮点

- **零硬编码色值**：所有界面颜色均由液态玻璃主题系统（`E易镜主题` / `E当前主题`）提供，支持浅瓷白与暖炭黑一键切换。
- **条件编译隔离**：使用 `#如果 平台 ＝ 安卓` / `#否则如果 平台 ＝ 鸿蒙` / `#结束如果` 在编译期精准识别宿主平台。
- **Rust MiniERT 原生驱动**：实时调用 `MiniErtNative.原生体态评分`、`MiniErtNative.取内核版本` 与 `MiniErtNative.原生SHA256`，经 `EJson` 解析与 `EMath` 舍入后驱动响应式状态更新。
- **三页签旗舰液态玻璃体验**：
  - **总览**：弹性下拉刷新、呼吸光晕评分头图、香槟洞察卡、24 刻度长按打卡表盘与主行动按钮。
  - **评估**：头部倾斜角 / 颅椎角 CVA / 胸椎后凸角临床三色条、久坐模拟与黄金中立位切换、正面/侧面双评分环。
  - **内核**：运行时平台标识、MiniERT 版本与原生 SHA-256 指纹自检。

## 使用 `openeasy-mobilec` 编译

### 1. 编译为 Android 原生 Compose 代码

将 `主程序.e.txt` 发射到 Android 宿主模块 `mobile_rt/android/generated-app`：

```powershell
openeasy-mobilec compile `
  mobile_rt/examples/体态打卡助手/主程序.e.txt `
  --target android `
  --out mobile_rt/android/generated-app/src/main/java/com/openeasy/mobile/generated/GeneratedMobileApp.kt
```

构建并安装 Debug APK 至模拟器或真机：

```powershell
cd mobile_rt/android
.\gradlew.bat :generated-app:assembleDebug
adb install -r .\generated-app\build\outputs\apk\debug\generated-app-debug.apk
adb shell am start -n com.openeasy.mobile.generated/.MainActivity
```

### 2. 编译为 HarmonyOS NEXT 原生 ArkUI 代码

将同一份 `主程序.e.txt` 发射为严格 ArkTS / ArkUI 页面：

```powershell
openeasy-mobilec compile `
  mobile_rt/examples/体态打卡助手/主程序.e.txt `
  --target harmony `
  --out mobile_rt/harmony/generated/GeneratedMobileApp.ets
```

> 产物直接引用 `@openeasy/mobile-rt`（`mobile_rt/harmony/Index.ets`），无需修改任何业务源码即可在 HarmonyOS NEXT DevEco Studio 中编译运行。
