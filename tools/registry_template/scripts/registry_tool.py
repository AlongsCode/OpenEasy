#!/usr/bin/env python3
"""OpenEasy-Registry PR 校验（含防盗名/防投毒审计）与 community-index.json 聚合脚本。"""

import argparse
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys
import urllib.parse
import urllib.request

VALID_KINDS = {"source-project", "source-module", "compiled-module", "edk-lib", "ai-skill"}
SHA40_RE = re.compile(r"^[0-9a-fA-F]{40}$")
SHA64_RE = re.compile(r"^[0-9A-F]{64}$")
ID_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,47}$")


def sha256_url(url: str) -> tuple[str, int]:
    req = urllib.request.Request(url, headers={"User-Agent": "OpenEasy-Registry-CI/1.0"})
    h = hashlib.sha256()
    total = 0
    with urllib.request.urlopen(req, timeout=30) as resp:
        while True:
            chunk = resp.read(65536)
            if not chunk:
                break
            h.update(chunk)
            total += len(chunk)
    return h.hexdigest().upper(), total


def parse_repo_owner(repo_url: str) -> str:
    try:
        u = urllib.parse.urlparse(repo_url)
        parts = [p for p in u.path.strip("/").split("/") if p]
        if len(parts) >= 2 and u.netloc.lower() in {"github.com", "gitee.com"}:
            return parts[0]
    except Exception:
        pass
    return ""


def load_git_base_json(rel_posix_path: str, base_ref: str) -> dict | None:
    if not base_ref:
        return None
    try:
        res = subprocess.run(
            ["git", "show", f"{base_ref}:{rel_posix_path}"],
            capture_output=True, text=True, timeout=15,
        )
        if res.returncode == 0 and res.stdout.strip():
            return json.loads(res.stdout)
    except Exception:
        pass
    return None


