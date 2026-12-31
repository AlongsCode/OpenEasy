# OpenEasy 社区包管理注册表（`OpenEasy-Registry`）

本仓库用于托管 OpenEasy / 易镜（EasyLens）社区开源工程、易模块（源码 & 成品 `.ec`）与第三方 EDK 支持库的审核清单与聚合索引（`community-index.json`）。

## 安全与防篡改原则

1. **一包一清单，零 PR 冲突**：所有投稿放在 `packages/<projects|modules|libs>/<owner>--<id>.json`。
2. **命名空间归属防抢注**：修改已有清单时，PR 提交者必须与清单中的 `owner` 一致（或由维护者操作）。
3. **不可变指纹锁死**：
   - **开源源码工程 / 源码模块**：锁死 40 位 `commit` SHA；用户在 IDE 拉取时强制检出该已审核 commit，防止开发者审核后强推篡改 `main`。
   - **成品模块（`.ec`）**：锁死 `artifact_url` + 64 位大写 `artifact_sha256`；IDE 下载后强校验 SHA-256，不匹配直接拒收删除。
4. **后续版本更新**：在易镜 IDE 再次点击「提交包审核…」填写新版本号（如 `1.1.0`），IDE 会自动合并历史 `versions[]` 并发起更新 PR，过审合并后自动更新 `community-index.json`。
5. **零官方密钥泄露**：开发者投稿仅使用自己的 GitHub / Gitee 个人令牌（本机 DPAPI 加密）自动 Fork 并提 PR；普通用户拉取公开包无需任何登录凭证。
6. **防源仓库删除断链（可选归档）**：合并 PR 时可由 GitHub Actions 自动拉取已校验文件归档为本仓库 Release 资产并写入 `mirror_url`，彻底杜绝个人仓库删库/改名 404。
