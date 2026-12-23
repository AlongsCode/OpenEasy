"""Turn an already verified ERT release into an AlGUI installer."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import verify_release


def prepare(archive, build, index):
    with zipfile.ZipFile(archive) as z:
        if z.read("bin/ert-manifest.json") != index:
            raise ValueError("ZIP belongs to a different release")
        records = json.loads(index)
        expected = {"bin/" + item["path"] for item in records}
        if set(z.namelist()) != expected | {"bin/ert-manifest.json"} or len(z.infolist()) != len(records) + 1:
            raise ValueError("Unexpected ZIP entries")
        size = sum(z.getinfo(n).file_size for n in expected)
    digest = hashlib.sha256(index).hexdigest().upper()
    (build / "release.h").write_text(
        f'constexpr char index_hash[] = "{digest}";\n'
        f'constexpr unsigned long long installed_size = {size}ULL;\n'
        f'constexpr int release_files = {len(records)};\n', encoding="ascii")


def bundle(build, archive, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        pending = Path(tmp) / target.name
        with pending.open("xb") as out:
            for src in (build / "EasyMaxCoreSetup.exe", archive):
                with src.open("rb") as inp:
                    shutil.copyfileobj(inp, out, 1024 * 1024)
        with zipfile.ZipFile(pending) as check:
            check.read("bin/ert-manifest.json")
        os.replace(pending, target)
    with target.open("rb") as f:
        digest = hashlib.sha256()
        for data in iter(lambda: f.read(1 << 20), b""):
            digest.update(data)
    print(f"Setup: {target} ({target.stat().st_size:,} bytes)\nSHA-256: {digest.hexdigest()}")


def dev_environment():
    """Use the VS x64 toolset in a child process without changing the calling shell."""
    env = os.environ.copy()
    if env.get("VSCMD_ARG_TGT_ARCH") == "x64" and shutil.which("cl"):
        return env
    vswhere = Path(env["PROGRAMFILES(X86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    install = subprocess.check_output(
        [vswhere, "-latest", "-prerelease", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath", "-utf8"],
        encoding="utf-8-sig").strip()
    if not install:
        raise RuntimeError("Install Visual Studio C++ build tools (x86/x64)")
    env["OE_VS_CMD"] = str(Path(install) / "Common7/Tools/VsDevCmd.bat")
    output = subprocess.check_output('cmd.exe /d /u /c call "%OE_VS_CMD%" -arch=amd64 >nul && set',
                                     env=env, encoding="utf-16-le")
    for line in output.splitlines():
        name, sep, value = line.partition("=")
        if sep and name:
            env[name.upper()] = value
    return env


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "bin")
    parser.add_argument("--output", type=Path, default=ROOT / "dist/EasyMaxCoreSetup.exe")
    parser.add_argument("--without-migration", action="store_true")
    parser.add_argument("--exclude-lib", action="append", default=[], help="exclude bulky optional library binaries (keep lib.meta.json)")
    parser.add_argument("--slim", action="store_true", help="slim setup: omit btdownload binaries (installable via easy_pkg)")
    parser.add_argument("--zip", type=Path, help="also save the verified release ZIP to this new file")
    args = parser.parse_args()
    base, target = args.bin.resolve(), args.output.resolve()
    if target.suffix.lower() != ".exe" or target.is_relative_to(base):
        parser.error("Choose an .exe outside the release directory")
    exclude_libs = list(args.exclude_lib)
    if args.slim and "btdownload" not in {x.lower() for x in exclude_libs}:
        exclude_libs.append("btdownload")
    env = dev_environment()
    files = verify_release.validate(base, without_migration=args.without_migration, exclude_libs=exclude_libs)
    build = ROOT / "out/setup"
    build.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        archive = args.zip or Path(tmp) / "payload.zip"
        verify_release.package(base, files, archive)
        index_bytes = files[-1][1] if isinstance(files[-1], tuple) else (base / "ert-manifest.json").read_bytes()
        prepare(archive, build, index_bytes)
        env["RUSTFLAGS"] = "-C target-feature=+crt-static"
        subprocess.run(["cargo", "build", "--manifest-path", HERE / "Cargo.toml", "--release", "--locked",
                        "--target-dir", build / "cargo"], check=True, env=env)
        subprocess.run(["cmake", "-S", HERE, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"], check=True, env=env)
        subprocess.run(["cmake", "--build", build, "--target", "EasyMaxCoreSetup", "--parallel", "5"], check=True, env=env)
        bundle(build, archive, target)


if __name__ == "__main__":
    main()
