#!/usr/bin/env python3
"""Lightweight repository hygiene checker for OpenEasy first-party sources.

Checks tracked (and non-ignored working-tree) first-party files (including
`ide_algui/algui/` first-party sources while excluding `third_party/`,
`vendor/`, vendored Scintilla, and local build artifacts) for:
  1. Disallowed `.inc` / `.inl` / `.ipp` / `.tpp` fragment files (use standard
     `.cpp`/`.hpp` translation units or submodules).
  2. Mid-file local `#include "..."` fragment inclusions after function /
     namespace / type implementation bodies in `.c`/`.cc`/`.cpp`/`.cxx` files
     (and any `#include` targeting `.c`/`.cc`/`.cpp`/`.cxx`/`.inc`/`.inl`/`.ipp`/`.tpp`).
  3. Banned jargon terms in source comments, UI strings, and documentation
     (with a narrow backwards-compatibility whitelist for legacy `.ui.ez`
     surface aliases).
"""

from __future__ import annotations

import argparse
import fnmatch
import pathlib
import re
import subprocess
import sys


EXCLUDED_DIR_NAMES: frozenset[str] = frozenset({
    ".git",
    "__pycache__",
    "node_modules",
    "third_party",
    "thirdparty",
    "3rdparty",
    "vendor",
    "ToBeDel",
    "bin",
    "dist",
    "target",
})

EXCLUDED_PATH_PREFIXES: tuple[str, ...] = (
    "tools/linux-x64-glibc-sysroot/",
    "thirdrt/CodeStyleEdit/scintilla/",
)

EXCLUDED_EXACT_PATHS: frozenset[str] = frozenset({
    "CHANGELOG.md",
    "HANDOFF.md",
    "scripts/check_repo_hygiene.py",
})

DISALLOWED_FRAGMENT_EXTENSIONS: tuple[str, ...] = (
    ".inc",
    ".inl",
    ".ipp",
    ".tpp",
)

CPP_SOURCE_EXTENSIONS: frozenset[str] = frozenset({
    ".c",
    ".cc",
    ".cpp",
    ".cxx",
})

DISALLOWED_INCLUDED_EXTENSIONS: tuple[str, ...] = (
    ".c",
    ".cc",
    ".cpp",
    ".cxx",
    ".inc",
    ".inl",
    ".ipp",
    ".tpp",
)

TEXT_EXTENSIONS: frozenset[str] = frozenset({
    ".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
    ".rs", ".py", ".ps1", ".sh", ".cmd", ".bat",
    ".md", ".txt", ".json", ".jsonc", ".toml", ".yaml", ".yml",
    ".cmake", ".ez", ".eproj", ".kt", ".kts", ".java", ".ets",
    ".xml", ".gradle", ".ts", ".js",
})

TEXT_BASENAMES: frozenset[str] = frozenset({
    "CMakeLists.txt",
    "Makefile",
    "Justfile",
})

# Core banned jargon terms (encoded via Unicode escapes so grepping `scripts/`
# stays clean and self-consistent):
TERM_LIQUID_GLASS = "\u6db2\u6001\u73bb\u7483"
CORE_BANNED_TERMS: tuple[tuple[str, str], ...] = (
    (TERM_LIQUID_GLASS, "请统一使用“毛玻璃”（仅旧版 .ui.ez 静默兼容解析/导出白名单允许保留旧别名）"),
    ("\u65c1\u8f66", "请改为“离线元数据文件”或“同目录文件”"),
    ("\u5355\u6587\u4ef6\u901f\u5199", "请改为“单文件示例”，移动工程统一推荐 *.eproj 结构"),
    ("\u95e8\u7981", "请改为“编译检查” / “校验规则” / “CI 检查”"),
    ("\u5355\u6e90\u771f\u76f8", "请改为“统一定义” / “共用同一份配置”"),
    ("\u4e00\u7b49\u516c\u6c11", "请改为“内置类型” / “原生语法支持”"),
    ("\u96f6\u5f02\u5e38\u5f00\u9500", "请改为“按返回值传播错误” / “无异常表开销”"),
    ("\u5192\u70df", "请改为“基础回归” / “快速验证” / “启动自检”"),
    ("\u76f4\u51fa", "请改为“直接输出” / “直接生成”"),
    ("\u6536\u53e3", "请改为“统一入口” / “集中处理” / “合并处理”"),
    ("\u6536\u675f", "请改为“统一规范” / “收敛” / “整理”"),
    ("\u62a4\u680f", "请改为“边界保护” / “安全检查” / “防误触发保护”"),
    ("\u5e95\u5ea7", "请改为“底层框架” / “基础层” / “运行时核心”"),
    ("\u6293\u624b", "请改为“手柄” / “拖柄”（UI 控件）或“切入点” / “关键手段”（文档）"),
    ("\u95ed\u73af", "请改为“完整流程” / “端到端验证”"),
    ("\u5fc3\u667a\u8d1f\u62c5", "请改为“理解成本” / “使用复杂度”"),
    ("\u8d4b\u80fd", "请改为“支持” / “提供能力”"),
    ("\u5f00\u7bb1\u5373\u7528", "请改为“直接可用” / “零配置运行” / “可直接编译运行”"),
    ("\u515c\u5e95", "请改为“回退” / “默认处理”"),
)

