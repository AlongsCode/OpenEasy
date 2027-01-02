#!/usr/bin/env python3
"""打包面向外部 AI Agent（Claude Code / Cursor / Codex / Antigravity / 通用 Agent）的
OpenEasy / Easy 技能与文档包（含 MCP 配置模板、AGENTS.md、内置与支持库 SKILL.md、
核心语法/并发文档与 5 套中文后端及综合示例工程）。
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import zipfile


REPO_ROOT = pathlib.Path(__file__).resolve().parents[1]

# (目标文件名, 历史兼容源文件名)
DOCS_TO_INCLUDE: tuple[tuple[str, str | None], ...] = (
    ("Easy语言现代语法指南.md", "e26现代新语法指南.md"),
    ("Easy语言语法结构标准.md", "e26语法结构标准.md"),
    ("Easy语言通用属性系统规范.md", "e26通用属性系统规范.md"),
    ("ERT.md", None),
    ("支持库异步接口评估.md", None),
)

LEGACY_SKILL_NAME_MAP: dict[str, str] = {
    "e26-modern-syntax": "easy-modern-syntax",
    "e26-attributes": "easy-attributes",
    "e26-backend-concurrency": "easy-backend-concurrency",
}

EXAMPLE_DIRS = [
    "可观测性演示",
    "对象存储演示",
    "微服务eRPC与消息队列演示",
    "数据库迁移与查询构造器演示",
    "易镜极简知识社区",
]

SKIP_DIR_NAMES = {
    ".easy", ".openeasy_backup", "debug_out", "out", "build", "target",
    "logs", "node_modules", "__pycache__", ".git",
}

SKIP_EXTENSIONS = {
    ".exe", ".dll", ".pdb", ".obj", ".lib", ".a", ".so", ".db", ".db-shm",
    ".db-wal", ".sqlite", ".bak", ".log", ".zip", ".tmp",
}


def read_product_version() -> str:
    header = (REPO_ROOT / "branding" / "product.h").read_text(encoding="utf-8")
    m = re.search(r'#define\s+OE_VERSION\s+"([^"]+)"', header)
    return m.group(1) if m else "0.0.0"


def parse_frontmatter(text: str) -> tuple[str, str]:
    name, desc = "", ""
    lines = text.splitlines()
    if not lines or lines[0].strip() != "---":
        return name, desc
    for line in lines[1:]:
        if line.strip() == "---":
            break
        if ":" not in line:
            continue
        k, v = line.split(":", 1)
        k = k.strip().lower()
        v = v.strip().strip('"').strip("'")
        if k == "name":
            name = v
        elif k == "description":
            desc = v
    return name, desc


def normalize_skill_name(raw_name: str) -> str:
    return LEGACY_SKILL_NAME_MAP.get(raw_name, raw_name)


def write_utf8_no_bom(path: pathlib.Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content.replace("\r\n", "\n").encode("utf-8"))


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def build_external_agents_md(
    version: str,
    builtin_skills: list[tuple[str, str]],
    lib_skills: list[tuple[str, str]],
) -> str:
    lines = [
        f"# OpenEasy 外部 AI Agent 开发说明（v{version}）",
        "",
        "本文件面向 **Claude Code / Cursor / Codex / Antigravity / Cline / 通用 Coding Agent**，帮助你用纯文本编写、检查并跨平台编译 **OpenEasy（Easy 语言）** 程序（涵盖高并发后端服务、RPC 与消息队列服务、命令行工具、桌面与移动端应用）。",
        "",
        "---",
        "",
        "## 一、开发流程（按实核对 API，禁止猜测签名）",
        "",
        "1. **优先接入 `easycl mcp`（无 MCP 时直接使用 `easycl` 命令行）**：",
        "   - 用 `openeasy_doctor`（或 `easycl doctor`）检查本机安装目录、ERT 核心库及 Win32/Win64/Linux/Android 工具链状态；",
        "   - 修改现有工程前，先读 `<工程>.eproj`、`src/*.ez`（二进制 `.e` 工程先调用 `openeasy_outline` / `openeasy_source` / `openeasy_search`）。",
        "2. **先读技能（`skills/*/SKILL.md`），再写代码**：",
        "   - 写代码前按需读取对应技能（若已接入 MCP 可调用 `openeasy_read_skill`，离线直接读本包 `skills/<技能名>/SKILL.md`）；",
        "   - 凡涉及扩展支持库（如 `esql`/`internet`/`Exmlrpc`/`emq`/`es3`/`eobs`/`eonnx`/`redis`/`eproto`/`sqlite3`/`EDataStructure`），**先读 `lib-<库名>` 技能了解资源生命周期与常见注意事项**，具体参数再调用 `openeasy_search_sdk` 核对离线 `lib.meta.json`，**切勿凭记忆猜测方法名或参数顺序**。",
        "3. **直接编辑纯文本 Easy 工程（UTF-8 无 BOM）**：",
        "   - 工程清单：`<工程名>.eproj`（JSONC），`\"standard\": \"easy\"`，`\"libraries\"` 显式声明依赖库（如 `[\"ert\", \"internet\", \"esql\", \"eobs\"]`）；",
        "   - 源码目录 `src/`：`*.ez`（普通程序集）、`*.cls.ez`（类模块）、`*.win.ez` + `*.ui.ez`（窗体）、`globals.global.ez`、`types.type.ez`、`consts.const.ez`、`extern.extern.ez`。",
        "4. **编译检查无误再交付**：",
        "   - 每次修改后运行 `openeasy_check`（或 `easycl check <工程.eproj> --x64`），逐条修复至 **错误 0 / 警告 0**。",
        "5. **编译产物并实际运行测试**：",
        "   - 用 `openeasy_compile`（或 `easycl compile`）编译可执行文件（后端服务建议内置环境变量触发的本地回环自检模式），实际运行验证通过后再交付。",
        "",
        "---",
        "",
        "## 二、核心语法与并发要点",
        "",
        "- **基本语法**：文件首行 `.版本 2`；子程序内严格按 `.参数` → `.局部变量` → 语句体顺序排列；赋值/相等用全角 `＝`，文本常量用全角 `“”`（多行文本用 `#换行符` 拼接，禁止跨行断引号）；数组 **1-based**；流程块严格闭合（`如果真/如果真结束`、`如果/否则/如果结束`、`判断开始/判断/默认/判断结束`、`计次循环首/尾`、`判断循环首/尾`）。",
        "- **纯 UTF-8 运行时**：ERT 及现代支持库原生使用 UTF-8，普通业务无需 GBK 转码；仅调用旧版 Windows ANSI DLL 时声明 `.属性 边界编码, GBK`。",
        "- **声明式路由/RPC/MQ 不可放入类模块**：`@GET/@POST/@中间件/@路由前缀`、`@eRPC服务/@eRPC方法`、`@消费流/@消费队列` **必须放在普通 `.ez` 程序集**，编译器不会扫描类模块（`*.cls.ez`）中的服务注解。",
        "- **无栈协程与结构化并发**：",
        "  - `@异步, 真` 子程序内直接调用异步命令自动非阻塞挂起（不使用已废弃的 `等待 (...)`）；",
        "  - `.并发 ([超时毫秒]) ... .并发结束` 禁止同变量多写、禁止跨行读写依赖、禁止 `参考` 参数、禁止提前 `返回`/`返回错误`/嵌套 `.并发`/`.尝试`；带超时参数时外层须位于 `@可错误, 真` 或 `.尝试/.出错` 内（超时码 `408`）；",
        "  - `HTTP客户端.异步请求响应`、`Exmlrpc.协程连接/调用`、`es3.异步*`、`ONNX会话.异步推理` 为 `Async | Fallible`（出错进入 `.出错` 分支，并发安全）；旧 `HTTP客户端.异步GET/POST` 仅标记 `Async`（不进入 `.出错`，需查询 `取最后状态码 ()`）；",
        "  - `eobs` 的 `置追踪ID` 为 OS 线程本地状态，HTTP/RPC/MQ 处理结束前**必须**调用 `清除追踪ID ()`；`sqlite::memory:` 使用单连接，事务未提交前不可重入连接池。",
        "",
        "---",
        "",
        "## 三、技能索引（按需阅读 `skills/<技能名>/SKILL.md`）",
        "",
        "### 核心通用技能",
    ]
    for name, desc in builtin_skills:
        lines.append(f"- `{name}`（`skills/{name}/SKILL.md`）：{desc}")
    lines += [
        "",
        "### 支持库配套技能（支持库生命周期与常见问题说明）",
    ]
    for name, desc in lib_skills:
        lines.append(f"- `{name}`（`skills/{name}/SKILL.md`）：{desc}")
    lines += [
        "",
        "### 语言参考文档与示例工程（位于本包 `docs/` 与 `examples/`）",
        "- 语法与异步参考文档：`docs/Easy语言现代语法指南.md`、`docs/Easy语言语法结构标准.md`、`docs/Easy语言通用属性系统规范.md`、`docs/ERT.md`、`docs/支持库异步接口评估.md`",
        "- 5 套可直接参考的可编译示例工程：`examples/易镜极简知识社区/`（综合后端示例）、`examples/微服务eRPC与消息队列演示/`、`examples/数据库迁移与查询构造器演示/`、`examples/对象存储演示/`、`examples/可观测性演示/`",
        "",
    ]
    return "\n".join(lines)


def build_readme_md(
    version: str,
    builtin_skills: list[tuple[str, str]],
    lib_skills: list[tuple[str, str]],
) -> str:
    return f"""# OpenEasy 外部 AI Agent 技能与文档包（v{version}）