def validate_manifest(
    path: pathlib.Path,
    pr_author: str = "",
    online_check: bool = False,
    packages_root: pathlib.Path | None = None,
    base_ref: str = "",
) -> list[str]:
    errs: list[str] = []
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except Exception as e:
        return [f"{path}: JSON 解析失败: {e}"]

    pkg_id = str(doc.get("id", ""))
    display = str(doc.get("display", "")).strip()
    kind = str(doc.get("kind", ""))
    owner = str(doc.get("owner", ""))
    repo_url = str(doc.get("repo_url", ""))
    latest = str(doc.get("latest", ""))
    versions = doc.get("versions", [])

    if not ID_RE.match(pkg_id):
        errs.append(f"{path}: 无效 id '{pkg_id}'")
    if kind not in VALID_KINDS:
        errs.append(f"{path}: 无效 kind '{kind}'")
    if not owner:
        errs.append(f"{path}: 缺少 owner")
    if pr_author and owner.lower() != pr_author.lower():
        errs.append(f"{path}: PR 提交者 '{pr_author}' 与清单 owner '{owner}' 不一致（防包名抢注）")
    if not repo_url.startswith("https://"):
        errs.append(f"{path}: repo_url 必须为公开 HTTPS 地址")

    # 1. 文件命名空间强制 <owner>--<id>.json
    expected_stem = f"{re.sub(r'[^a-z0-9_-]+', '-', owner.lower()).strip('-')}--{pkg_id}"
    if owner and pkg_id and path.stem.lower() != expected_stem.lower():
        errs.append(f"{path}: 文件名必须遵循 '<owner>--<id>.json'（期望 '{expected_stem}.json'）")

    # 2. 仓库归属核验：GitHub/Gitee 源仓库 owner 必须与清单 owner 一致，防止冒用他人仓库/身份
    url_owner = parse_repo_owner(repo_url)
    if url_owner and owner and url_owner.lower() != owner.lower():
        errs.append(
            f"{path}: 源仓库所属账号 '{url_owner}' 与提交者 owner '{owner}' 不一致（禁止冒充他人仓库投稿）"
        )

    # 3. 跨开发者防盗名 / 防仿冒检测（同一 id 或同一展示名不允许被不同 owner 重复占用）
    if packages_root and packages_root.is_dir():
        cur_abs = path.resolve()
        for other in packages_root.rglob("*.json"):
            if other.resolve() == cur_abs:
                continue
            try:
                od = json.loads(other.read_text(encoding="utf-8"))
            except Exception:
                continue
            o_owner = str(od.get("owner", ""))
            o_id = str(od.get("id", ""))
            o_disp = str(od.get("display", "")).strip()
            if o_owner and owner and o_owner.lower() != owner.lower():
                if pkg_id and o_id.lower() == pkg_id.lower():
                    errs.append(
                        f"{path}: 包标识 '{pkg_id}' 已被开发者 '{o_owner}' 登记（{other.name}），禁止同名抢注/仿冒"
                    )
                if display and o_disp and o_disp.lower() == display.lower():
                    errs.append(
                        f"{path}: 展示名称 '{display}' 已被开发者 '{o_owner}' 登记（{other.name}），请使用有区分度的名称以防混淆投毒"
                    )

    # 4. 历史绑定不可变审计：已上架包禁止篡改 owner、repo_url 或任何历史版本的 commit/SHA-256
    if base_ref:
        rel_posix = path.as_posix().lstrip("./")
        old_doc = load_git_base_json(rel_posix, base_ref)
        if isinstance(old_doc, dict):
            old_owner = str(old_doc.get("owner", ""))
            old_repo = str(old_doc.get("repo_url", "")).rstrip("/").removesuffix(".git")
            new_repo = repo_url.rstrip("/").removesuffix(".git")
            if old_owner and owner.lower() != old_owner.lower():
                errs.append(f"{path}: 禁止篡改已登记包的 owner（原='{old_owner}' 新='{owner}'）")
            if old_repo and new_repo.lower() != old_repo.lower():
                errs.append(f"{path}: 禁止篡改已登记包的源仓库 repo_url（原='{old_repo}' 新='{new_repo}'），迁仓需由维护者人工核验")
            old_map = {str(v.get("version", "")): v for v in old_doc.get("versions", []) if isinstance(v, dict)}
            new_map = {str(v.get("version", "")): v for v in versions if isinstance(v, dict)}
            for ov, oitem in old_map.items():
                if ov not in new_map:
                    errs.append(f"{path}: 禁止删除历史已审核版本 '{ov}'（如需下架请由维护者标记 yanked）")
                    continue
                nitem = new_map[ov]
                for field in ("commit", "artifact_url", "artifact_sha256", "skill_url", "skill_sha256"):
                    oval = str(oitem.get(field, ""))
                    nval = str(nitem.get(field, ""))
                    if oval and oval.upper() != nval.upper():
                        errs.append(f"{path}: 禁止事后篡改历史版本 '{ov}' 的 {field}（原='{oval}' 新='{nval}'）")

    if not isinstance(versions, list) or not versions:
        errs.append(f"{path}: versions 必须为非空数组")
        return errs

    top = next((v for v in versions if str(v.get("version", "")) == latest), versions[0])
    commit = str(top.get("commit", ""))
    art_url = str(top.get("artifact_url", ""))
    art_sha = str(top.get("artifact_sha256", "")).upper()
    skill_url = str(top.get("skill_url", ""))
    skill_sha = str(top.get("skill_sha256", "")).upper()

    if skill_url and not skill_url.startswith("https://"):
        errs.append(f"{path}: skill_url 必须为 HTTPS 直链")
    if skill_sha and not SHA64_RE.match(skill_sha):
        errs.append(f"{path}: skill_sha256 必须为 64 位大写 SHA-256")
    if online_check and skill_url.startswith("https://") and SHA64_RE.match(skill_sha):
        try:
            got_sk, _ = sha256_url(skill_url)
            if got_sk != skill_sha:
                errs.append(f"{path}: skill_sha256 不匹配！期望={skill_sha} 实际={got_sk}")
        except Exception as e:
            errs.append(f"{path}: 无法拉取 skill_url 做哈希校验: {e}")

    if kind == "compiled-module":
        if not art_url.startswith("https://"):
            errs.append(f"{path}: 成品模块必须提供 HTTPS artifact_url")
        if not SHA64_RE.match(art_sha):
            errs.append(f"{path}: 成品模块必须提供 64 位大写 SHA-256")
        if online_check and art_url.startswith("https://") and SHA64_RE.match(art_sha):
            try:
                got_sha, _ = sha256_url(art_url)
                if got_sha != art_sha:
                    errs.append(f"{path}: artifact_sha256 不匹配！期望={art_sha} 实际={got_sha}")
            except Exception as e:
                errs.append(f"{path}: 无法拉取 artifact_url 做哈希校验: {e}")
    elif kind == "ai-skill":
        if not skill_url.startswith("https://") and not SHA40_RE.match(commit):
            errs.append(f"{path}: AI 技能包必须提供 HTTPS skill_url 或锁定 40 位 Git Commit SHA")
    else:
        if not SHA40_RE.match(commit):
            errs.append(f"{path}: 源码投稿必须锁定完整 40 位 Git Commit SHA，当前='{commit}'")
        if online_check and repo_url.startswith("https://") and SHA40_RE.match(commit):
            res = subprocess.run(
                ["git", "ls-remote", repo_url],
                capture_output=True, text=True, timeout=30,
                env={**os.environ, "GIT_TERMINAL_PROMPT": "0"},
            )
            if res.returncode != 0:
                errs.append(f"{path}: 无法匿名访问公开源仓库 {repo_url}: {res.stderr.strip()}")
    return errs