# Retained as an empty tuple for backwards compatibility with callers importing
# EXTENDED_BANNED_TERMS (all former extended terms are now enforced by default).
EXTENDED_BANNED_TERMS: tuple[tuple[str, str], ...] = ()

# Silent backwards-compatibility whitelist for reading/exporting legacy `.ui.ez`
# card type aliases.
LIQUID_GLASS_COMPAT_GLOBS: tuple[str, ...] = (
    "ide_algui/app/ide_mobile_designer*.cpp",
    "mobile_rt/android/ui/src/main/java/com/openeasy/mobile/ui/ESurfaces.kt",
    "mobile_rt/harmony/Index.ets",
    "mobile_rt/spec/mobile_core.json",
    "mobile_rt/compiler/src/ui_ez.rs",
    "mobile_rt/compiler/tests/*.rs",
)

INCLUDE_DIRECTIVE_RE = re.compile(r'^#\s*include\s*(["<])([^">]+)([">])')
PP_IF_RE = re.compile(r"^#\s*(?:if|ifdef|ifndef)\b")
PP_ELSE_RE = re.compile(r"^#\s*(?:else|elif|elifdef|elifndef)\b")
PP_ENDIF_RE = re.compile(r"^#\s*endif\b")
RAW_STRING_START_RE = re.compile(r'(?:u8|u|U|L)?R"([^ ()\\\t\r\n]{0,16})\(')


def configure_utf8_io() -> None:
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if callable(reconfigure):
            try:
                reconfigure(encoding="utf-8", errors="replace")
            except Exception:
                pass


def is_excluded_relpath(rel_posix: str) -> bool:
    if rel_posix in EXCLUDED_EXACT_PATHS:
        return True
    if any(rel_posix.startswith(prefix) for prefix in EXCLUDED_PATH_PREFIXES):
        return True
    parts = rel_posix.split("/")
    for idx, part in enumerate(parts[:-1]):
        if part in EXCLUDED_DIR_NAMES:
            return True
        if idx == 0 and (part.startswith("build") or part.startswith("out")):
            return True
        if part in ("out", "build") or part.startswith("out_"):
            return True
    return False


def list_candidate_files(repo_root: pathlib.Path, *, tracked_only: bool) -> list[str]:
    cmd = ["git", "ls-files", "-z"]
    if not tracked_only:
        cmd = ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z"]
    try:
        raw = subprocess.check_output(cmd, cwd=repo_root, stderr=subprocess.DEVNULL)
        entries = [item.decode("utf-8", errors="surrogateescape") for item in raw.split(b"\0") if item]
    except Exception:
        entries = []
        for p in repo_root.rglob("*"):
            try:
                if p.is_file():
                    entries.append(p.relative_to(repo_root).as_posix())
            except OSError:
                continue
    seen: set[str] = set()
    result: list[str] = []
    for rel in sorted(entries):
        norm = rel.replace("\\", "/")
        if norm in seen or is_excluded_relpath(norm):
            continue
        full = repo_root / norm
        try:
            if not full.is_file():
                continue
        except OSError:
            continue
        seen.add(norm)
        result.append(norm)
    return result


def is_text_candidate(rel_posix: str) -> bool:
    p = pathlib.PurePosixPath(rel_posix)
    if p.name in TEXT_BASENAMES:
        return True
    return p.suffix.lower() in TEXT_EXTENSIONS


def is_liquid_glass_compat_path(rel_posix: str) -> bool:
    return any(fnmatch.fnmatch(rel_posix, pat) for pat in LIQUID_GLASS_COMPAT_GLOBS)