本资源包将 OpenEasy（Easy 语言）的 **MCP 接入模板、开发说明（`AGENTS.md`）、{len(builtin_skills) + len(lib_skills)} 套按需技能（`skills/`）、语言参考文档（`docs/`）与 5 套后端及综合示例工程（`examples/`）** 整理为纯文本目录，可直接提供给 **Claude Code、Cursor、Codex、Antigravity、Cline / Roo / OpenCode** 等外部 AI Agent，方便外部 Agent 编写、检查并跨平台编译 Easy 语言程序。

---

## 一、推荐接入方式

### 方式 1：MCP + Skills 组合接入（推荐，AI 可自动查询官方支持库元数据、执行编译检查与打包）
1. 复制本包里的 `AGENTS.md` 与 `skills/` 到你的目标工程根目录（或放入对应 Agent 的全局配置目录）：
   - **Claude Code**：`CLAUDE.md`（可直接使用本包 `AGENTS.md`）+ `.claude/skills/<技能名>/SKILL.md`
   - **Cursor**：`.cursor/rules/` 或项目根目录 `AGENTS.md` + `.cursor/skills/<技能名>/SKILL.md`
   - **Codex / Antigravity / OpenCode**：项目根目录 `AGENTS.md` + `skills/<技能名>/SKILL.md`
