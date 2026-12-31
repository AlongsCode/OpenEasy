"""Validate Android FNE metadata and link every native extension together for both ABIs."""
import argparse
from pathlib import Path

from test_matrix import (EXAMPLES, MANIFEST, SUPPORT_EXPECTED, build_directory,
                         clear_toolchain_overrides, run)
from test_semantics import ANDROID, android_ndk, android_output
from verify_release import require

ROOT = Path(__file__).resolve().parents[1]


def probe(package, work):
    expected = {"ert", "algui", *MANIFEST["android"]}
    names = ["ert", "win32", "algui", "algui_gauge", *MANIFEST["windows"]]
    if (package / "libs").is_dir():
        files = [package / "libs" / name / "native/win32" / f"{name}.fne" for name in names]
    else:
        host = package / "lib/win32"
        files = [host / f"{name}.fne" for name in names]

    def query(items):
        request, response = work / "request.tsv", work / "response.tsv"
        request.write_text("".join(item + "\n" for item in items), encoding="utf-8")
        run(package / "easycl/sdkprobe.exe", request, response, cwd=work)
        rows = [line.split("\t") for line in response.read_text(encoding="utf-8").splitlines()]
        require(len(rows) == len(items), "incomplete FNE response")
        return rows

    headers = query(list(map(str, files)))
    commands = []
    for path, row in zip(files, headers):
        require(row[0] == "OK", f"{path.name}: {row[:2]}")
        enabled = bool(int(row[8]) & 0x10000000)
        require(enabled == (path.stem in expected), f"{path.name}: Android flag differs from release list")
        if enabled:
            commands.extend(f"{path}\t{slot}" for slot in range(int(row[9])))
    active = {}
    for request, row in zip(commands, query(commands)):
        path, slot = request.split("\t")
        name = Path(path).stem
        require(row[0] == "OK", f"{name} slot {slot}: {row[:2]}")
        flags = int(row[18])
        if flags & 0x1000:
            active.setdefault(name, set()).add(int(slot))
    require(active.keys() == expected, f"no Android commands in {expected - active.keys()}")
    # These libraries deliberately expose a subset of the desktop command slots.
    subsets = {"EThread": set(range(8)) - {6}, "spec": set(range(16)) - {0, 6, 8, 15},
               "eAPI": {31, 32, 46, 47, 54, 84}}
    for name, slots in subsets.items():
        require(active[name] == slots, f"{name}: wrong Android flags on slots {active[name] ^ slots}")
    print(f"PASS Android flags for {len(files)} native providers", flush=True)


def check_links(package, work):
    clang = android_ndk(package) / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe"
    for abi, (_, triple) in ANDROID.items():
        if (package / "libs").is_dir():
            archives = [package / "libs" / name / f"native/android-{abi}" / f"lib{name}_static.a"
                        for name in MANIFEST["android"]]
        else:
            lib = package / f"static_lib/android-{abi}"
            archives = [lib / f"lib{name}_static.a" for name in MANIFEST["android"]]
        # Pull even unreferenced objects to expose missing system imports, duplicate
        # Rust runtimes and incompatible targets that ordinary dead stripping hides.
        run(clang, "--target=" + triple, "-shared", "-static-libstdc++",
            "-Wl,--no-undefined,--whole-archive", *archives, "-Wl,--no-whole-archive",
            "-landroid", "-llog", "-ldl", "-lm", "-o", work / f"extensions-{abi}.so",
            cwd=work, timeout=180)
        print(f"PASS {abi}: {len(archives)} native extensions linked together", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "bin")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--device", help="ADB serial, defaults to the only online device")
    mode.add_argument("--link-only", action="store_true", help="do not run the examples on an Android device")
    args = parser.parse_args()
    clear_toolchain_overrides()
    package = args.bin.resolve()
    with build_directory() as temp:
        probe(package, Path(temp))
        check_links(package, Path(temp))
    if args.link_only:
        return
    for stem, expected in (("linux_support_demo", SUPPORT_EXPECTED),
                           ("erpc_modern_demo", b"ERPC_MODERN_V21_ALL_PASS")):
        require(stem in EXAMPLES, f"missing example key: {stem}")
        project = package / "examples" / Path(EXAMPLES[stem])
        require(project.is_file(), f"missing example project: {project}")
        name, raw = android_output(package, args.device, project)
        ok = raw == expected if stem == "linux_support_demo" else raw.rstrip().endswith(expected)
        require(ok, f"{name} {project.name}: {raw[-500:]!r}")
        print(f"PASS {name} {project.name}", flush=True)


if __name__ == "__main__":
    main()
