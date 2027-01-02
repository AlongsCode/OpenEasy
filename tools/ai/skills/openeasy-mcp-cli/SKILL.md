---
name: openeasy-mcp-cli
description: OpenEasy MCP 服务端（easycl mcp）与全系命令行工具链（easycl / easy_pkg / easy_toolchain / easy_migrate / easy_android）接入与自动化开发指南，面向 Cursor / Claude Code / Codex / Antigravity 等外部 AI Agent。
---

# OpenEasy MCP 服务端与 CLI 自动化开发指南

本技能用于指导**外部 AI Agent**（Cursor / Claude Code / Codex / Antigravity / OpenCode 等）通过标准 **stdio MCP** 或命令行直接开发、校验、阅读和跨平台编译 OpenEasy 易语言（`.e` 与现代纯文本 `*.eproj` + `*.ez`，清单 `"standard": "easy"`）工程。

---

## 一、接入 `easycl mcp`（推荐优先使用 MCP）

`easycl.exe mcp` 是原生内置于编译器的标准 **MCP stdio（JSON-RPC 2.0）** 服务端，同时兼容换行分隔 JSON 与 `Content-Length` 双帧协议，零外部运行时依赖。

### 客户端 `mcp.json` 配置示例

将 `<OpenEasy根目录>` 替换为本机实际安装目录（如 `C:/Program Files/EasyMaxCore` 或仓库 `bin` 目录）：

```json
{
  "mcpServers": {
    "openeasy": {
      "command": "<OpenEasy根目录>/easycl/easycl.exe",
      "args": ["mcp", "--toolchain", "<OpenEasy根目录>"]
    }
  }
}
```

> 若 `easycl.exe` 已位于标准 `<OpenEasy根目录>/easycl/easycl.exe` 布局下，可省略 `--toolchain`，服务端会自动向上推导 `libs/` 与 `ai/` 目录。

### 暴露的 10 项 MCP 工具

| MCP 工具名 | 作用 | 关键参数与返回值说明 |
| --- | --- | --- |
| `openeasy_doctor` | 检查安装目录、ERT 核心库与各平台工具链就绪状态 | 无参数；返回 Win32/Win64/Linux/Android 工具链探针 |
| `openeasy_list_libraries` | 列出全部已安装支持库及是否自带避坑 `SKILL.md` | `query?`、`only_with_skill?`；返回 `stem`/`commands`/`types`/`attributes`/`hasSkill`/`skillName` |
| `openeasy_search_sdk` | 离线检索全部 `libs/*/lib.meta.json` | `query`、`kind?`（`all\|command\|method\|type\|control\|constant\|attribute`）、`library?`、`limit?`；命中带技能库时自动附带 `relatedSkills` |
| `openeasy_list_skills` | 列出通用技能（`ai/skills/`）与支持库避坑技能（`libs/*/SKILL.md`） | `library?`、`source?`（`builtin\|library`） |
| `openeasy_read_skill` | 读取完整 `SKILL.md` | `name`（可传完整技能名如 `easy-backend-concurrency` / `lib-esql`，也可直接传支持库短名如 `esql`） |
| `openeasy_outline` | 读取 `.e` 或 `.eproj` 工程结构大纲 | `project`、`merge_modules?`、`json?`（默认 `true`） |
| `openeasy_source` | 导出 `.e` 或 `.eproj` 可读易语言源码 | `project`、`assembly?`、`handler?`、`forms?`、`merge_modules?`、`json?` |
| `openeasy_search` | 全文检索工程源码、注释与声明符号 | `project`、`query`、`merge_modules?`、`json?` |
| `openeasy_check` | 对 `.e` / `.eproj` / 文本工程目录做完整语义与类型校验 | `project`、`target?`（`win32\|win64\|linux-x64\|android-arm64\|android-x64\|android-armv7a`）、`merge_modules?`、`verbose?` |
| `openeasy_compile` | 编译工程为目标产物 | `project`、`output`、`target?`、`static_link?`、`static_lib?`、`debug?` |

---

## 二、外部 Agent 标准五步开发流程（纯文本 Easy 工程）

外部 Agent 无需打开易镜 GUI，直接用自身文件读写工具操作 `*.eproj` + `src/*.ez`：

1. **环境与技能就绪**：
   - 先调 `openeasy_doctor` 确认目标平台（Win64 / Linux x64 / Android）工具链就绪；
   - 按任务类型调用 `openeasy_read_skill` 读取通用技能（`easy-modern-syntax`、`easy-attributes`、`easy-backend-concurrency`、`compile-self-fix`）。
