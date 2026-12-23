# Java / Kotlin Android 支持库（Java EDK）

Java EDK 扫描 JAR / AAR 中的注解，将静态方法导出为易语言命令、将 `@易类型` 类导出为对象类型（含属性与事件），供 Android 目标调用。

- 导入现有普通 JAR 静态方法：[JAR导入.md](JAR导入.md)
- 将易语言 DLL 工程导出为 AAR 供 Android 调用：[导出AAR.md](导出AAR.md)

## 示例与打包

发行包 `bin` 目录内置示例（需 JDK 17、Android SDK、NDK；设置 `ANDROID_HOME`、`ANDROID_NDK_HOME`）：

- `examples/安卓-Java与Kotlin.e`（源码 `tools/java-edk/example`）：Java + Kotlin 混编内存监视器，演示对象属性与事件。
- `examples/安卓-相机与扫码.e`（源码 `tools/java-edk/media-example`）：拍照、选图、扫码、对象数组与 `@易命令(fallible = true)` 异常传递。
- `examples/安卓-二维码生成.e`（源码 `tools/java-edk/qr-example`）：Maven 第三方 AAR（ZXing）。
- `examples/安卓-离线名片.e`（源码 `tools/java-edk/proto-example`）：Gradle Protobuf 插件。

```powershell
.\tools\easy_android.exe --project ".\examples\安卓-Java与Kotlin.e" --abi x86_64 -o .\demo.apk
# ARM64 使用 --abi arm64-v8a
```

## 编写与安装支持库

一个 JAR 中仅在一个类上标注 `@易支持库`，命令可分散在多个公开类中：

```java
package example.cache;

import android.content.Context;
import org.alongscode.edk.*;

@易支持库(id = "cache_example", guid = "3a4d8740b8504af491f86c95ba5c417a",
        name = "缓存目录示例库", major = 1, minor = 0)
public final class Cache {
    @易命令(slot = 0, name = "取安卓缓存目录", description = "返回应用缓存目录路径。")
    public static String path(@应用上下文 Context context) {
        return context.getCacheDir().getAbsolutePath();
    }
}
```

编译并安装（`openeasy-edk.jar` 与 `android.jar` 仅作编译期依赖）：

```powershell
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "$env:LOCALAPPDATA\Android\Sdk" }
$api = ".\tools\java-edk\openeasy-edk.jar"
javac -encoding UTF-8 -parameters --release 8 -cp "$api;$sdk\platforms\android-28\android.jar" -d .\classes .\Cache.java
jar cf .\cache_example.jar -C .\classes .
.\tools\java-edk\easy_java_edk.exe .\cache_example.jar
```

单独校验 JAR 元数据（不执行静态初始化）：

```powershell
java -jar .\tools\java-edk\openeasy-scan.jar .\cache_example.jar .\manifest.json
```

## 导出对象、属性、事件与异常

```java
@易类型(slot = 0, name = "内存监视器")
public final class MemoryMonitor implements AutoCloseable {
    public interface Listener {
        void sampled(@易参数(name = "可用内存") int available, @易参数(name = "总内存") int total);
    }
    @易属性(slot = 0, name = "采样间隔") public synchronized int getInterval() { ... }
    @易属性(slot = 1, name = "采样间隔") public synchronized void setInterval(@易参数(name = "毫秒") int ms) { ... }
    @易事件(slot = 2, name = "内存更新") public synchronized void setListener(Listener value) { ... }
}
```

- **槽号**：类型单独从 0 编号；所有静态/实例命令、属性读写、事件注册共用另一组从 0 连续的槽号。已发布槽号与签名不可变更，新项追加到末尾。
- **生命周期**：实例类需有无参公开构造；赋值共享同一 Java 实例，最后一个引用释放时若实现 `AutoCloseable` 则调用 `close()`。
- **属性**：读方法无业务参数、写方法收单参返回 `void`，共用同一中文名（无写方法则只读）。支持 `int`、`boolean`、`double`、`String`、`byte[]`。
- **事件**：接收单方法公开接口（传 `null` 取消）；无返回值，支持 0–12 个基本类型 / `String` / 同库 `@易类型` 参数。通知由 ERT 投递到 AlGUI 界面线程，更换/取消/释放后队列旧通知自动失效。
- **Kotlin**：属性可用 `@get:易属性` / `@set:易属性`，全局命令放 `object` / `companion object` 并加 `@JvmStatic`。
- **异常传递**：标注 `@易命令(slot = ..., name = "...", fallible = true)` 后，抛出的 Java 异常在易语言端由 `.尝试 / .出错` 或 `@可错误` 捕获（返回值支持基本类型/`String`/`byte[]`/`void`，不含对象/数组/属性）。未标记 `fallible` 时异常返回零/空值并记录到 `adb logcat -s OpenEasy.JNI`。

