"""Export EDK v2 lib.meta.json manifests for canonical bin/libs/<name>/ packages.

Runs x86 and x64 `fne-scaffold --export-meta-json`, diffs architecture-dependent
data types to synthesize `arch_overrides`, injects built-in Tier-1 IDE
contributions (e.g., `internet.newRoute`), and writes `libs/<name>/lib.meta.json`.
"""
import argparse
import copy
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Built-in Tier-1 declarative contribution for `internet` matching
# `ide_algui/app/ide_core/ide_plugin_contributes.cpp` (`make_builtin_internet_route_item`)
# and `easy_libmeta/src/meta_json_io.cpp` (`parse_ide_contributes`).
BUILTIN_INTERNET_IDE_CONTRIBUTES = {
    "insertItems": [
        {
            "id": "internet.newRoute",
            "label": "插入新路由...",
            "submenu": "互联网支持库",
            "fields": [
                {
                    "key": "name",
                    "label": "子程序名",
                    "kind": "text",
                    "default_value": "处理路由",
                    "enum_options": [],
                },
                {
                    "key": "method",
                    "label": "HTTP 方法",
                    "kind": "enum",
                    "default_value": "GET",
                    "enum_options": ["GET", "POST", "PUT", "DELETE", "PATCH"],
                },
                {
                    "key": "path",
                    "label": "路由路径",
                    "kind": "text",
                    "default_value": "/api/hello",
                    "enum_options": [],
                },
                {
                    "key": "async",
                    "label": "异步子程序",
                    "kind": "bool",
                    "default_value": "假",
                    "enum_options": [],
                },
            ],
            "template_lines": [
                ".子程序 {{name}}, 文本型",
                '.属性 @路由, "{{method}} {{path}}"',
                "{{#if async}}.属性 @异步, 真{{/if}}",
                "' 在此编写路由处理代码",
            ],
        },
        {
            "id": "internet.newGrpcMethod",
            "label": "插入新 gRPC 方法...",
            "submenu": "互联网支持库",
            "fields": [
                {
                    "key": "name",
                    "label": "子程序名",
                    "kind": "text",
                    "default_value": "处理gRPC",
                    "enum_options": [],
                },
                {
                    "key": "method",
                    "label": "gRPC 方法名",
                    "kind": "text",
                    "default_value": "Hello",
                    "enum_options": [],
                },
                {
                    "key": "async",
                    "label": "异步子程序",
                    "kind": "bool",
                    "default_value": "假",
                    "enum_options": [],
                },
            ],
            "template_lines": [
                ".子程序 {{name}}, 字节集",
                '.属性 @gRPC方法, "{{method}}"',
                "{{#if async}}.属性 @异步, 真{{/if}}",
                ".参数 请求数据, 字节集",
                "' 在此编写 gRPC 处理逻辑（亦可将参数与返回值替换为带 @字段号 的自定义数据类型）",
                "返回 (请求数据)",
            ],
        },
    ]
}


def find_fne_in_dir(arch_dir: Path, pkg_name: str) -> Path | None:
    if not arch_dir.is_dir():
        return None
    wanted_fnl = f"{pkg_name}.fnl".lower()
    wanted_fne = f"{pkg_name}.fne".lower()
    fallback_fne = None
    for entry in sorted(arch_dir.iterdir(), key=lambda p: p.name.lower()):
        if not entry.is_file():
            continue
        low = entry.name.lower()
        if low == wanted_fnl:
            return entry
        if low == wanted_fne:
            fallback_fne = entry
    return fallback_fne


def run_scaffold(scaffold: Path, fne_path: Path, out_json: Path, file_stem: str) -> dict:
    cmd = [
        str(scaffold),
        "--export-meta-json",
        str(out_json),
        "--file-stem",
        file_stem,
        str(fne_path),
    ]
    proc = subprocess.run(cmd, capture_output=True, timeout=120)
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or b"").decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"fne-scaffold exited with {proc.returncode}: {detail}")
    raw = out_json.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    return json.loads(raw.decode("utf-8"))