2. 在你的 Agent MCP 配置里加入 `mcp.example.json` 内容（把路径改为本机 OpenEasy 安装目录，如 `C:/Program Files/EasyMaxCore`）：
   ```json
   {{
     "mcpServers": {{
       "openeasy": {{
         "command": "C:/Program Files/EasyMaxCore/easycl/easycl.exe",
         "args": ["mcp", "--toolchain", "C:/Program Files/EasyMaxCore"]
       }}
     }}
   }}
   ```
3. 随后直接给外部 Agent 下达开发需求即可，例如：
   > “请先阅读 `AGENTS.md`、`skills/easy-modern-syntax/SKILL.md`、`skills/easy-attributes/SKILL.md`、`skills/easy-backend-concurrency/SKILL.md` 和相关 `lib-*` 技能，用 Easy 语言在当前目录写一个支持高并发聚合、SQLite/PostgreSQL 迁移、Redis 限流、Prometheus 监控和本地回环自检的 HTTP 服务，并通过 `openeasy_check` 和 `openeasy_compile` 编译为 Win64/Linux 静态可执行文件。”

### 方式 2：纯命令行 / 离线提供给任意大模型
- 即使宿主 Agent 暂不支持 MCP，只要给它开放终端执行 `easycl check` / `easycl compile`，并把本包放进工作区，Agent 同样可以按 `skills/openeasy-mcp-cli/SKILL.md` 的 CLI 命令完成开发、修复编译错误和运行测试。

---

## 二、包内清单（共 {len(builtin_skills)} 套通用技能 + {len(lib_skills)} 套支持库技能）

- `AGENTS.md`：外部 Agent 开发说明与语法要点索引
- `mcp.example.json`：`easycl mcp` 客户端配置模板
- `skills/`：
  - **核心通用（{len(builtin_skills)} 套）**：{", ".join(f"`{n}`" for n, _ in builtin_skills)}
  - **支持库配套技能（{len(lib_skills)} 套）**：{", ".join(f"`{n}`" for n, _ in lib_skills)}
