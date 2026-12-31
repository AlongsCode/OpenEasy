#!/usr/bin/env python3
"""从 bin/ 生成增量更新组件包、update-manifest.json 及可选 Ed25519 签名。

发版后将输出目录里的 update-manifest.json、update-manifest.json.sig
与各组件 .zip 直接传到 GitHub Releases 即可，不需要自建服务器。
"""

import argparse
import base64
import datetime
import hashlib
import json
import os
import pathlib
import re
import sys
import zipfile


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def extract_latest_changelog(changelog_path: pathlib.Path) -> tuple[str, str]:
    """取 CHANGELOG.md 顶部第一个版本节的标题与正文。"""
    if not changelog_path.is_file():
        return "", ""
    lines = changelog_path.read_text(encoding="utf-8").splitlines()
    title = ""
    body = []
    in_section = False
    for line in lines:
        if line.startswith("## "):
            if in_section:
                break
            in_section = True
            title = line[3:].strip()
            continue
        if in_section:
            body.append(line)
    return title, "\n".join(body).strip()


def zip_files(base_dir: pathlib.Path, rel_paths: list[str], out_zip: pathlib.Path) -> None:
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for rel in sorted(rel_paths):
            zf.write(base_dir / rel, arcname=rel)


def collect_packages(bin_dir: pathlib.Path) -> dict[str, tuple[str, list[str]]]:
    """按 ide / ide-tools / core / toolchain / examples / 各支持库拆组，日常更新只需下变动的组件。"""
    groups: dict[str, tuple[str, list[str]]] = {}
    core_files: list[str] = []
    ide_files: list[str] = []
    ide_tool_files: list[str] = []
    for p in sorted(bin_dir.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(bin_dir).as_posix()
        if rel in ("Uninstall.exe", "tools/android-ndk.path") or rel.startswith("ToBeDel/"):
            continue
        parts = rel.split("/")
        if parts[0] == "examples":
            if (len(parts) >= 2 and parts[1] in (".easy", ".openeasy_backup", "debug_out", ".gitignore")) or rel.endswith(".bak"):
                continue
        if len(parts) >= 3 and parts[0] == "libs":
            lib_name = parts[1]
            key = f"lib-{lib_name}"
            groups.setdefault(key, (f"支持库: {lib_name}", []))[1].append(rel)
        elif (len(parts) == 2 and parts[0] == "tools") or (
            len(parts) >= 3 and parts[0] == "tools" and parts[1] == "android-host"
        ):
            ide_tool_files.append(rel)
        elif parts[0] in ("tools", "sysroot"):
            groups.setdefault("toolchain", ("工具链与系统库 (clang/lld/sysroot)", []))[1].append(rel)
        elif parts[0] == "examples":
            groups.setdefault("examples", ("示例工程", []))[1].append(rel)
        elif rel == "icudtl.dat":
            groups.setdefault("icu", ("ICU 国际字符数据", []))[1].append(rel)
        elif rel in ("EasyLens", "libalgui.so"):
            groups.setdefault("linux-ide", ("Linux 宿主 IDE 二进制", []))[1].append(rel)
        elif rel in ("EasyLens.exe", "CHANGELOG.md", "ert-manifest.json") or parts[0] == "ai":
            ide_files.append(rel)
        else:
            core_files.append(rel)
    if ide_files:
        groups["ide"] = ("易镜 IDE 主程序与更新日志", ide_files)
    if ide_tool_files:
        groups["ide-tools"] = ("工具链管理器与支持库包管理器", ide_tool_files)
    if core_files:
        groups["core"] = ("编译器与核心组件", core_files)
    return groups


def sign_ed25519(data: bytes, key_path: pathlib.Path) -> str:
    try:
        from cryptography.hazmat.primitives.serialization import load_pem_private_key
    except ImportError as e:
        raise RuntimeError("签名需要安装 cryptography：pip install cryptography") from e
    key = load_pem_private_key(key_path.read_bytes(), password=None)
    sig = key.sign(data)
    return base64.b64encode(sig).decode("ascii")


def generate_keypair(out_dir: pathlib.Path) -> None:
    try:
        from cryptography.hazmat.primitives import serialization
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    except ImportError as e:
        raise RuntimeError("生成密钥需要安装 cryptography：pip install cryptography") from e
    out_dir.mkdir(parents=True, exist_ok=True)
    priv = Ed25519PrivateKey.generate()
    pub = priv.public_key()
    priv_pem = priv.private_bytes(
        serialization.Encoding.PEM,
        serialization.PrivateFormat.PKCS8,
        serialization.NoEncryption(),
    )
    pub_raw = pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    priv_file = out_dir / "release-ed25519.pem"
    pub_file = out_dir / "release-ed25519.pub.hex"
    priv_file.write_bytes(priv_pem)
    pub_file.write_text(pub_raw.hex() + "\n", encoding="ascii")
    print(f"私钥已写入（妥善保管，勿提交仓库）: {priv_file}")
    print(f"公钥（32 字节 hex，填入 ide_updater.cpp）: {pub_raw.hex()}")


def read_lib_meta_brief(bin_dir: pathlib.Path, lib_name: str, fallback_ver: str) -> dict:
    meta_path = bin_dir / "libs" / lib_name / "lib.meta.json"
    display = lib_name
    ver = fallback_ver
    desc = f"{lib_name} 官方支持库"
    if meta_path.is_file():
        try:
            m = json.loads(meta_path.read_text(encoding="utf-8"))
            if m.get("name"):
                display = str(m["name"])
            if m.get("major_version") is not None:
                ver = f"{m.get('major_version', 0)}.{m.get('minor_version', 0)}"
            if m.get("description"):
                desc = str(m["description"]).strip().splitlines()[0][:120]
        except Exception:
            pass
    native_dir = bin_dir / "libs" / lib_name / "native"
    plats = []
    if native_dir.is_dir():
        plats = sorted(p.name for p in native_dir.iterdir() if p.is_dir())
    return {
        "display": display,
        "version": ver,
        "description": desc,
        "platforms": ", ".join(plats) if plats else "win32, win64",
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--keygen", metavar="DIR", help="生成 Ed25519 发版密钥对到指定目录")
    ap.add_argument("--bin", default="bin", help="待打包的 bin 目录")
    ap.add_argument("--out", default="out/update-release", help="更新包与清单输出目录")
    ap.add_argument("--version", default="", help="版本号，如 0.0.20（默认从 CHANGELOG.md 提取）")
    ap.add_argument("--repo", default="AlongsCode/OpenEasy-Releases", help="GitHub 发布仓库 owner/name（默认内测发布仓）")
    ap.add_argument("--tag", default="", help="Release tag（默认 v<version>）")
    ap.add_argument("--changelog", default="CHANGELOG.md", help="更新日志路径")
    ap.add_argument("--sign-key", default="", help="Ed25519 私钥 PEM 路径（可选）")
    ap.add_argument("--only-libs", default="", help="只打包指定支持库并输出 packages-index.json（逗号分隔，如 btdownload）")
    ap.add_argument("--only-groups", default="", help="只打包指定更新组并输出 update-manifest.json（逗号分隔，如 ide,ide-tools）")
    ap.add_argument("--min-version", default="", help="最低支持在线增量更新的旧版本号（低于此版本将提示群内下载安装包覆盖安装）")
    ap.add_argument("--reinstall-hint", default="", help="低于 --min-version 时的自定义重装引导提示")
    args = ap.parse_args()

    if args.keygen:
        generate_keypair(pathlib.Path(args.keygen))
        return 0

    bin_dir = pathlib.Path(args.bin).resolve()
    out_dir = pathlib.Path(args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    title, notes = extract_latest_changelog(pathlib.Path(args.changelog))
    version = args.version.strip()
    if not version:
        m = re.search(r"(\d+\.\d+\.\d+)", title)
        version = m.group(1) if m else "0.0.1"
    tag = args.tag.strip() or f"v{version}"

    only_libs = {x.strip().lower() for x in args.only_libs.split(",") if x.strip()}
    only_groups = {x.strip().lower() for x in args.only_groups.split(",") if x.strip()}
    groups = collect_packages(bin_dir)
    packages = []
    pkg_index = []
    for pkg_id, (pkg_name, rels) in sorted(groups.items()):
        is_lib = pkg_id.startswith("lib-")
        lib_name = pkg_id[4:] if is_lib else ""
        if only_libs and (not is_lib or lib_name.lower() not in only_libs):
            continue
        if only_groups and pkg_id.lower() not in only_groups:
            continue
        zip_name = f"openeasy-{pkg_id}-{tag}.zip"
        zip_path = out_dir / zip_name
        zip_files(bin_dir, rels, zip_path)
        zip_sha = sha256_file(zip_path)
        zip_size = zip_path.stat().st_size
        if not only_libs:
            file_hashes = {rel: sha256_file(bin_dir / rel) for rel in rels}
            packages.append({
                "id": pkg_id,
                "name": pkg_name,
                "file": zip_name,
                "size": zip_size,
                "sha256": zip_sha,
                "files": file_hashes,
            })
        if is_lib:
            meta = read_lib_meta_brief(bin_dir, lib_name, version)
            pkg_index.append({
                "id": lib_name,
                "name": lib_name,
                "display": meta["display"],
                "version": meta["version"],
                "file": zip_name,
                "size": zip_size,
                "sha256": zip_sha,
                "platforms": meta["platforms"],
                "license": "MPL-2.0",
                "author": "OpenEasy 官方",
                "description": meta["description"],
                "reviewed": True,
            })

    index_doc = {
        "schema": 1,
        "tag": tag,
        "repo": args.repo,
        "date": datetime.date.today().isoformat(),
        "packages": pkg_index,
    }
    (out_dir / "packages-index.json").write_text(
        json.dumps(index_doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )

    if not only_libs:
        manifest = {
            "schema": 1,
            "version": version,
            "tag": tag,
            "date": datetime.date.today().isoformat(),
            "repo": args.repo,
            "notes": notes or f"版本 {version} 更新",
            "packages": packages,
        }
        if args.min_version.strip():
            manifest["min_incremental_version"] = args.min_version.strip()
        if args.reinstall_hint.strip():
            manifest["reinstall_hint"] = args.reinstall_hint.strip()
        raw = (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        manifest_path = out_dir / "update-manifest.json"
        manifest_path.write_bytes(raw)

        if args.sign_key:
            sig = sign_ed25519(raw, pathlib.Path(args.sign_key))
            (out_dir / "update-manifest.json.sig").write_text(sig + "\n", encoding="ascii")
            print("已生成签名: update-manifest.json.sig")

    total_mb = sum(p["size"] for p in (pkg_index if only_libs else packages)) / (1024 * 1024)
    print(f"完成: version={version}, tag={tag}, packages={len(pkg_index if only_libs else packages)}, total={total_mb:.1f} MB -> {out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
