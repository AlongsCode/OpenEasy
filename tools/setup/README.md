# 易镜 Windows 安装包 (`EasyMaxCoreSetup`)

在 Windows x64 上运行 `EasyMaxCoreSetup.exe`，默认安装到 `%LOCALAPPDATA%\Programs\EasyMaxCore`（静态链接 AlGUI Direct2D，不修改系统 PATH）。安装目录支持空目录全新安装及带发行清单的原地升级（按清单 SHA-256 校验，拒绝覆盖用户修改过的文件）。

## 安装与工具链管理器 (`easy_toolchain.exe`)

- 安装完成后可选择安装 Windows / Linux / Android 编译工具链，也可之后在 IDE 或直接运行 `tools/easy_toolchain.exe` 管理。
- Windows 动态编译与 Linux x64 交叉编译工具链（精简 Clang/LLD 与 glibc 2.28 sysroot）随包内置；Windows 单文件静态编译需 MSVC CRT 与 Windows SDK `.lib`，可通过管理器从微软官方下载至 `tools\sdk\lib\{x86,x64}` 或复用本机 VS。
- Android 构建优先复用本机 JDK 17+ / `ANDROID_HOME` / `ANDROID_NDK_HOME`，缺项时由管理器按 SHA-256 校验拉取（JDK 可优先清华镜像）。

## 构建与验证

```powershell
.\scripts\sync-bin.ps1
.\scripts\build-setup.ps1
python -B -X utf8 scripts/test_setup.py dist/EasyMaxCoreSetup.exe
```

完整发行包从头构建：

```powershell
.\scripts\build-release.ps1 -Destination .\out\new-release -SetupPath .\dist\EasyMaxCoreSetup.exe
```

命令行选项：`EasyMaxCoreSetup.exe --extract <目录>` 无界面解压/升级；`--preview` / `--preview-path` / `--preview-progress` / `--preview-done <PNG>` 导出预览图；`tools\easy_toolchain.exe --check --select windows,linux,android` 输出就绪状态（退出码 0 就绪 / 1 缺项 / 2 出错）。