- `docs/`：5 份语言语法、通用属性、ERT 与异步机制参考文档
- `examples/`：5 套中文可编译后端及综合示例工程（`易镜极简知识社区`、`微服务eRPC与消息队列演示`、`数据库迁移与查询构造器演示`、`对象存储演示`、`可观测性演示`）
"""


def copy_clean_example_dir(src_dir: pathlib.Path, dst_dir: pathlib.Path) -> int:
    count = 0
    for p in sorted(src_dir.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(src_dir)
        if any(part in SKIP_DIR_NAMES for part in rel.parts):
            continue
        if p.suffix.lower() in SKIP_EXTENSIONS:
            continue
        out = dst_dir / rel
        out.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, out)
        count += 1
    return count


def main() -> int:
    ap = argparse.ArgumentParser(description="打包面向外部 AI Agent 的 OpenEasy 技能、MCP 配置与文档包")
    ap.add_argument("--version", default="", help="版本号（默认从 branding/product.h 读取）")
    ap.add_argument("--out-dir", default="dist", help="输出目录（默认 dist）")
    args = ap.parse_args()

    version = args.version.strip() or read_product_version()
    out_root = (REPO_ROOT / args.out_dir).resolve()
    bundle_name = f"OpenEasy-Agent-Skills-v{version}"
    stage_dir = out_root / bundle_name
    zip_path = out_root / f"{bundle_name}.zip"
    sha_path = out_root / f"{bundle_name}.zip.sha256"

    if stage_dir.exists():
        shutil.rmtree(stage_dir)
    stage_dir.mkdir(parents=True, exist_ok=True)

    builtin_skills: list[tuple[str, str]] = []
    seen_builtin: set[str] = set()
    skills_src = REPO_ROOT / "tools" / "ai" / "skills"
    for d in sorted(skills_src.iterdir()):
        md = d / "SKILL.md"
        if not d.is_dir() or not md.is_file():
            continue
        text = md.read_text(encoding="utf-8")
        raw_name, desc = parse_frontmatter(text)
        name = normalize_skill_name(raw_name or d.name)
        if name in seen_builtin:
            continue
        seen_builtin.add(name)
        if raw_name and raw_name != name:
            text = re.sub(rf"(?m)^name:\s*{re.escape(raw_name)}\s*$", f"name: {name}", text, count=1)
        builtin_skills.append((name, desc))
        write_utf8_no_bom(stage_dir / "skills" / name / "SKILL.md", text)

    lib_skills: list[tuple[str, str]] = []
    thirdrt_src = REPO_ROOT / "thirdrt"
    for d in sorted(thirdrt_src.iterdir()):
        md = d / "SKILL.md"
        if not d.is_dir() or not md.is_file():
            continue
        text = md.read_text(encoding="utf-8")
        name, desc = parse_frontmatter(text)
        name = name or f"lib-{d.name}"
        lib_skills.append((name, desc))
        write_utf8_no_bom(stage_dir / "skills" / name / "SKILL.md", text)

    copied_docs = 0
    for doc_name, legacy_name in DOCS_TO_INCLUDE:
        src = REPO_ROOT / "docs" / doc_name
        if not src.is_file() and legacy_name:
            src = REPO_ROOT / "docs" / legacy_name
        if src.is_file():
            write_utf8_no_bom(stage_dir / "docs" / doc_name, src.read_text(encoding="utf-8"))
            copied_docs += 1

    example_files = 0
    for ex in EXAMPLE_DIRS:
        src = REPO_ROOT / "examples" / ex
        if src.is_dir():
            example_files += copy_clean_example_dir(src, stage_dir / "examples" / ex)

    mcp_example = {
        "mcpServers": {
            "openeasy": {
                "command": "C:/Program Files/EasyMaxCore/easycl/easycl.exe",
                "args": ["mcp", "--toolchain", "C:/Program Files/EasyMaxCore"],
            }
        }
    }
    write_utf8_no_bom(stage_dir / "mcp.example.json", json.dumps(mcp_example, ensure_ascii=False, indent=2) + "\n")
    write_utf8_no_bom(stage_dir / "AGENTS.md", build_external_agents_md(version, builtin_skills, lib_skills))
    write_utf8_no_bom(stage_dir / "README.md", build_readme_md(version, builtin_skills, lib_skills))

    if zip_path.exists():
        zip_path.unlink()
    total_files = 0
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for p in sorted(stage_dir.rglob("*")):
            if p.is_file():
                arc = (pathlib.Path(bundle_name) / p.relative_to(stage_dir)).as_posix()
                zf.write(p, arcname=arc)
                total_files += 1

    digest = sha256_file(zip_path)
    write_utf8_no_bom(sha_path, f"{digest}  {zip_path.name}\n")
    print(
        f"OK: {zip_path} ({zip_path.stat().st_size:,} bytes, {total_files} files: "
        f"{len(builtin_skills)} core skills + {len(lib_skills)} lib skills + "
        f"{copied_docs} docs + {example_files} example files)\n"
        f"SHA-256: {digest}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