def find_mid_file_include_violations(text: str) -> list[tuple[int, str, str]]:
    """Detect local fragment `#include "..."` directives in C/C++ source files.

    Allows:
      - Normal top-of-file `#include` blocks before any implementation body
        (including conditional `#if`/`#else` branches whose own branch has not
        yet started an implementation body).
      - System / platform angle-bracket headers (`#include <...>`).

    Rejects:
      - Any local `#include "..."` targeting a source/fragment extension
        (`.c`/`.cc`/`.cpp`/`.cxx`/`.inc`/`.inl`/`.ipp`/`.tpp`).
      - Any local `#include "..."` appearing after a function / namespace /
        type implementation body (`{ ... }`) has begun.
    """
    if text.startswith("\ufeff"):
        text = text[1:]

    violations: list[tuple[int, str, str]] = []
    in_block_comment = False
    raw_delim: str | None = None
    in_pp_continuation = False
    # Each entry: [parent_seen_impl, any_branch_seen_impl, parent_brace_depth]
    pp_stack: list[list[int | bool]] = []
    seen_impl = False
    brace_depth = 0

    for lineno, line in enumerate(text.splitlines(), 1):
        ends_with_continuation = line.rstrip().endswith("\\")

        if in_pp_continuation:
            if not ends_with_continuation:
                in_pp_continuation = False
            continue

        out_chars: list[str] = []
        i = 0
        n = len(line)
        in_str = False
        in_chr = False
        is_pp_line = False
        seen_non_ws = False

        while i < n:
            if raw_delim is not None:
                end_tok = ")" + raw_delim + '"'
                pos = line.find(end_tok, i)
                if pos == -1:
                    i = n
                else:
                    raw_delim = None
                    i = pos + len(end_tok)
                continue

            if in_block_comment:
                pos = line.find("*/", i)
                if pos == -1:
                    i = n
                else:
                    in_block_comment = False
                    i = pos + 2
                continue

            ch = line[i]
            if in_str:
                if ch == "\\" and i + 1 < n:
                    i += 2
                    continue
                if ch == '"':
                    in_str = False
                i += 1
                continue

            if in_chr:
                if ch == "\\" and i + 1 < n:
                    i += 2
                    continue
                if ch == "'":
                    in_chr = False
                i += 1
                continue

            if line[i:i + 2] == "/*":
                in_block_comment = True
                i += 2
                continue

            if line[i:i + 2] == "//":
                break

            if not seen_non_ws and not ch.isspace():
                seen_non_ws = True
                if ch == "#":
                    is_pp_line = True

            if not is_pp_line:
                m_raw = RAW_STRING_START_RE.match(line, i)
                if m_raw:
                    raw_delim = m_raw.group(1)
                    i = m_raw.end()
                    continue
                if ch == '"':
                    in_str = True
                    out_chars.append(ch)
                    i += 1
                    continue
                if ch == "'":
                    in_chr = True
                    out_chars.append(ch)
                    i += 1
                    continue

            out_chars.append(ch)
            i += 1

        stripped = "".join(out_chars).strip()
        if not stripped:
            continue

        if is_pp_line:
            if PP_IF_RE.match(stripped):
                pp_stack.append([seen_impl, False, brace_depth])
            elif PP_ELSE_RE.match(stripped):
                if pp_stack:
                    pp_stack[-1][1] = bool(pp_stack[-1][1]) or seen_impl
                    seen_impl = bool(pp_stack[-1][0])
                    brace_depth = int(pp_stack[-1][2])
            elif PP_ENDIF_RE.match(stripped):
                if pp_stack:
                    parent_seen, any_seen, _ = pp_stack.pop()
                    seen_impl = bool(parent_seen) or bool(any_seen) or seen_impl
            else:
                m_inc = INCLUDE_DIRECTIVE_RE.match(stripped)
                if m_inc:
                    quote, target, close_q = m_inc.group(1), m_inc.group(2), m_inc.group(3)
                    spec = f"{quote}{target}{close_q}"
                    if quote == '"':
                        if target.lower().endswith(DISALLOWED_INCLUDED_EXTENSIONS):
                            violations.append((
                                lineno,
                                spec,
                                "禁止在源文件中 #include 实现/碎片文件，请拆分为独立编译单元 (.cpp/.hpp)",
                            ))
                        elif seen_impl or brace_depth > 0:
                            violations.append((
                                lineno,
                                spec,
                                "禁止在实现体之后半路 #include 本地代码碎片，请移至文件顶部或拆分独立编译单元",
                            ))

            if ends_with_continuation:
                in_pp_continuation = True
            continue

        for ch in stripped:
            if ch == "{":
                brace_depth += 1
                seen_impl = True
            elif ch == "}":
                brace_depth = max(0, brace_depth - 1)
                seen_impl = True

    return violations


