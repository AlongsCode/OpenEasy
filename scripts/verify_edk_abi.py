#!/usr/bin/env python3
"""4-way OpenEasy EDK ABI consistency verifier CLI entry point.

Parses and cross-checks all four ABI definitions directly from source:
  1. C++ EDK:        edk/include/edk/abi.hpp
                     (plus reflect.hpp, attributes.hpp, platform.hpp, service_registry.hpp)
  2. Rust EDK:       edk/rust/crates/edk-abi/src/lib.rs (+ private sibling submodules)
  3. Pure Easy EDK:  edk/easy/src/edk_abi_consts.const.ez
                     edk/easy/src/edk_abi_types.type.ez
  4. Mobile MiniERT: mobile_rt/miniert/src/abi.rs
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

_SCRIPT_DIR = str(Path(__file__).resolve().parent)
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

from _edk_abi import (
    ALL_ONES_SENTINEL,
    ComputedLayout,
    CppAbiData,
    FieldSpec,
    RustAbiData,
    StructSpec,
    Verifier,
    compute_struct_layout,
    configure_utf8_io,
    eval_int_expr,
    parse_cpp_abi,
    parse_e26_consts,
    parse_e26_types,
    parse_easy_consts,
    parse_easy_types,
    parse_rust_abi,
)

__all__ = [
    "ALL_ONES_SENTINEL",
    "ComputedLayout",
    "CppAbiData",
    "FieldSpec",
    "RustAbiData",
    "StructSpec",
    "Verifier",
    "compute_struct_layout",
    "eval_int_expr",
    "main",
    "parse_cpp_abi",
    "parse_e26_consts",
    "parse_e26_types",
    "parse_easy_consts",
    "parse_easy_types",
    "parse_rust_abi",
]


def main(argv: list[str] | None = None) -> int:
    configure_utf8_io()
    parser = argparse.ArgumentParser(
        description="Verify 4-way EDK ABI consistency across C++, Rust, pure Easy, and MiniERT."
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="Path to the OpenEasy repository root.",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Print per-section check counts.",
    )
    args = parser.parse_args(argv)

    verifier = Verifier(args.repo_root.resolve(), verbose=args.verbose)
    rc = verifier.run()

    if args.verbose or rc != 0:
        for title, count in verifier.section_counts:
            print(f"  [CHECK] {title}: {count} assertions")

    if rc == 0:
        print(
            f"[OK]     EDK 4-way ABI verification passed "
            f"({verifier.checks_passed} checks across C++ / Rust / Easy / MiniERT)"
        )
    else:
        print(
            f"[FAIL]   EDK 4-way ABI verification failed with {len(verifier.errors)} error(s) "
            f"({verifier.checks_passed} passed):",
            file=sys.stderr,
        )
        for err in verifier.errors:
            print(f"  - {err}", file=sys.stderr)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
