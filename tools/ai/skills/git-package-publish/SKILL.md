---
name: git-package-publish
description: 易镜（EasyLens）模块与工程的 Gitee/GitHub 建仓、提交同步、冲突解决、AI 技能 SKILL.md 编写与社区包管理（OpenEasy-Registry）一键提 PR 投稿规范。
---

# 易镜模块发布与社区包管理投稿技能（git-package-publish）

当用户希望把自己的现代易语言文本工程（`standard: "easy"`）、开源模块、成品 `.ec` 模块或独立 AI 技能发布到 **Gitee / GitHub** 并提交到 **OpenEasy 社区包管理审核**，或者需要**为自己的模块自动生成配套 `SKILL.md` 与包管理清单 JSON** 时，必须遵循本规范。

---

## 一、快速引导清单（Gitee / GitHub → 包管理审核）

1. **工程格式**：优先确保工程已转为 Easy 纯文本目录（`*.eproj` + `src/*.ez`），并在根目录包含 `.gitignore`。
2. **托管账号与令牌权限**：
   - 在易镜左侧 **版本控制 → 账号** 绑定令牌：
     - **Gitee（码云）** 必须勾选 **`user_info`**、**`projects`**、**`pull_requests`**；
     - **GitHub** 必须勾选 **`repo`**（或 `public_repo`）与 **`read:user`**。
   - 令牌由 Windows DPAPI 本机加密保存，绝不能把明文 Token 写入 `.git/config`、源码或配置文件。
3. **建仓与首次推送**：
   - 在易镜 **版本控制** 面板点击 **`一键发布到 GitHub / Gitee…`**（或已建本地仓时点 **`发布仓库…`**）；
   - **关键**：要投稿包管理审核，必须**取消勾选私有仓库**（源仓库必须公开匿名可读）。
4. **日常提交与冲突解决**：
   - 修改后点 **`提交 (Commit)`** → **`推送`** / **`同步`**；
   - 冲突时通过顶部冲突条（`全用本地` / `全用远程` / `中止合并`）或双击 Diff 视图解决并标记暂存。
5. **一键提交包管理审核 PR**：
   - 确保最新修改已提交并推送到远端公开仓；
   - 点击 **`提交包审核…`**（或包管理 → 社区工程与模块 → **`投稿我的仓库 / 模块…`**）；
   - 成品 `.ec` 须点击 **`选本地.ec算Hash`** 锁定 64 位大写 SHA-256 与 HTTPS 直链；
   - 如附带 `SKILL.md`，在 `AI 技能` 栏点 **`选 SKILL.md`** 绑定不可变 raw 链接与 SHA-256；
   - 点击 **`自动提交 PR 审核`**，IDE 自动完成 Fork → 同步上游主干 → 建分支 → 合并多版本清单 JSON → 创建审核 PR。

---

## 二、为开发者模块自动生成 `SKILL.md` 的规范

当用户要求“给我的模块写一份 AI Skill / `SKILL.md`”时：
1. 先用 `get_project_overview` / `read_assembly` / `openeasy_outline` / `openeasy_source` 完整扫描模块的**真实公开子程序、公开类方法、自定义数据类型、常量、依赖支持库**，**严禁臆造任何未定义的命令或参数**。
2. 在模块工程根目录生成 `SKILL.md`，必须包含 YAML Frontmatter 与以下 4 节：
   ```markdown
   ---
   name: mod-<英文小写包标识>
   description: 一句话精准说明模块核心能力与适用场景。
   ---

   # <模块中文名>（<包标识>）使用规范

   ## 1. 引入方式与依赖支持库
   ## 2. 公开命令 / 类方法速查表（精确参数名、类型、可空/参考/数组修饰、返回值）
   ## 3. 可直接编译通过的最小调用示例（严格符合易语言 2.0 语法）
   ## 4. 常见避坑与边界条件（编码、空值、线程安全、资源释放）
   ```
3. 提醒用户将 `SKILL.md` 一并提交并推送到公开仓库，投稿时填入 `AI 技能`（`skill_url`）；这样其他用户通过易镜包管理安装该模块时，IDE 会自动把 `SKILL.md` 安装到用户技能目录并即时重载，AI 助手立即可用。

---

## 三、社区包管理清单 Schema（`packages/<分类>/<owner>--<id>.json`）

| `kind` 值 | 目录 | 必需安全凭据 |
|---|---|---|
| `source-project` | `packages/projects/` | 公开 `repo_url` + 40 位 `commit` |
| `source-module` | `packages/modules/` | 公开 `repo_url` + 40 位 `commit` |
| `compiled-module` | `packages/modules/` | 公开 `repo_url` + HTTPS `artifact_url` + 64 位大写 `artifact_sha256` |
| `edk-lib` | `packages/libs/` | 公开 `repo_url` + 40 位 `commit` |
| `ai-skill` | `packages/skills/` | 公开 `repo_url` + HTTPS `skill_url`（或 40 位 `commit`）+ 可选 `skill_sha256` |

### 防投毒与防盗名硬性规则（PR 自动审计）
- 文件名必须严格为 `<owner>--<id>.json`；
- `PR 提交者账号`、`清单 owner`、`源仓库 URL 所属账号` 三者必须一致；
- 跨开发者禁止注册相同 `id` 或完全相同的中文展示名 `display`；
- 已发布包升级新版本时，禁止改动 `owner`、`repo_url`，且禁止删改任何历史已发布版本的 `commit` / `artifact_sha256` / `skill_sha256`（只允许在 `versions[]` 顶部追加新版本号并更新 `latest`）。
