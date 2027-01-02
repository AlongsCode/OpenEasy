# 参与开发（Contributing）

感谢你关注 **OpenEasy** 和 **易镜（EasyLens）**。无论你是来修一个小 Bug、补充支持库，还是参与编译器和 IDE 开发，动手前可以先花两分钟看下这份约定，能省掉不少返工。

---

## 分支策略与 PR 流程

仓库采用 **双主干（`main` + `develop`）** 模式：

| 分支 | 用途 | 合并方式 |
| --- | --- | --- |
| `main` | 稳定发布分支，始终保持可构建、可发版状态 | 仅在发版时从 `develop` 合入并打 `v0.x.x` 标签，不直接接收日常功能提交 |
| `develop` | 日常开发集成分支 | **所有日常 PR 的默认目标分支**，通过本地验证和 Review 后合入 |

**无论是仓库共同开发者，还是通过 Fork 参与的外部贡献者，日常功能、修复和文档 PR 一律先提向 `develop` 分支。** 只有已发布版本出现紧急线上问题时，才从 `main` 拉出 `hotfix/*` 分支，修完后同步合回 `main` 和 `develop`。

### 外部贡献者（Fork 流程）

```bash
# 1. Fork 本仓库后克隆到本地（ide_algui/algui/ 已通过 git subtree 直接合入，无需 --recursive）
git clone https://github.com/<你的用户名>/OpenEasy.git
cd OpenEasy

# 2. 添加上游仓库并同步 develop
git remote add upstream https://github.com/AlongsCode/OpenEasy.git
git fetch upstream
git checkout -b feat/你的改动名 upstream/develop

# 3. 修改代码、跑完相关测试并提交
git add <改动的文件>
git commit -m "fix(ide): 修复多窗体下 .ui.ez 侧栏未挂载的问题"

# 4. 推到自己的 Fork，在 GitHub 上提 PR 到 AlongsCode/OpenEasy 的 develop 分支
git push -u origin feat/你的改动名
```

如果 `upstream/develop` 期间有新提交，提 PR 前建议先变基整理一下冲突：

```bash
git fetch upstream
git rebase upstream/develop
```

### 仓库共同开发者

拥有写权限的协作者同样不要直接向 `main` 推送，日常改动也建议从 `develop` 切出短期分支（如 `feat/xxx`、`fix/xxx`、`docs/xxx`），通过 PR 合入 `develop`：

```bash
git checkout develop
git pull origin develop
git checkout -b fix/xxx
# 开发、测试、提交
git push -u origin fix/xxx
# 在 GitHub 上创建 PR：fix/xxx -> develop
```

---

## 开发环境与局部构建