def synthesize_arch_overrides(meta32: dict, meta64: dict, pkg_name: str) -> dict | None:
    type_overrides = []
    types32 = meta32.get("types") or []
    types64 = meta64.get("types") or []
    if len(types32) != len(types64):
        print(
            f"[WARN] {pkg_name}: type count differs between win32 ({len(types32)}) "
            f"and win64 ({len(types64)})",
            file=sys.stderr,
        )
    for ti in range(min(len(types32), len(types64))):
        elems32 = types32[ti].get("elements") or []
        elems64 = types64[ti].get("elements") or []
        if len(elems32) != len(elems64):
            print(
                f"[WARN] {pkg_name}: type[{ti}] element count differs between win32 "
                f"({len(elems32)}) and win64 ({len(elems64)})",
                file=sys.stderr,
            )
        elem_diffs = []
        for ei in range(min(len(elems32), len(elems64))):
            dt32 = elems32[ei].get("type")
            dt64 = elems64[ei].get("type")
            if dt32 != dt64 and dt64 is not None:
                elem_diffs.append({"index": ei, "type": dt64})
        if elem_diffs:
            type_overrides.append({"index": ti, "elements": elem_diffs})

    cmd_overrides = []
    cmds32 = meta32.get("commands") or []
    cmds64 = meta64.get("commands") or []
    if len(cmds32) != len(cmds64):
        print(
            f"[WARN] {pkg_name}: command count differs between win32 ({len(cmds32)}) "
            f"and win64 ({len(cmds64)})",
            file=sys.stderr,
        )
    for ci in range(min(len(cmds32), len(cmds64))):
        c32 = cmds32[ci]
        c64 = cmds64[ci]
        entry: dict = {"index": ci}
        changed = False
        rt32 = c32.get("return_type")
        rt64 = c64.get("return_type")
        if rt32 != rt64 and rt64 is not None:
            entry["return_type"] = rt64
            changed = True
        args32 = c32.get("args") or []
        args64 = c64.get("args") or []
        if len(args32) != len(args64):
            print(
                f"[WARN] {pkg_name}: command[{ci}] arg count differs between win32 "
                f"({len(args32)}) and win64 ({len(args64)})",
                file=sys.stderr,
            )
        arg_diffs = []
        for ai in range(min(len(args32), len(args64))):
            at32 = args32[ai].get("type")
            at64 = args64[ai].get("type")
            if at32 != at64 and at64 is not None:
                arg_diffs.append({"index": ai, "type": at64})
        if arg_diffs:
            entry["args"] = arg_diffs
            changed = True
        if changed:
            cmd_overrides.append(entry)

    if not type_overrides and not cmd_overrides:
        return None

    x64_ov: dict = {}
    if type_overrides:
        x64_ov["types"] = type_overrides
    if cmd_overrides:
        x64_ov["commands"] = cmd_overrides
    return {
        "x64": x64_ov,
        "arm64": {"inherits": "x64"},
    }


def export_package(
    pkg_dir: Path,
    scaffold_x86: Path | None,
    scaffold_x64: Path | None,
    tmp_dir: Path,
) -> tuple[bool, str]:
    pkg_name = pkg_dir.name
    fne32 = find_fne_in_dir(pkg_dir / "native/win32", pkg_name)
    fne64 = find_fne_in_dir(pkg_dir / "native/win64", pkg_name)
    if fne32 is None and fne64 is None:
        return True, "skipped (no win32/win64 .fne)"

    meta32 = None
    meta64 = None

    if fne32 is not None:
        if scaffold_x86 is None or not scaffold_x86.is_file():
            raise RuntimeError(f"missing x86 fne-scaffold executable: {scaffold_x86}")
        out32 = tmp_dir / f"{pkg_name}.win32.meta.json"
        meta32 = run_scaffold(scaffold_x86, fne32, out32, pkg_name)

    if fne64 is not None:
        if scaffold_x64 is None or not scaffold_x64.is_file():
            raise RuntimeError(f"missing x64 fne-scaffold executable: {scaffold_x64}")
        out64 = tmp_dir / f"{pkg_name}.win64.meta.json"
        meta64 = run_scaffold(scaffold_x64, fne64, out64, pkg_name)

    if meta32 is not None:
        meta = meta32
        if meta64 is not None:
            overrides = synthesize_arch_overrides(meta32, meta64, pkg_name)
            if overrides:
                meta["arch_overrides"] = overrides
    else:
        assert meta64 is not None
        meta = meta64

    sidecar_contrib = ROOT / "thirdrt" / pkg_name / "ide_contributes.json"
    if sidecar_contrib.is_file() and not meta.get("ideContributes"):
        meta["ideContributes"] = json.loads(sidecar_contrib.read_text(encoding="utf-8-sig"))
    elif pkg_name.lower() == "internet" and not meta.get("ideContributes"):
        meta["ideContributes"] = copy.deepcopy(BUILTIN_INTERNET_IDE_CONTRIBUTES)

    dest = pkg_dir / "lib.meta.json"
    tmp_dest = pkg_dir / ".lib.meta.json.tmp"
    payload = json.dumps(meta, ensure_ascii=False, indent=2) + "\n"
    tmp_dest.write_bytes(payload.encode("utf-8"))
    os.replace(tmp_dest, dest)

    ov_info = ""
    if "arch_overrides" in meta:
        x64_ov = meta["arch_overrides"].get("x64", {})
        ov_info = (
            f", arch_overrides(types={len(x64_ov.get('types', []))}, "
            f"cmds={len(x64_ov.get('commands', []))})"
        )
    ic_info = ", ideContributes" if meta.get("ideContributes") else ""
    return True, (
        f"cmds={len(meta.get('commands', []))}, types={len(meta.get('types', []))}, "
        f"consts={len(meta.get('constants', []))}{ov_info}{ic_info}"
    )