def build_index(root: pathlib.Path, out_path: pathlib.Path) -> int:
    pkg_dir = root / "packages"
    entries = []
    for p in sorted(pkg_dir.rglob("*.json")):
        doc = json.loads(p.read_text(encoding="utf-8"))
        if doc.get("yanked", False):
            continue
        versions = doc.get("versions", [])
        latest_ver = str(doc.get("latest", ""))
        top = next((v for v in versions if str(v.get("version", "")) == latest_ver), versions[0] if versions else {})
        entries.append({
            "id": doc.get("id", ""),
            "display": doc.get("display", doc.get("id", "")),
            "kind": doc.get("kind", "source-project"),
            "version": top.get("version", latest_ver),
            "owner": doc.get("owner", ""),
            "author": doc.get("author", doc.get("owner", "")),
            "license": doc.get("license", "MIT"),
            "category": doc.get("category", "通用"),
            "description": doc.get("description", ""),
            "repo_url": doc.get("repo_url", ""),
            "host": doc.get("host", "github"),
            "commit": top.get("commit", ""),
            "entry": top.get("entry", ""),
            "artifact_url": top.get("artifact_url", ""),
            "mirror_url": top.get("mirror_url", ""),
            "artifact_sha256": top.get("artifact_sha256", ""),
            "artifact_size": top.get("artifact_size", 0),
            "skill_url": top.get("skill_url", ""),
            "skill_sha256": top.get("skill_sha256", ""),
            "updated_at": doc.get("updated_at", top.get("date", "")),
            "yanked": False,
        })
    index_doc = {
        "schema": 1,
        "registry": "AlongsCode/OpenEasy-Registry",
        "count": len(entries),
        "packages": entries,
    }
    out_path.write_text(json.dumps(index_doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"已生成社区索引 {out_path}（共 {len(entries)} 个包）")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    v = sub.add_parser("verify")
    v.add_argument("files", nargs="+")
    v.add_argument("--pr-author", default="")
    v.add_argument("--packages-root", default="")
    v.add_argument("--base-ref", default="")
    v.add_argument("--online", action="store_true")
    b = sub.add_parser("build-index")
    b.add_argument("--root", default=".")
    b.add_argument("--out", default="community-index.json")
    args = ap.parse_args()

    if args.cmd == "verify":
        pkg_root = pathlib.Path(args.packages_root) if args.packages_root else None
        all_errs: list[str] = []
        for f in args.files:
            p = pathlib.Path(f)
            if p.is_file() and p.suffix == ".json":
                all_errs.extend(
                    validate_manifest(
                        p,
                        pr_author=args.pr_author,
                        online_check=args.online,
                        packages_root=pkg_root,
                        base_ref=args.base_ref,
                    )
                )
        if all_errs:
            for e in all_errs:
                print("ERROR:", e, file=sys.stderr)
            return 1
        print(f"PASS: 已校验 {len(args.files)} 个清单文件")
        return 0
    return build_index(pathlib.Path(args.root), pathlib.Path(args.out))


if __name__ == "__main__":
    sys.exit(main())