2. **先读支持库技能再查签名（零臆造 API）**：
   - 凡涉及扩展支持库（如 `esql`、`internet`、`Exmlrpc`、`emq`、`es3`、`eobs`、`eonnx`、`redis`、`eproto`、`sqlite3`、`EDataStructure`），先调 `openeasy_read_skill("<库短名>")` 读避坑手册；
   - 细节签名不确定时再调 `openeasy_search_sdk(query, library="<库短名>")` 核对参数顺序与返回类型。
3. **直接编写纯文本 Easy 工程文件**：
   - 根目录创建 `<工程名>.eproj`（JSONC，固定写入 `"standard": "easy"`），`libraries` 中显式列出用到的支持库短名（如 `["ert", "internet", "esql", "eobs"]`）；
   - `src/` 下按职责拆分 `main.ez`、`globals.global.ez`、`types.type.ez`、`consts.const.ez`、`extern.extern.ez` 与业务程序集 `api_*.ez`（**严格 UTF-8 无 BOM**）。
4. **校验归零**：
   - 每次改动后调用 `openeasy_check(project, target="win64")`（或目标平台），对照中文诊断逐条修复直至 **错误 0 / 警告 0**。
5. **编译与运行验证**：
   - 调用 `openeasy_compile` 生成可执行文件（控制台程序建议支持环境变量触发的快速自检模式，如 `SELF_TEST=1`），直接运行二进制验证真实行为与日志输出。

---

## 三、命令行 CLI 速查（无 MCP 时的完整平替）

所有 CLI 均支持 `-h` / `--help` 查看最新 UTF-8 帮助：

```powershell
# 1. 工具链与帮助
easycl --help
easycl help compile
easycl doctor --toolchain <OpenEasy根目录>

# 2. 校验与多目标编译
easycl check <工程.eproj> --x64 --toolchain <OpenEasy根目录>
easycl compile <工程.eproj> -o out/app.exe --x64 --static --toolchain <OpenEasy根目录>
easycl compile <工程.eproj> -o out/app_linux --linux-x64 --static --toolchain <OpenEasy根目录>
easycl compile <工程.eproj> -o out/mylib.lib --x64 --static-lib --toolchain <OpenEasy根目录>

# 3. 工程阅读与格式转换（同时支持 .e 与 .eproj）
easycl outline <工程> --json --toolchain <OpenEasy根目录>
easycl source  <工程> --assembly 主程序集 --toolchain <OpenEasy根目录>
easycl search  <工程> -q "关键字" --json --toolchain <OpenEasy根目录>
easycl export-ez old.e new_proj/ --toolchain <OpenEasy根目录>

# 4. 配套工具
easy_pkg list --json                      # 列出远程官方支持库包
easy_pkg install <库名>                   # 安装扩展支持库（含 lib.meta.json 与 SKILL.md）
easy_toolchain --check --select windows,linux
easy_migrate to-ez legacy.e --out upgraded.eproj --legacy-dir ToBeDel --target-dir libs
easy_android --project app.e --abi arm64-v8a -o app.apk
```

---

## 四、外部 Agent 常见踩坑

1. **`.eproj` 漏写 `libraries`**：代码里用了 `数据库连接池` / `HTTP服务器` 却未在 `.eproj` 的 `"libraries"` 数组加入 `"esql"` / `"internet"`，会直接报未定义类型；写代码前先在 `.eproj` 登记依赖库。
2. **文件编码带 BOM 或全角引号未闭合**：所有 `.ez` / `.eproj` 文件必须保存为 **UTF-8 无 BOM**；文本常量内若含换行不要直接跨行写进双引号，改用 `＋ #换行符 ＋`。
3. **JSON 数组字面量 vs 易语言日期字面量**：在 Easy 源码里传给 `esql` 等库的含中文字符串 JSON 参数数组（如 `“["标题", 100]”`），建议用全角文本引号包成标准 JSON 字符串或通过 `SQL查询构造器.取参数JSON ()` / `JSON` 变量构造，避免 `[...]` 被词法误判为日期时间字面量（错误 26）。
4. **Windows 动态编译依赖运行时 DLL 定位**：若产出物要拷到脱离安装目录的其他机器或容器直接运行，Windows 务必加 `--static`（`--x64 --static`），Linux 一律使用 `--linux-x64 --static`。