def parse_only(values: list[str] | None) -> set[str] | None:
    if not values:
        return None
    selected: set[str] = set()
    for raw in values:
        for part in raw.split(","):
            stem = part.strip().lower()
            if stem:
                selected.add(stem)
    return selected or None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin_dir", type=Path, help="Release bin directory containing libs/<name>/")
    parser.add_argument(
        "--scaffold-x86",
        type=Path,
        default=ROOT / "edk/tools/fne-scaffold/build-x86/fne-scaffold.exe",
        help="Path to x86 fne-scaffold.exe",
    )
    parser.add_argument(
        "--scaffold-x64",
        type=Path,
        default=ROOT / "edk/tools/fne-scaffold/build-x64/fne-scaffold.exe",
        help="Path to x64 fne-scaffold.exe",
    )
    parser.add_argument(
        "--only",
        action="append",
        help="Comma-separated library stems to export (case-insensitive)",
    )
    args = parser.parse_args()

    bin_dir = args.bin_dir.resolve()
    libs_root = bin_dir / "libs"
    if not libs_root.is_dir():
        print(f"ERROR: libs directory not found: {libs_root}", file=sys.stderr)
        return 1

    only = parse_only(args.only)
    pkg_dirs = sorted(
        (p for p in libs_root.iterdir() if p.is_dir()),
        key=lambda p: p.name.lower(),
    )

    if only is not None:
        matched_dirs = [p for p in pkg_dirs if p.name.lower() in only]
        found_stems = {p.name.lower() for p in matched_dirs}
        missing = sorted(only - found_stems)
        if missing:
            print(f"ERROR: requested libraries not found under {libs_root}: {', '.join(missing)}", file=sys.stderr)
            return 1
        pkg_dirs = matched_dirs

    scaffold_x86 = args.scaffold_x86.resolve() if args.scaffold_x86 else None
    scaffold_x64 = args.scaffold_x64.resolve() if args.scaffold_x64 else None

    exported = 0
    skipped = 0
    failures: list[tuple[str, str]] = []

    with tempfile.TemporaryDirectory(prefix="export_lib_meta_") as tmp:
        tmp_dir = Path(tmp)
        for pkg_dir in pkg_dirs:
            try:
                _, summary = export_package(pkg_dir, scaffold_x86, scaffold_x64, tmp_dir)
                if summary.startswith("skipped"):
                    skipped += 1
                    print(f"[SKIP] {pkg_dir.name}: {summary}")
                else:
                    exported += 1
                    print(f"[OK]   {pkg_dir.name}: {summary}")
            except Exception as exc:
                failures.append((pkg_dir.name, str(exc)))
                print(f"[FAIL] {pkg_dir.name}: {exc}", file=sys.stderr)

    print(
        f"Exported {exported} lib.meta.json file(s), skipped {skipped}, failed {len(failures)}.",
        file=sys.stderr if failures else sys.stdout,
    )
    if failures:
        for name, err in failures:
            print(f"  - {name}: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
