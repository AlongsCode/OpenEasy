"""Run one Easy source against the same expected UTF-8 output on Windows, WSL and Android."""
import argparse
from difflib import unified_diff
import hashlib
import os
from pathlib import Path
import uuid

import android_adb
from test_matrix import ROOT, TARGETS, build_directory, built_program, clear_toolchain_overrides, run
from verify_release import require


PROJECT = ROOT / "easycl/tests/data/semantics.e"
ANDROID = {
    "x86_64": ("--android-x64", "x86_64-linux-android28"),
    "arm64-v8a": ("--android-arm64", "aarch64-linux-android28"),
    "armeabi-v7a": ("--android-armv7a", "armv7a-linux-androideabi28"),
}


def android_ndk(package):
    ndk = os.getenv("ANDROID_NDK_HOME") or os.getenv("ANDROID_NDK_ROOT")
    hint = package / "tools/android-ndk.path"
    if not ndk and hint.is_file():
        ndk = hint.parent / hint.read_text(encoding="utf-8-sig").strip()
    ndk = Path(ndk or package / "tools/android-ndk").resolve()
    clang = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    require(clang.is_file(), f"Set ANDROID_NDK_HOME, missing {clang}")
    return ndk


def android_output(package, device, project=PROJECT):
    sdk = Path(os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT") or
               Path(os.getenv("LOCALAPPDATA", Path.home())) / "Android/Sdk")
    serial = android_adb.select_device(sdk, device)
    adb = android_adb._adb(sdk, serial)
    abi = run(*adb, "shell", "getprop", "ro.product.cpu.abi", timeout=15).decode().strip()
    require(abi in ANDROID, f"{serial}: unsupported ABI {abi}")
    flag, triple = ANDROID[abi]
    ndk = android_ndk(package)
    clang = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"

    with build_directory() as temp:
        cwd = Path(temp)
        # The same entry used by the APK host, without a UI or logcat filtering.
        # All calculations and stdout writes stay in the Easy project.
        (cwd / "entry.c").write_text(
            "extern int easy_android_main(void);\nint main(void) { return easy_android_main(); }\n",
            encoding="ascii")
        run(package / "easycl/easycl.exe", "compile", project, flag, "--toolchain", package,
            "-o", "libsemantic.so", cwd=cwd, env={**os.environ, "ANDROID_NDK_HOME": str(ndk)})
        run(clang, "--target=" + triple, "entry.c", "-L.", "-lsemantic", "-Wl,-rpath,$ORIGIN",
            "-o", "probe", cwd=cwd)
        remote = "/data/local/tmp/oe-sem-" + uuid.uuid4().hex
        run(*adb, "shell", "mkdir", remote, timeout=15)
        try:
            run(*adb, "push", "libsemantic.so", "probe", remote + "/", cwd=cwd, timeout=30)
            run(*adb, "shell", "chmod", "700", remote + "/probe", timeout=15)
            return f"android-{abi} ({serial})", run(*adb, "shell", remote + "/probe", timeout=30)
        finally:
            run(*adb, "shell", "rm", "-f", remote + "/probe", remote + "/libsemantic.so", timeout=10)
            run(*adb, "shell", "rmdir", remote, timeout=10)


def compare(expected, outputs):
    # Group equal results so a shared runtime bug produces just one diff.
    groups = {}
    for target, raw in outputs.items():
        text = raw.decode("utf-8").replace("\r\n", "\n")
        groups.setdefault(text, []).append(target)
    for text, targets in groups.items():
        names = ", ".join(targets)
        if text == expected:
            print(f"PASS {names}")
        else:
            print("".join(unified_diff(expected.splitlines(True), text.splitlines(True),
                                       "semantics.expected", names, n=0)))
    if len(groups) != 1 or expected not in groups:
        failed = len(outputs) - len(groups.get(expected, []))
        raise SystemExit(f"FAIL {failed}/{len(outputs)} targets differ from semantics.expected")
    print(f"PASS {len(expected.splitlines())} checks x {len(outputs)} targets")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "bin")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--device", help="ADB serial, defaults to the only online device")
    mode.add_argument("--desktop-only", action="store_true", help="run the five Windows/WSL builds only")
    args = parser.parse_args()
    package = args.bin.resolve()
    clear_toolchain_overrides()
    source = PROJECT.read_bytes()
    expected = PROJECT.with_suffix(".expected").read_text(encoding="utf-8")
    require(source and expected.strip(), "missing semantics fixture or expected output")
    print(f"{PROJECT.name} SHA-256 {hashlib.sha256(source).hexdigest()}", flush=True)
    outputs = {}
    for target in TARGETS:
        with built_program(package, PROJECT, target) as (cwd, command):
            outputs[target] = run(*command, cwd=cwd, timeout=30)
    if not args.desktop_only:
        name, output = android_output(package, args.device)
        outputs[name] = output
    require(PROJECT.read_bytes() == source, "semantics.e changed during test")
    compare(expected, outputs)


if __name__ == "__main__":
    main()
