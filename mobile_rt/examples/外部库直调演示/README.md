# 外部库直调演示（Android AAR 零反射薄封装 + `e26` 配对工程范例）

本目录展示 **OpenEasy Mobile `e26` 完整外部库工作流**：

> **拖入 `.aar` → `openeasy-bindgen` 自动生成零反射薄封装 → `e26` 配对工程（`*.win.ez` + `*.ui.ez` + `*.eproj`）中文直调 → `openeasy-mobilec` 双端原生编译**

## 目录结构

```text
外部库直调演示/
├── 外部库直调演示.eproj                    # e26 移动工程清单（target: MobileApp + externalBindings）
├── bindings/
│   ├── androidx_math.ebind.json           # openeasy-bindgen 提取的机器可读清单（含 bindingPackage / bindingObjectName）
│   ├── AndroidxMathThinBinding.kt         # 100% 可被 kotlinc 直接编译的零反射 Kotlin 薄封装
│   └── androidx_math.e.d.txt              # 中文声明存根（供 IDE 补全与类型参考）
└── src/
    ├── 主页面.win.ez                       # 页面状态、子程序逻辑、.引用外部库与跨端条件编译
    └── 主页面.ui.ez                        # e26 统一大括号界面描述（@后端: mobile）
```

## 1. 拖入 `.aar` 自动生成零反射薄封装

本范例直接使用真实 AndroidX 产物 `androidx.core:core:1.15.0`（`core-1.15.0.aar`）中的 `androidx.core.math.MathUtils`，通过 `openeasy-bindgen` 纯内存解析 `AndroidManifest.xml` 与 `classes.jar` 字节码生成绑定产物：

```powershell
openeasy-bindgen aar <path/to/core-1.15.0.aar> `
  --filter androidx.core.math `
  --package com.openeasy.mobile.bindings `
  --name androidx_math `
  --out mobile_rt/examples/外部库直调演示/bindings
```

生成的 `bindings/androidx_math.ebind.json` 自动包含：
- `"bindingPackage": "com.openeasy.mobile.bindings"`
- `"bindingObjectName": "AndroidxMathThinBinding"`
- `MathUtils` 全部 17 个零反射公开静态方法（含 `openEasyName` 扁平别名与标准类名方法），例如：
  - `MathUtils_clamp` / `MathUtils.clamp`（`Int` / `Long` / `Float` / `Double` 4 个重载）
  - `MathUtils_addExact`、`MathUtils_subtractExact`、`MathUtils_multiplyExact`
  - `MathUtils_incrementExact`、`MathUtils_decrementExact`、`MathUtils_negateExact`、`MathUtils_toIntExact`

生成的 `bindings/AndroidxMathThinBinding.kt` 在 `object AndroidxMathThinBinding` 上同时提供：
- 扁平 `@JvmStatic fun MathUtils_clamp(...)` 直接入口
- 嵌套 `object MathUtils { @JvmStatic fun clamp(...) }` 命名空间入口

全程零反射（无 `Class.forName` / `getDeclaredMethod`），可直接在 Android Gradle 模块中以 `kotlinc -Werror` 零警告通过编译。

## 2. 在 `e26` 配对工程中中文直调与跨端回退

在 [`src/主页面.win.ez`](src/主页面.win.ez) 中声明外部库清单，并在条件编译块中按平台分流：

```e
.引用外部库 安卓数学库, “../bindings/androidx_math.ebind.json”

.子程序 执行外部限幅计算
#如果 平台 ＝ 安卓
    限幅结果 ＝ 安卓数学库.MathUtils_clamp (原始输入值, 限幅下界, 限幅上界)
    浮点限幅结果 ＝ 安卓数学库.MathUtils_clamp (浮点原始值, 0.0, 100.0)
#否则
    限幅结果 ＝ EMath.夹紧 (原始输入值, 限幅下界, 限幅上界)
    浮点限幅结果 ＝ EMath.夹紧 (浮点原始值, 0.0, 100.0)
#结束如果
```

界面结构写在同名配对的 [`src/主页面.ui.ez`](src/主页面.ui.ez) 中，采用与 Win32 / AlGUI 完全一致的 `e26` 大括号语法（`@后端: mobile` + `页面 主页面 { ... }`），展示了：
- Pulsr 液态玻璃呼吸光晕评分头图、香槟洞察卡、液态玻璃卡片与进度条
- 跨端运行时权限自检：`E权限.取权限状态摘要(“相机”)`
- 原生交互反馈组件：`确认弹窗` 与 `顶部轻提示`

## 3. 使用 `openeasy-mobilec` 检查与双端编译

```powershell
# 查看 e26 工程元数据
openeasy-mobilec inspect mobile_rt/examples/外部库直调演示/外部库直调演示.eproj

# 双端静态检查（Android + HarmonyOS NEXT）
openeasy-mobilec check mobile_rt/examples/外部库直调演示/外部库直调演示.eproj --target both

# 双端原生代码发射
openeasy-mobilec compile mobile_rt/examples/外部库直调演示/外部库直调演示.eproj `
  --target both `
  --out-android <android_out_dir> `
  --out-harmony <harmony_out_dir>
```

> 在 Android 模块编译时，将 `bindings/AndroidxMathThinBinding.kt` 放入模块的 Kotlin 源码目录（`com/openeasy/mobile/bindings/`），即可与 `GeneratedMobileApp.kt` 一起由 Gradle 零反射原生编译。
