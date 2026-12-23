# 导入普通 JAR 静态方法

用 `openeasy-scan.jar` 列出普通 JAR 公开静态方法并生成带注解的包装源码，原 JAR 通过 `--dep` 随应用打包。

## 用法

在发行包 `bin` 目录执行（需 JDK 17+）：

```powershell
$edk = '.\tools\java-edk'
$scan = "$edk\openeasy-scan.jar"
$jar = '.\barcode\core-3.4.1.jar'

# 1. 列出公开静态方法签名
java -jar $scan --list $jar com.google.zxing.oned.UPCEReader

# 2. 生成包装源文件（不会覆盖已有文件；支持传入多个 '类#方法(参数)=中文名'）
java -jar $scan --wrap $jar .\barcode\Barcode.java barcode_tools 条码转换 `
    'com.google.zxing.oned.UPCEReader#convertUPCEtoUPCA(String)=展开商品条码'

# 3. 编译包装类并安装（原 JAR 经 --dep 传入；需要传递依赖时可用 --maven，许可放 --licenses）
javac -encoding UTF-8 -parameters --release 8 -proc:none `
    -cp "$edk\openeasy-edk.jar;$jar" -d .\barcode\classes .\barcode\Barcode.java
jar cf .\barcode\barcode_tools.jar -C .\barcode\classes .
& "$edk\easy_java_edk.exe" .\barcode\barcode_tools.jar --dep $jar
```

生成文件按输入顺序从 0 分配槽号并生成 GUID，请纳入版本管理并在原文件中追加新命令。声明 `throws` 的方法会自动附加 `fallible = true`，也可手工补充参数校验和说明；重复安装前请清理输出目录中废弃的 `.class`。

## 支持范围

- `--list` 通过 javac 符号表读取（不执行目标类静态初始化），仅列出该公开类自身声明的公开静态方法；嵌套类使用二进制名（如 `'example.Outer$Inner'`）。
- 支持 `boolean`、`int`、`long`、`float`、`double`、`String`、`byte[]` 与 `void`；泛型、实例方法及其他对象参数需自行编写包装类。Kotlin 需导出为 JVM 静态方法。
