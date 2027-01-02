#!/usr/bin/env python3
"""Determine which GitHub Actions jobs need to run for a push, PR, or manual dispatch.

Uses git tree diffs (no third-party Actions dependencies) and falls back to running
all jobs whenever a diff range cannot be resolved safely (e.g. brand-new branch or
force-pushed history).
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path
from typing import Iterable

ZERO_SHA = "0" * 40

EASYCL_X86 = {
    "label": "x86",
    "msvc_arch": "x86",
    "build_dir": "build/easycl-x86",
}
EASYCL_X64 = {
    "label": "x64",
    "msvc_arch": "amd64",
    "build_dir": "build/easycl-x64",
}

FAST_RUST_PREFIXES = (
    "edk/",
    "dist/EDK支持库工程生成器/",
    "ert/",
    "mobile_rt/",
    "spec/",
    "scripts/",
    "cmake/",
    "easycl/third_party/yyjson/",
    ".github/workflows/ci-fast.yml",
)

FAST_CPP_PREFIXES = (
    "edk/",
    "eobjparse/",
    "easy_lang/",
    "easy_libmeta/",
    "spec/",
    "cmake/",
    "easycl/third_party/yyjson/",
    ".github/workflows/ci-fast.yml",
)

LINUX_CPP_PREFIXES = (
    "edk/",
    "eobjparse/",
    "easy_lang/",
    "easy_libmeta/",
    "spec/",
    "cmake/",
    "easycl/third_party/yyjson/",
    ".github/workflows/ci-linux.yml",
)

LINUX_RUST_PREFIXES = (
    "edk/",
    "ert/",
    "mobile_rt/",
    "spec/",
    "cmake/",
    "easycl/third_party/yyjson/",
    ".github/workflows/ci-linux.yml",
)

WINDOWS_EASYCL_PREFIXES = (
    "easycl/",
    "easy_lang/",
    "easy_libmeta/",
    "eobjparse/",
    "edk/",
    "spec/",
    "cmake/",
    "branding/",
    "tools/toolchain/",
    ".github/workflows/ci-windows.yml",
)

WINDOWS_FNE_HOST_PREFIXES = (
    "ide_algui/fne_bridge/",
    "ide_algui/tests/exui_container_",
    "edk/",
    "cmake/",
    ".github/workflows/ci-windows.yml",
)

WINDOWS_IDE_PREFIXES = (
    "ide_algui/",
    "ert/",
    "edk/",
    "easy_lang/",
    "easy_libmeta/",
    "eobjparse/",
    "cmake/",
    "branding/",
    "easycl/third_party/yyjson/",
    "thirdrt/algui/",
    "thirdrt/dp1/third_party/zlib/",
    "tools/libview/",
    "tools/toolchain/",
    ".github/workflows/ci-windows.yml",
)


def matches_any(paths: Iterable[str], prefixes: tuple[str, ...]) -> bool:
    for raw in paths:
        norm = raw.replace("\\", "/")
        while norm.startswith("./"):
            norm = norm[2:]
        for prefix in prefixes:
            if prefix.endswith("/"):
                if norm.startswith(prefix):
                    return True
            elif norm == prefix or norm.startswith(prefix):
                return True
    return False


def _git_output(args: list[str]) -> tuple[int, str]:
    proc = subprocess.run(
        ["git", *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    return proc.returncode, proc.stdout


def collect_changed_files(event: str, before: str, after: str) -> list[str] | None:
    """Return changed file paths, or None to signal safe fallback to running all jobs."""
    if event == "pull_request":
        rc, out = _git_output(["diff", "--name-only", "--no-renames", "HEAD^1", "HEAD"])
        if rc != 0:
            return None
        return [line.strip() for line in out.splitlines() if line.strip()]

    if event == "push":
        if not before or before == ZERO_SHA or not after:
            return None
        rc_has, _ = _git_output(["cat-file", "-e", f"{before}^{{commit}}"])
        if rc_has != 0:
            rc_fetch, _ = _git_output(["fetch", "--no-tags", "--depth=1", "origin", before])
            if rc_fetch != 0:
                return None
        rc, out = _git_output(["diff", "--name-only", "--no-renames", before, after])
        if rc != 0:
            return None
        return [line.strip() for line in out.splitlines() if line.strip()]

    return None


def compute_outputs(
    workflow: str,
    event: str,
    target: str,
    changed_files: list[str] | None,
) -> dict[str, str]:
    def b(v: bool) -> str:
        return "true" if v else "false"

    if workflow == "fast":
        if event == "workflow_dispatch":
            t = target or "all"
            return {
                "run_rust_and_checks": b(t in ("all", "rust-and-checks")),
                "run_frontend_cpp": b(t in ("all", "frontend-cpp")),
            }
        if changed_files is None:
            return {"run_rust_and_checks": "true", "run_frontend_cpp": "true"}
        return {
            "run_rust_and_checks": b(matches_any(changed_files, FAST_RUST_PREFIXES)),
            "run_frontend_cpp": b(matches_any(changed_files, FAST_CPP_PREFIXES)),
        }

    if workflow == "linux":
        if event == "workflow_dispatch":
            t = target or "all"
            return {
                "run_frontend_cpp": b(t in ("all", "frontend-cpp")),
                "run_rust": b(t in ("all", "rust")),
            }
        if changed_files is None:
            return {"run_frontend_cpp": "true", "run_rust": "true"}
        return {
            "run_frontend_cpp": b(matches_any(changed_files, LINUX_CPP_PREFIXES)),
            "run_rust": b(matches_any(changed_files, LINUX_RUST_PREFIXES)),
        }

    if workflow == "windows":
        both = [EASYCL_X86, EASYCL_X64]
        if event == "workflow_dispatch":
            t = target or "all"
            if t == "easycl-x86":
                matrix = {"include": [EASYCL_X86]}
            elif t == "easycl-x64":
                matrix = {"include": [EASYCL_X64]}
            else:
                matrix = {"include": both}
            return {
                "run_easycl": b(t in ("all", "easycl", "easycl-x86", "easycl-x64")),
                "easycl_matrix": json.dumps(matrix, separators=(",", ":")),
                "run_fne_host": b(t in ("all", "fne-host")),
                "run_ide": b(t in ("all", "ide")),
            }
        if changed_files is None:
            return {
                "run_easycl": "true",
                "easycl_matrix": json.dumps({"include": both}, separators=(",", ":")),
                "run_fne_host": "true",
                "run_ide": "true",
            }
        return {
            "run_easycl": b(matches_any(changed_files, WINDOWS_EASYCL_PREFIXES)),
            "easycl_matrix": json.dumps({"include": both}, separators=(",", ":")),
            "run_fne_host": b(matches_any(changed_files, WINDOWS_FNE_HOST_PREFIXES)),
            "run_ide": b(matches_any(changed_files, WINDOWS_IDE_PREFIXES)),
        }

    raise ValueError(f"Unknown workflow: {workflow}")


def run_self_tests() -> None:
    # 1. Changing only easycl skips the 20-minute IDE build and fne-host.
    w = compute_outputs("windows", "push", "", ["easycl/src/cli/main.cpp"])
    assert w["run_easycl"] == "true"
    assert w["run_fne_host"] == "false"
    assert w["run_ide"] == "false"
    assert len(json.loads(w["easycl_matrix"])["include"]) == 2

    # 2. Changing only ert skips easycl and frontend C++, runs Rust + IDE.
    w = compute_outputs("windows", "push", "", ["ert/src/commands/ert_sys_io/tests.rs"])
    assert w["run_easycl"] == "false"
    assert w["run_fne_host"] == "false"
    assert w["run_ide"] == "true"
    f = compute_outputs("fast", "push", "", ["ert/src/commands/ert_sys_io/tests.rs"])
    assert f == {"run_rust_and_checks": "true", "run_frontend_cpp": "false"}
    l = compute_outputs("linux", "push", "", ["ert/src/commands/ert_sys_io/tests.rs"])
    assert l == {"run_frontend_cpp": "false", "run_rust": "true"}

    # 3. Changing only docs skips heavy Windows & Linux build jobs.
    assert compute_outputs("windows", "push", "", ["docs/ERT.md"])["run_ide"] == "false"
    assert compute_outputs("windows", "push", "", ["docs/ERT.md"])["run_easycl"] == "false"
    assert compute_outputs("fast", "push", "", ["docs/ERT.md"]) == {
        "run_rust_and_checks": "false",
        "run_frontend_cpp": "false",
    }
    assert compute_outputs("linux", "push", "", ["docs/ERT.md"]) == {
        "run_frontend_cpp": "false",
        "run_rust": "false",
    }

    # 4. Shared yyjson edit triggers frontend C++, Rust, and IDE.
    yy = ["easycl/third_party/yyjson/yyjson.c"]
    assert compute_outputs("fast", "push", "", yy) == {
        "run_rust_and_checks": "true",
        "run_frontend_cpp": "true",
    }
    assert compute_outputs("windows", "push", "", yy)["run_ide"] == "true"
    assert compute_outputs("windows", "push", "", yy)["run_easycl"] == "true"

    # 5. Manual workflow_dispatch targets run strictly the selected job/arch.
    d64 = compute_outputs("windows", "workflow_dispatch", "easycl-x64", None)
    assert d64["run_easycl"] == "true"
    assert d64["run_fne_host"] == "false"
    assert d64["run_ide"] == "false"
    assert json.loads(d64["easycl_matrix"]) == {"include": [EASYCL_X64]}

    dfne = compute_outputs("windows", "workflow_dispatch", "fne-host", None)
    assert dfne["run_easycl"] == "false"
    assert dfne["run_fne_host"] == "true"
    assert dfne["run_ide"] == "false"
    assert len(json.loads(dfne["easycl_matrix"])["include"]) == 2

    # 6. Editing a workflow file triggers that workflow's jobs only.
    wf = [".github/workflows/ci-windows.yml"]
    assert compute_outputs("windows", "push", "", wf)["run_easycl"] == "true"
    assert compute_outputs("windows", "push", "", wf)["run_fne_host"] == "true"
    assert compute_outputs("windows", "push", "", wf)["run_ide"] == "true"
    assert compute_outputs("fast", "push", "", wf) == {
        "run_rust_and_checks": "false",
        "run_frontend_cpp": "false",
    }
    assert compute_outputs("linux", "push", "", wf) == {
        "run_frontend_cpp": "false",
        "run_rust": "false",
    }

    # 7. Unknown diff range falls back safely to running everything.
    w_all = compute_outputs("windows", "push", "", None)
    assert w_all["run_easycl"] == "true"
    assert w_all["run_fne_host"] == "true"
    assert w_all["run_ide"] == "true"

    print("[OK] ci_detect_changes self-tests passed")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--workflow", choices=("fast", "linux", "windows"))
    parser.add_argument("--event", default="")
    parser.add_argument("--before", default="")
    parser.add_argument("--after", default="HEAD")
    parser.add_argument("--target", default="all")
    parser.add_argument("--github-output", default="")
    args = parser.parse_args()

    if args.self_test:
        run_self_tests()
        return 0

    if not args.workflow:
        parser.error("--workflow is required unless --self-test is set")

    changed = (
        None
        if args.event == "workflow_dispatch"
        else collect_changed_files(args.event, args.before, args.after)
    )
    outputs = compute_outputs(args.workflow, args.event, args.target, changed)

    if changed is None:
        print(f"[{args.workflow}] event={args.event} target={args.target} (no path filter applied)")
    else:
        print(f"[{args.workflow}] event={args.event} changed_files={len(changed)}")
        for path in changed[:30]:
            print(f"  - {path}")
        if len(changed) > 30:
            print(f"  ... (+{len(changed) - 30} more)")

    for key, value in outputs.items():
        print(f"output {key}={value}")

    if args.github_output:
        out_path = Path(args.github_output)
        with out_path.open("a", encoding="utf-8", newline="\n") as fh:
            for key, value in outputs.items():
                fh.write(f"{key}={value}\n")

    return 0


if __name__ == "__main__":
    sys.exit(main())
