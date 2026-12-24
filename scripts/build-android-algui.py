"""Build the native AlGUI support library for EasyCL, using the installed Android NDK."""
import argparse
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ARCH = {
    "x86_64": "x86_64-linux-android",
    "arm64-v8a": "aarch64-linux-android",
    "armeabi-v7a": "armv7-linux-androideabi",
}


def build(args):
    abi, skia, ndk = args.abi, args.skia.resolve(), args.ndk.resolve()
    if (skia / ".skia-target").read_text().strip() != ARCH[abi]:
        raise SystemExit(f"Expected a Skia SDK for {ARCH[abi]}")
    prebuilt = ndk / "toolchains/llvm/prebuilt"
    suffix = ".exe" if os.name == "nt" else ""
    ar = next(prebuilt.glob(f"*/bin/llvm-ar{suffix}"), None)
    if not ar:
        raise SystemExit(f"Missing llvm-ar in {prebuilt}")
    src = ROOT / "thirdrt/algui"
    work = (args.build or src / f"build-android-{abi}").resolve()
    out = (args.out or src / f"out/android-{abi}").resolve()
    subprocess.run(["cmake", "-S", src, "-B", work, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                    f"-DANDROID_ABI={abi}", "-DANDROID_PLATFORM=android-28",
                    "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON",
                    f"-DCMAKE_TOOLCHAIN_FILE={ndk.as_posix()}/build/cmake/android.toolchain.cmake",
                    f"-DALGUI_SKIA_LIB_DIR={skia.as_posix()}"], check=True)
    subprocess.run(["cmake", "--build", work, "--target", "algui_static",
                    "--parallel", str(args.jobs)], check=True)
    inputs = [work / "libalgui_static.a"]
    inputs.extend(work / "along" / f"libalgui{s}.a" for s in ("", "_lexbor", "_svg", "_yyjson"))
    inputs.extend(skia / f"lib{s}.a" for s in ("skia", "skparagraph", "skshaper", "skunicode_core", "skunicode_icu"))
    out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=out) as temp:
        archive = Path(temp) / "libalgui_static.a"
        subprocess.run([ar, "qcL", archive, *inputs], check=True)
        subprocess.run([ar, "s", archive], check=True)
        archive.replace(out / archive.name)
    print(out / "libalgui_static.a")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--abi", choices=ARCH, required=True)
    parser.add_argument("--skia", type=Path, required=True)
    parser.add_argument("--ndk", type=Path, default=os.getenv("ANDROID_NDK_HOME"),
                        required=not os.getenv("ANDROID_NDK_HOME"))
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--build", type=Path)
    build(parser.parse_args())
