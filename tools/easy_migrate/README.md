# easy_migrate

将旧版 `krnln` 易语言工程转换成使用 ERT 的独立副本（`convert`）或 `Easy` 文本工程（`to-ez`），原工程和已有输出均不会被覆盖。

## 常用命令

```powershell
$m = ".\tools\easy_migrate\build-x86\easy_migrate.exe"
$env:EASY_FNE_HOST32 = (Resolve-Path .\ide_algui\build-x86\easy_fne_host32.exe).Path

& $m inspect .\easycl\tests\data\console_return.e
& $m convert .\easycl\tests\data\console_return.e --legacy-dir .\bin\ToBeDel --target-dir .\bin\libs --out .\console-ert.e --report .\console-ert.json
& $m to-ez .\examples\universal_counter.e --target-dir .\bin\libs --report .\universal_counter_ez.json
& $m layout .\easycl\tests\data\component_forms.e --legacy-dir .\bin\ToBeDel --report .\component_forms.layout.json
```

- 目标目录支持规范包布局（`libs/<name>/native/win32/<name>.fne` 与 `libs/<name>/lib.meta.json`）与传统扁平目录；`to-ez` 优先读取离线 `lib.meta.json`，未命中时再按需回退到 `.fne`。
- 转换只迁移 0 号位核心库到 `ert`，Windows 专属类型与命令迁移至末尾追加的 `win32`，其余支持库槽位、GUID 与编号原样保留。
- `to-ez` 省略 `--out` 或以 `.eproj` 结尾时采用同目录 `<stem>.eproj` + `<stem>.src/`；指定新目录时采用 `<目录>/<工程>.eproj` + `src/`、`forms/`、`assets/`。
- 退出码：`0`（`inspected`/`converted`/`draft`）、`1`（`blocked`，查看 `issues`）、`2`（`repair`，含待修复语句或待复核布局）。

## 构建与基础验证

在 MSVC x86 开发环境中执行：

```powershell
chcp 65001 > $null
cmake --fresh -S tools/easy_migrate -B tools/easy_migrate/build-x86 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build tools/easy_migrate/build-x86 --target easy_migrate easy_migrate_test
.\tools\easy_migrate\build-x86\easy_migrate_test.exe --unit-test
python tools/easy_migrate/basic_test.py --legacy-dir bin/ToBeDel --target-dir bin/libs --host ide_algui/build-x86/easy_fne_host32.exe
```