## AAR、Maven、Gradle 与清单合并

- **本地 AAR / 依赖**：安装器支持 AAR 与 JAR，用可重复的 `--dep <jar|aar>` 添加运行时依赖，用 `--licenses <目录>` 随库打包许可至 APK `assets/java-edk/<id>/licenses/`。重编 Kotlin 示例库时设置 `KOTLIN_HOME`（2.2 级别）并运行 `easy_java_edk.exe build-example <dir>`。
- **Maven 依赖**：安装时传一个或多个 `--maven <group>:<artifact>:<version>[@aar|@jar|@pom]`（内置 Apache Maven Resolver，无需另装 Maven/Gradle）。默认仓库为 Maven Central 与 Google Maven（`--repository` 可替换，忽略 POM 内附加仓库）；本地缓存默认 `%USERPROFILE%\.openeasy\maven\repository`（`--cache` / `--offline`）；`--maven-lock <json>` 锁定坐标与 SHA-256。多库依赖内容一致自动去重，版本冲突报错。
- **接入 Gradle 插件**：安装时用 `--gradle-script <groovy>`（追加到临时模块 `build.gradle`）与可选 `--gradle-sources <dir>`（对应 `src/main`），登记 SHA-256，仅当工程链接该库时启用 Gradle（内置 Wrapper 8.13 + AGP 8.11.1，自动选 API 28–36 最高平台，可用 `--compile-sdk` / `--offline`；中文临时目录异常时设 `EASY_GRADLE_TEMP` 为英文路径）。工程专属配置如 `google-services.json` 通过 `.android.json` 的 `"gradleFiles"` 或 `--gradle-file` 传入，勿打入公共库。
- **清单合并**：调用 Android Manifest Merger，优先级为 `--manifest-overlay`（后传优先） > 宿主 > 主 AAR > 依赖 AAR；支持 `--manifest-placeholder 键=值`（`${applicationId}` 自动提供）与 `tools:replace` / `tools:remove` / `tools:node`。最低 SDK 默认 28。

## 注解、类型映射与宿主接口

| 注解 | 说明 |
| --- | --- |
| `@易支持库` | ASCII `id`、32 位十六进制 `guid`、`name`、`major`/`minor`、可选 `author`/`description`/`permissions` |
| `@易命令` | 公开类需有包名；全局方法 `public static`，实例方法 `public`；可选 `fallible` |
| `@易参数` | 中文 `name`、`description`、`defaultValue`（`int`/`long` 默认值限有符号 32 位范围） |
| `@应用上下文` / `@当前活动` | 注入 `Context` / `Activity`（不出现在易语言形参；勿长期持有 `Activity`） |
| `@主线程` | 在 Android 主线程同步执行短耗时界面操作（3 秒等待超时取消未执行任务，事件注册等待实际结果；勿在主线程反向等待调用线程） |

| Java / Kotlin | 易语言 |
| --- | --- |
| `boolean` / `int` / `long` / `float` / `double` | 逻辑型 / 整数型 / 长整数型 / 小数型 / 双精度小数型 |
| `String` / `byte[]` / `void` | 文本型（UTF-8，含 NUL 请用字节集）/ 字节集 / 无返回值 |
| 同库 `@易类型` / `T[]` | 对应数据类型 / 一维数组 |

`org.alongscode.openeasy.EasyAndroid`（需在主线程调用）提供：`requestPermissions(names, cb)`、`launch(intent, cb)`、`observe(observer)`（返回可 `close()` 的注册对象）、`observeIntent(listener)`（监听后续 Intent，宿主销毁时自动清理）。
