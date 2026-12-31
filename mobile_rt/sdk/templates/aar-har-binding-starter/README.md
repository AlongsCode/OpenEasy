# 外部 `.aar` / `.har` 零反射薄封装模板（`aar-har-binding-starter`）

> **适用目标**：**`安卓原生程序 (实验性)`**（`AndroidApp`，解析 `.aar` / `.jar`） · **`鸿蒙原生程序 (实验性)`**（`HarmonyApp`，解析 `.har` / `.ets` 模块目录） · **`移动跨端原生程序（安卓 / 鸿蒙）(实验性)`**（`MobileApp`）

通过 `openeasy-bindgen` 直接解析第三方 Android `.aar`（JVM 字节码）或 HarmonyOS `.har`/`.ets`（ArkTS 声明），**一键生成零反射、强类型的薄封装**，让你在纯中文 `e26` 工程中静态安全地直接调用海量外部原生生态库。

---

## 一、一键生成绑定产物（`bind.ps1`）

`bind.ps1` 会自动发现 `PATH` 或仓库 `mobile_rt/bindgen/` 中的 `openeasy-bindgen`，并输出 3 个配套文件：
- `<name>.ebind.json`：机器可读绑定清单（遵循 `mobile_rt/spec/ebind_schema.json`）
- `<PascalName>ThinBinding.kt` / `<PascalName>ThinBinding.ets`：零反射原生薄封装源码
- `<name>.e.d.txt`：中文 IDE 补全与接口声明存根

### 1. 绑定 Android 第三方 `.aar`

```powershell
.\bind.ps1 `
  -Mode aar `
  -InputPath path\to\core-1.15.0.aar `
  -Filter androidx.core.math `
  -Package com.example.openeasy.bindings `
  -Name androidx_math `
  -OutDir .\bindings
```

### 2. 绑定 HarmonyOS 第三方 `.har` 或模块目录

```powershell
.\bind.ps1 `
  -Mode har `
  -InputPath path\to\vendor-kit-har `
  -Package "@vendor/kit" `
  -Name vendor_kit `
  -OutDir .\bindings
```

> 可选参数：`-MaxClasses <N>` 限制导出类数量；`-BindgenExe <路径>` 显式指定 `openeasy-bindgen` 可执行文件。

---

## 二、两种标准接入方式（`eproj.externalBindings` 与 `.引用外部库`）

### 方式 A：在 `*.eproj` 中集中声明 `externalBindings`（推荐用于工程级统一管理）

```json
{
  "standard": "e26",
  "name": "示例外部库应用",
  "version": "1.0.0.0",
  "target": "MobileApp",
  "packageName": "com.example.openeasy.bindapp",
  "sourceDir": "src",
  "entry": {
    "source": "src/主页面.win.ez",
    "ui": "src/主页面.ui.ez"
  },
  "externalBindings": [
    {
      "alias": "安卓数学库",
      "manifest": "bindings/androidx_math.ebind.json",
      "platform": "android"
    },
    {
      "alias": "鸿蒙扩展库",
      "manifest": "bindings/vendor_kit.ebind.json",
      "platform": "harmony"
    }
  ]
}
```

### 方式 B：在 `src/主页面.win.ez` 文件头使用 `.引用外部库` 声明

路径相对当前源文件所在目录解析（亦可与 `eproj.externalBindings` 配合使用）：

```e
.版本 2
.程序集 窗口程序集_主页面
.移动程序 示例外部库应用, com.example.openeasy.bindapp
.引用支持库 移动核心
.引用支持库 液态玻璃界面
.引用外部库 安卓数学库, “../bindings/androidx_math.ebind.json”
.引用外部库 鸿蒙扩展库, “../bindings/vendor_kit.ebind.json”

@状态 限幅结果, 整数型, 0

.子程序 执行平台外部调用
.条件判断开始 (安卓)
    限幅结果 ＝ 安卓数学库.MathUtils.clamp (135, 0, 100)
.条件判断 (鸿蒙)
    限幅结果 ＝ 鸿蒙扩展库.MathHelper.clamp (135, 0, 100)
.条件默认
    限幅结果 ＝ EMath.取整 (EMath.夹紧 (135.0, 0.0, 100.0))
.条件判断结束
```

> **编译期平台门禁提醒**：当 `.ebind.json` 标记为 `"platform": "android"` 或 `"platform": "harmony"` 时，调用点必须位于对应平台的 `.条件判断开始 (安卓|鸿蒙)` 或 `#如果 平台 ＝ 安卓|鸿蒙` 块内，否则 `openeasy-mobilec check` 会在编译期拦截并报出精确行号。

---

## 三、编译与原生工程集成

```powershell
# 1. 静态检查并生成原生页面代码
openeasy-mobilec check <你的应用.eproj> --target both
openeasy-mobilec compile <你的应用.eproj> --target both `
  --out-android <android_out> --out-harmony <harmony_out>
```

- **Android Gradle 集成**：将生成的 `bindings/*ThinBinding.kt` 放入模块的 Kotlin 源码目录（与 `-Package` 对应，例如 `src/main/java/com/example/openeasy/bindings/`），并在 `build.gradle.kts` 中保留原 `.aar` 依赖即可零反射原生编译。
- **HarmonyOS OHPM 集成**：将生成的 `bindings/*ThinBinding.ets` 放入 ArkTS 页面同目录（或在 `oh-package.json5` 引入目标 `.har` 包），全程满足严格模式 ArkTS（0 `any`、0 `unknown`、0 `var`）。

完整端到端范例请参考仓库 [`mobile_rt/examples/外部库直调演示/`](../../examples/外部库直调演示/)。
