# 易镜体态实验室（OpenEasy Mobile PostureLab）

本工程是 **OpenEasy Mobile (`e26`)** 旗舰示范移动应用，严格采用 OpenEasy `e26` 统一配对工程布局（对齐 `docs/e26语法结构标准.md` §2.2 & §7.3，与 `@后端: win32`、`@后端: algui` 共享同一套 `*.ui.ez` 界面描述语法）：

- **`易镜体态实验室.eproj`**：`e26` 移动工程清单（`target: "MobileApp"`），配对声明 `entry.source` 与 `entry.ui`。
- **`src/主页面.win.ez`**：纯中文窗口/页面程序集，承载 `@状态` 响应式状态、跨端条件编译与全部 `.子程序` 业务逻辑。
- **`src/主页面.ui.ez`**：纯中文 `e26` 大括号块声明式界面描述文件（`@后端: mobile`）。

经由 `openeasy-mobilec` 单源双端编译发射为：

- **Android 原生应用**：零反射 Kotlin + Jetpack Compose（依赖 `:core`、`:ui`、`:stdlib` 与 Rust `libopeneasy_miniert.so` JNI），宿主模块位于 [`mobile_rt/android/posturelab-easy`](../../android/posturelab-easy)。
- **HarmonyOS NEXT 原生应用**：严格模式 ArkTS + ArkUI（依赖 `@openeasy/mobile-rt` 与 Rust `libopeneasy_miniert.so` N-API）。

## 工程结构

```text
易镜体态实验室/
├── 易镜体态实验室.eproj     # e26 移动工程清单（entry.source + entry.ui）
├── src/
│   ├── 主页面.win.ez        # 状态与业务逻辑程序集（零内联 UI）
│   └── 主页面.ui.ez         # 4 页签 e26 大括号界面描述（@后端: mobile）
└── README.md
```

## 核心特性

- **100% Pulsr 液态玻璃设计系统（零硬编码色值）**：完整运用 `E易镜主题`、`E呼吸光晕评分`、`E香槟洞察卡`、`E液态玻璃卡片`、`E临床三色条`、`E评分环`、`E长按确认表盘`、`E弹性下拉刷新`、`E底部悬浮玻璃导航栏` 以及 Phase 3 标准交互组件 `E确认弹窗`、`E顶部轻提示`、`E进度条`，支持浅瓷白与暖炭黑一键切换。
- **Rust MiniERT 原生生物力学驱动**：实时调用 `MiniErtNative.原生体态评分`、`MiniErtNative.取内核版本` 与 `MiniErtNative.原生SHA256`，自动根据最弱生物力学轴动态生成针对性纠偏处方。
- **4 页签完整临床闭环**：
  1. **总览**：呼吸光晕综合评分、动态香槟纠偏洞察卡、24 刻度长按打卡表盘与快捷训练入口。
  2. **评估**：`黄金中立位` / `办公探颈` / `骨盆前倾` 三场景一键切换，完整 5 维临床三色阈值条（头部倾斜角、高低肩差、颅椎角 CVA、胸椎后凸角、骨盆前倾角）与正面/侧面双评分环。
  3. **训练**：自动生成的首推/次推纠偏训练处方、今日完成度进度条、`完成 1 组并记录` 交互，以及带二次确认弹窗的进度重置。
  4. **记录**：当前评估场景、打卡摘要、条件编译宿主标识、Rust MiniERT 版本、报告防伪指纹与 `E权限` 相机权限状态检测。

## 使用 `openeasy-mobilec` 编译

### 1. 静态语法与跨端能力检查

```powershell
openeasy-mobilec check mobile_rt/examples/易镜体态实验室/易镜体态实验室.eproj --target both
```

### 2. 双端原生代码发射（Android + HarmonyOS NEXT）

```powershell
openeasy-mobilec compile mobile_rt/examples/易镜体态实验室/易镜体态实验室.eproj `
  --target both `
  --out-android mobile_rt/android/posturelab-easy/src/main/java/com/openeasy/mobile/posturelab `
  --out-harmony mobile_rt/examples/易镜体态实验室/out_harmony
```

### 3. 构建并运行 Android 宿主 APK

```powershell
cd mobile_rt/android
.\gradlew.bat :posturelab-easy:assembleDebug
adb install -r .\posturelab-easy\build\outputs\apk\debug\posturelab-easy-debug.apk
adb shell am start -n com.openeasy.mobile.posturelab/.MainActivity
```

### 4. 校验 HarmonyOS NEXT 生成的严格 ArkTS 代码

```powershell
node mobile_rt/harmony/tests/verify_generated_ets.mjs `
  mobile_rt/examples/易镜体态实验室/out_harmony/GeneratedMobileApp.ets
```