完整环境依赖和全量构建命令见 [README.md](README.md#从源码构建)。日常开发不需要每次都全量重编，按改动模块跑局部构建即可：

### 1. 只改易镜 IDE（`ide_algui/`）

在 **x64 Native Tools Command Prompt for VS**（或已加载 `vcvars64.bat` 的终端）中：

```powershell
# 首次配置（只需要跑一次）
cmake -S ide_algui -B ide_algui/build-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release

# 日常增量编译 IDE 与核心自测
cmake --build ide_algui/build-x64 --target easy_ide_algui easy_ide_core_test

# 运行 IDE 单元测试
.\ide_algui\build-x64\easy_ide_core_test.exe
```

### 2. 只改编译器或前端（`easycl/`、`eobjparse/`、`easy_lang/`、`easy_libmeta/`）

```powershell
.\scripts\sync-bin.ps1 -BuildEasycl
```

### 3. 只改 ERT 核心运行时（`ert/`）

```powershell
# Windows x64
.\ert\build.ps1 -Ert -Target x86_64-pc-windows-msvc

# Windows x86
.\ert\build.ps1 -Ert -Target i686-pc-windows-msvc
```

### 4. 修改或新增支持库（`thirdrt/`）

- 仓库内置支持库统一放在 `thirdrt/<库名>/`，并在 [scripts/thirdrt.json](scripts/thirdrt.json) 里登记；开发方式参考 [edk/README.md](edk/README.md)（C++23）、[edk/rust/README.md](edk/rust/README.md)（Rust）、[edk/java/README.md](edk/java/README.md)（Java/Kotlin）或 [edk/easy/README.md](edk/easy/README.md)（纯 Easy 易语言）。
- 单独编译指定库（在对应位宽的 VS 开发者终端中运行）：

```powershell
.\scripts\build-thirdrt.ps1 -Platform win64 -Libraries BmpOperate,mvision
.\scripts\sync-bin.ps1
```

- 如果你想开发独立的第三方支持库供大家通过包管理器安装，也可以单独建库并使用 `edk/` 下的 `fne-scaffold` 生成工程（或基于 `edk/easy/` 编写纯 Easy 支持库），再向发布索引提交收录申请。

### 5. 只改移动端原生运行时（`mobile_rt/`，实验性）

移动端原生编译链（Android Jetpack Compose / HarmonyOS ArkUI + Rust `MiniERT`）与桌面 `easycl`/`ert` 解耦，详见 [docs/移动原生开发手册.md](docs/移动原生开发手册.md) 与 [docs/移动支持库SDK开发指南.md](docs/移动支持库SDK开发指南.md)：

```powershell
# 构建 openeasy-mobilec / openeasy-bindgen release 工具并同步到 bin/
.\scripts\sync-bin.ps1 -BuildMobileTools

# 运行移动端编译器 / 绑定生成器 / MiniERT Rust 单元测试
cargo test --manifest-path mobile_rt/compiler/Cargo.toml
cargo test --manifest-path mobile_rt/bindgen/Cargo.toml
cargo test --manifest-path mobile_rt/miniert/Cargo.toml
```

---

## 目录边界与注意事项

这几个地方容易踩坑，改代码前留意一下：

1. **改动 `edk/` 的 SDK 或 ABI**  
   C++ 侧的 `edk/include/edk/abi.hpp`、Rust 侧的 `edk/rust/crates/edk-abi/src/lib.rs`、纯 Easy 侧的 `edk/easy/src/edk_abi_consts.const.ez` / `edk/easy/src/edk_abi_types.type.ez` 以及移动端 `mobile_rt/miniert/` 需要保持结构体字节布局与常量定义一致。改完 `edk/` 后请运行 `.\scripts\sync-edk.ps1` 同步脚手架模板，不要只改生成目录里的副本。
2. **改动 `ide_algui/algui/`（上游界面库）**  
   `ide_algui/algui/` 是上游 [AlGUI](https://github.com/AlongsCode/AlGUI) 通过 **git subtree** 直接合入并跟踪在本仓库的通用 GUI 引擎代码（不存在 `.gitmodules`）。易镜 IDE 自己的功能请写在 `ide_algui/app/` 或 `ide_algui/fne_bridge/`；不要把 IDE 专属逻辑写进 `ide_algui/algui/`。如果确实要改 AlGUI 通用能力，请保持与上游接口一致，便于后续通过 `git subtree` 同步。
3. **关于 `mobile_rt/`（实验性移动原生链）**  
   `mobile_rt/spec/` 中的规范定义需与 `mobile_rt/compiler/`、`mobile_rt/sdk/` 及移动端运行时保持同步；改动移动原生链时请勿影响桌面 `easycl`/`ert` 默认构建。
4. **关于 `ToBeDel/`（旧版 `krnln.fne`）**  
   仅用于 `tools/easy_migrate/` 迁移老 `.e` 工程，ERT 运行时、正常编译流程和新建工程都不要依赖它。
5. **不要提交本地产物和敏感信息**  
   `bin/`、`dist/`、`build*/`、`target/`、`out*/`、本地准备的 `/tools/linux-x64-glibc-sysroot/`（已通过 `.gitignore` 忽略，准备方式见 [scripts/linux-gui-sysroot.sh](scripts/linux-gui-sysroot.sh)）或第三方闭源二进制文件、以及任何本地测试用的 API Key / Token 都不要提交进仓库。
6. **保持改动聚焦、代码好读**  
   一个 PR 尽量只做一件事，少把无关格式化混进功能改动里；注释写清意图或边界条件就行，不用给显而易见的代码堆长篇大论。

---

## 提 PR 前的自检

根据你改动的范围，跑一遍对应的检查：

```powershell
# 改了 ide_algui/
.\ide_algui\build-x64\easy_ide_core_test.exe

# 改了 edk/
.\scripts\sync-edk.ps1 -CheckOnly

# 改了 easycl/、ert/ 或 thirdrt/
.\scripts\sync-bin.ps1
python -X utf8 scripts/verify_release.py bin
python -X utf8 scripts/test_semantics.py --bin bin --desktop-only
```

涉及跨平台或支持库矩阵变更时，按本地环境跑一下：

```powershell
python -X utf8 scripts/test_matrix.py
```

### 提交信息格式建议

采用简洁的 `<类型>(<模块>): <说明>` 格式即可，例如：

- `feat(ide): 多窗体标签页支持 .ui.ez 源码侧栏`
- `fix(easycl): 修复 6 列标准 DLL 命令表解析`
- `refactor(ert): 精简文本编码转换路径`
- `docs: 补充支持库开发与 PR 流程说明`

---

## 许可证与第三方代码

向本仓库提交 PR，即表示你同意所提交的改动按对应目录的开源协议发布（详见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)）：

- `ide_algui/app/`、`ide_algui/fne_bridge/`、`ide_algui/CMakeLists.txt`、`easycl/`、`eobjparse/`、`easy_lang/`、`easy_libmeta/`、`mobile_rt/compiler/`、`mobile_rt/bindgen/`、`mobile_rt/spec/`、`mobile_rt/scripts/`、`tools/`、`scripts/`：**GPL-3.0**
- `ert/`、`thirdrt/`、`mobile_rt/miniert/`、`mobile_rt/edk_bridge/`、`mobile_rt/android/`、`mobile_rt/harmony/`：**MPL-2.0**
- `edk/`（含 C++23 `edk/include/`、Rust `edk/rust/`、Java / Kotlin `edk/java/`、纯 Easy 易语言 `edk/easy/`）、`mobile_rt/sdk/`、`mobile_rt/examples/`：**Apache-2.0**
- `ide_algui/algui/`：**MIT**（上游 AlGUI 仓库，通过 git subtree 合入）

如果 PR 中引入了新的第三方源码依赖，请确认许可证与所在目录兼容，并在根目录 [NOTICE](NOTICE) 中补充版权和协议信息；请勿合入来源不明或存在版权争议的逆向、闭源资源。

遇到拿不准的设计或大改动，可以先开一个 Issue 讨论方向，再开始写代码。