def run_hygiene_check(
    repo_root: pathlib.Path,
    *,
    tracked_only: bool = False,
    strict_no_compat: bool = False,
    extended: bool = False,
    verbose: bool = False,
) -> int:
    del extended  # Compatibility no-op: all banned jargon terms are checked by default.
    candidates = list_candidate_files(repo_root, tracked_only=tracked_only)

    fragment_violations: list[str] = []
    mid_include_violations: list[tuple[str, int, str, str]] = []
    term_violations: list[tuple[str, int, str, str, str]] = []
    scanned_text_files = 0
    scanned_cpp_files = 0

    active_terms = list(CORE_BANNED_TERMS)

    for rel in candidates:
        lower = rel.lower()
        if lower.endswith(DISALLOWED_FRAGMENT_EXTENSIONS):
            fragment_violations.append(rel)
            continue

        if not is_text_candidate(rel):
            continue

        full = repo_root / rel
        try:
            text = full.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            continue

        scanned_text_files += 1
        allow_lg_compat = (not strict_no_compat) and is_liquid_glass_compat_path(rel)

        for lineno, line in enumerate(text.splitlines(), 1):
            for term, advice in active_terms:
                if term not in line:
                    continue
                if term == TERM_LIQUID_GLASS and allow_lg_compat:
                    continue
                snippet = line.strip()
                if len(snippet) > 120:
                    snippet = snippet[:117] + "..."
                term_violations.append((rel, lineno, term, advice, snippet))

        if pathlib.PurePosixPath(rel).suffix.lower() in CPP_SOURCE_EXTENSIONS:
            scanned_cpp_files += 1
            for lineno, spec, reason in find_mid_file_include_violations(text):
                mid_include_violations.append((rel, lineno, spec, reason))

    if verbose:
        print(
            f"  [INFO] Checked {len(candidates)} first-party paths "
            f"({scanned_text_files} UTF-8 text files, {scanned_cpp_files} C/C++ sources, "
            f"{len(active_terms)} core banned terms)"
        )

    if not fragment_violations and not mid_include_violations and not term_violations:
        print(
            f"[OK]     Repo hygiene check passed "
            f"({len(candidates)} first-party files, 0 .inc/.inl/.ipp/.tpp files, "
            f"0 mid-file #include fragments, 0 banned jargon hits)"
        )
        return 0

    if fragment_violations:
        print(
            f"[FAIL]   Found {len(fragment_violations)} disallowed .inc/.inl/.ipp/.tpp file(s) "
            f"in first-party sources:",
            file=sys.stderr,
        )
        for rel in fragment_violations:
            print(f"  - {rel}", file=sys.stderr)

    if mid_include_violations:
        print(
            f"[FAIL]   Found {len(mid_include_violations)} disallowed mid-file/fragment #include "
            f"occurrence(s) in C/C++ sources:",
            file=sys.stderr,
        )
        for rel, lineno, spec, reason in mid_include_violations:
            print(f"  - {rel}:{lineno} [#include {spec}] ({reason})", file=sys.stderr)

    if term_violations:
        print(
            f"[FAIL]   Found {len(term_violations)} banned jargon occurrence(s) "
            f"in first-party files:",
            file=sys.stderr,
        )
        for rel, lineno, term, advice, snippet in term_violations:
            print(f"  - {rel}:{lineno} [{term}] ({advice}): {snippet}", file=sys.stderr)

    return 1


def main(argv: list[str] | None = None) -> int:
    configure_utf8_io()
    parser = argparse.ArgumentParser(
        description=(
            "Check OpenEasy first-party sources for .inc/.inl/.ipp/.tpp fragments, "
            "mid-file local #include fragments, and banned jargon."
        )
    )
    parser.add_argument(
        "--repo-root",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Path to the OpenEasy repository root.",
    )
    parser.add_argument(
        "--tracked-only",
        action="store_true",
        help="Inspect only git-tracked files (`git ls-files`) instead of including new untracked files.",
    )
    parser.add_argument(
        "--strict-no-compat",
        action="store_true",
        help="Report even silent backwards-compatibility `.ui.ez` / runtime alias occurrences.",
    )
    parser.add_argument(
        "--extended",
        action="store_true",
        help="Compatibility no-op (all former extended jargon terms are now checked by default).",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Print file scan counts.",
    )
    args = parser.parse_args(argv)
    return run_hygiene_check(
        args.repo_root.resolve(),
        tracked_only=args.tracked_only,
        strict_no_compat=args.strict_no_compat,
        extended=args.extended,
        verbose=args.verbose,
    )


if __name__ == "__main__":
    raise SystemExit(main())
