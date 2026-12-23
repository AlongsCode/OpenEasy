# 将易语言动态链接库导出为 Android AAR

无窗口的易语言 DLL 工程可直接编译为 AAR（包含 `AndroidManifest.xml`、`classes.jar`、`jni/<ABI>/liboe_<名>.so`、`proguard.txt`），供 Android Java / Kotlin 代码以原中文名调用。示例见 `examples/安卓-导出计算库.e`。

## 编译与接入

需 JDK 17（`JAVA_HOME`）与 Android NDK（`ANDROID_NDK_HOME`），在发行包 `bin` 目录执行：

```powershell
.\easycl\easycl.exe compile ".\examples\安卓-导出计算库.e" --toolchain . --android-x64 -o .\Calc.aar
# ARM64 设备使用 --android-arm64
```

- 输出文件名决定 Java 类名（须为英文字母开头的有效 Java 标识符，仅含字母/数字/下划线）；目标文件已存在时拒绝覆盖。每次只含单一 ABI，可分目录生成同名 AAR 供构建变体选用。
- 应用 `minSdk ≥ 28`，将 `Calc.aar` 放入 `app/libs` 并在 `build.gradle.kts` 中加入 `implementation(files("libs/Calc.aar"))`。生成的类位于 `org.alongscode.openeasy.lib.<类名>`。

## 类型映射

| 易语言 | Java | Kotlin |
| --- | --- | --- |
| 字节型 / 短整数型 / 整数型 / 长整数型 | `byte` / `short` / `int` / `long` | `Byte` / `Short` / `Int` / `Long` |
| 逻辑型 / 小数型 / 双精度小数型 | `boolean` / `float` / `double` | `Boolean` / `Float` / `Double` |
| 文本型 / 字节集 / 无返回值 | `String` / `byte[]` / `void` | `String` / `ByteArray` / `Unit` |
| 一维数组参数（如整数/文本/自定义类型） | `int[]` / `String[]` / `Calc.商品[]` | `IntArray` / `Array<String>` / `Array<Calc.商品>` |
| 公开自定义数据类型「商品」 | 嵌套类 `Calc.商品` | `Calc.商品` |

- **文本与字节集**：UTF-8 编码；含 `U+0000` 抛 `IllegalArgumentException`（二进制请用字节集）。`byte` 保留原始位模式。文本、字节集与动态数组传 `null` 视为空值。
- **数组与自定义类型**：数组参数在易语言侧保持 1 基下标；需返回数组时将其作为自定义类型成员返回。自定义类型按值深拷贝传递，成员支持公开自定义类型与一维数组（不可循环引用，定长数组长度须严格匹配，实例与数组元素不可为 `null`）。

## 错误与异常

- 声明 `.属性 可错误, 真` 并用 `返回错误` 时，未捕获错误向调用方抛出 `Calc.EasyException`（继承 `RuntimeException`，含 `code`、`getMessage()`、`source`、`callStack`）。
- 数组越界检查始终开启，即使未声明 `@可错误`，越界或支持库经 ERT 报告的运行时错误也会抛出 `Calc.EasyException`（`source` 以 `ERT` 开头）。捕获异常后可继续调用，但出错前的状态写入不会回滚。

```java
try {
    Calc.安全取值(new int[]{2, 5, 8}, 0);
} catch (Calc.EasyException e) {
    // e.code == 400, e.getMessage()
}
```

## 导出与运行限制

- 仅导出普通程序集中同步、按值传参的公开子程序（不支持参考/可空参数、`@异步`、多维数组、重名或 Java 关键字名称）。
- 仅可使用支持 Android 的原生支持库；不支持 AlGUI 宿主、Java EDK 宿主、外部 DLL 命令、异步/并发任务、定时器、RPC、路由回调、调用 `结束` 或替换宿主错误处理器。
- 首次访问生成的类时加载原生库并初始化 ERT，并执行可选的无参同步 `_启动子程序`（返回整数型或空，返回值忽略）。同一库的公开入口在调用线程串行执行，共享程序集状态；勿依赖库卸载回调持久化数据。
