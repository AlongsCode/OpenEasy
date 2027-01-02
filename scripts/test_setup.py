"""Exercise the actual installer without creating registry entries or shortcuts."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZipFile

from verify_release import elf, pe, validate


def verify_setup(setup, without_migration):
    with tempfile.TemporaryDirectory(prefix="EasyMaxCore 安装 ") as tmp:
        target = Path(tmp) / "测试 EasyMaxCore"
        subprocess.run([setup, "--extract", target], check=True)
        if any(p.name.startswith(".easymaxcore-") for p in Path(tmp).iterdir()):
            raise RuntimeError("Fresh install left a staging directory")
        files = validate(target, without_migration=without_migration)
        stub = target / "Uninstall.exe"
        installed = {p for p in target.rglob("*") if p.is_file()}
        if installed != {*files, stub}:
            raise RuntimeError("Unexpected files in the installation")
        # A clean SDK / zero-VS / zero-PATH environment must not pick up developer tools.
        strip_env = {
            "ANDROID_NDK_HOME", "ANDROID_NDK_ROOT",
            "EASYCORE_CLANG", "EASYCORE_LLD", "EASYCORE_LLD_LINK",
            "EASYCORE_LIB_DIR", "EASYCORE_HOME",
            "EASY_LIB_DIR", "EASYCORE_CORE_LIB", "EASY_FNE_HOST32", "EASY_FNE_HOST64",
            "EASY_TOOLCHAIN_ROOT", "EASYCORE_LEGACY_LIB_DIR",
            "VSINSTALLDIR", "VCTOOLSINSTALLDIR", "WINDOWSSDKDIR",
            "WINDOWSSDKLIBVERSION", "LIB", "LIBPATH", "LINK", "_LINK_", "INCLUDE",
        }
        env = {k: v for k, v in os.environ.items() if k.upper() not in strip_env}
        env["ANDROID_HOME"] = str(Path(tmp) / "空 SDK")
        system_root = os.environ.get("SystemRoot") or os.environ.get("WINDIR") or r"C:\Windows"
        env["PATH"] = f"{system_root}\\System32;{system_root}"
        cli = target / "easycl/easycl.exe"
        sample = target / "examples/全平台-计数器/全平台-计数器.eproj"
        subprocess.run([cli, "check", sample, "--x64"], check=True, cwd=target, env=env)
        manager = target / "tools/easy_toolchain.exe"
        def check_tools(platform):
            return subprocess.run([manager, "--check", "--select", platform], cwd=tmp,
                                  env=env, capture_output=True, encoding="utf-8", timeout=20)
        android = check_tools("android")
        if (android.returncode != 1 or "Android NDK" not in android.stdout
                or "Android SDK Platform" not in android.stdout or "MSVC" in android.stdout):
            raise RuntimeError(f"Expected missing Android components: {android.stdout}")
        desktop = check_tools("windows,linux")
        if (desktop.returncode not in (0, 1) or "MSVC" not in desktop.stdout
                or "glibc 2.28" not in desktop.stdout or "Android NDK" in desktop.stdout
                or "VC++ 运行库" in desktop.stdout):
            raise RuntimeError(f"Unexpected desktop scan: {desktop.stdout}")
        llvm_lines = [line for line in desktop.stdout.splitlines() if "LLVM · Clang / LLD" in line]
        expected_llvm = (target / "tools/llvm/bin").resolve()
        llvm_detail = llvm_lines[0].split("    ", 1)[1].strip() if (len(llvm_lines) == 1 and "    " in llvm_lines[0]) else ""
        llvm_path_text = llvm_detail.rsplit("·", 1)[-1].strip()
        if (len(llvm_lines) != 1 or not llvm_lines[0].startswith("✓")
                or not llvm_path_text
                or Path(llvm_path_text).resolve() != expected_llvm):
            raise RuntimeError(f"Expected bundled LLVM ready at {expected_llvm}: {desktop.stdout}")
        if check_tools("unknown").returncode != 2 or Path(env["ANDROID_HOME"]).exists():
            raise RuntimeError("Invalid platform accepted or read-only scan created SDK files")
        # Out-of-the-box compilation without VS/WinSDK/system LLVM on PATH (outside target).
        compile_root = Path(tmp) / "compile_test"
        for subdir, flags, out_name, verifier in (
            ("win32", [], "counter_x86.exe", lambda data: pe(data, 0x14C, False)),
            ("win64", ["--x64"], "counter_x64.exe", lambda data: pe(data, 0x8664, False)),
            ("linux", ["--linux-x64", "--static"], "counter_linux", lambda data: elf(data, True)),
        ):
            out_dir = compile_root / subdir
            out_dir.mkdir(parents=True, exist_ok=True)
            out_bin = out_dir / out_name
            proc = subprocess.run(
                [cli, "compile", sample, *flags, "--toolchain", target, "-o", out_bin],
                cwd=out_dir, env=env, capture_output=True, timeout=120,
            )
            if proc.returncode:
                log = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")
                raise RuntimeError(f"Out-of-box {subdir} compile failed ({proc.returncode}):\n{log[-2000:]}")
            verifier(out_bin.read_bytes())
        personal = target / "examples/我的文件.txt"
        personal.write_bytes(b"keep")
        # Simulate an older release: a managed file has different old bytes and
        # the installed manifest records those old bytes as installer-owned.
        # Re-running the new installer must replace it instead of refusing.
        managed = target / "ERT.md"
        release_bytes = managed.read_bytes()
        manifest_file = target / "ert-manifest.json"
        release_manifest = manifest_file.read_bytes()
        records = json.loads(release_manifest)
        old_bytes = b"older EasyMaxCore release\n"
        old_digest = hashlib.sha256(old_bytes).hexdigest().upper()
        managed.write_bytes(old_bytes)
        for record in records:
            if record["path"] == "ERT.md":
                record["sha256"] = old_digest
                break
        else:
            raise RuntimeError("ERT.md is missing from the release manifest")
        manifest_file.write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")
        if subprocess.run([setup, "--extract", target]).returncode:
            raise RuntimeError("Installer did not upgrade an existing release")
        if any(p.name.startswith(".easymaxcore-") for p in Path(tmp).iterdir()):
            raise RuntimeError("Upgrade left a staging directory")
        validate(target, without_migration=without_migration)
        if managed.read_bytes() != release_bytes or personal.read_bytes() != b"keep":
            raise RuntimeError("Upgrade did not replace managed bytes or preserve user files")
        # An unowned file occupying a new release path is a conflict; the
        # install must not replace it. Drop one entry from the old manifest to
        # simulate a user file at a path the new release now wants.
        records = json.loads(manifest_file.read_text(encoding="utf-8"))
        records = [r for r in records if r["path"] != "ERT.md"]
        conflicted_manifest = (json.dumps(records, indent=2) + "\n").encode("utf-8")
        manifest_file.write_bytes(conflicted_manifest)
        if not subprocess.run([setup, "--extract", target]).returncode:
            raise RuntimeError("Installer replaced an unowned file at a managed path")
        if (managed.read_bytes() != release_bytes or personal.read_bytes() != b"keep" or
                manifest_file.read_bytes() != conflicted_manifest):
            raise RuntimeError("Rejected conflict changed the existing installation")
        manifest_file.write_bytes(release_manifest)
        # A modified installer-owned file is a conflict in strict --extract mode...
        changed = target / "ERT.md"
        changed.write_bytes(b"changed")
        if not subprocess.run([setup, "--extract", target]).returncode:
            raise RuntimeError("Installer overwrote a modified managed file")
        if changed.read_bytes() != b"changed" or personal.read_bytes() != b"keep":
            raise RuntimeError("Rejected upgrade changed existing user data")
        # ...and succeeds cleanly with --extract-overwrite (e.g. after online auto-update),
        # replacing release files while still preserving user files.
        changelog = target / "CHANGELOG.md"
        changelog.write_bytes(b"online-updated changelog\n")
        if subprocess.run([setup, "--extract-overwrite", target]).returncode:
            raise RuntimeError("Installer --extract-overwrite failed over modified release files")
        validate(target, without_migration=without_migration)
        if changed.read_bytes() != release_bytes or personal.read_bytes() != b"keep":
            raise RuntimeError("Overwrite install did not restore release files or preserve user data")
        # Re-modify ERT.md before uninstall to verify uninstaller still preserves modified files.
        changed.write_bytes(b"changed")
        helper = Path(tmp) / "remove.exe"
        shutil.copyfile(stub, helper)
        subprocess.run([helper, "--silent-remove", target], check=True, cwd=tmp)
        if {p for p in target.rglob("*") if p.is_file()} != {personal, changed} or (
                personal.read_bytes(), changed.read_bytes()) != (b"keep", b"changed"):
            raise RuntimeError("Uninstallation did not preserve user data")
        # A valid ZIP with a substituted index must never be promoted.
        with ZipFile(helper, "a") as archive:
            archive.writestr("bin/ert-manifest.json", b"[]")
        invalid = Path(tmp) / "invalid"
        if not subprocess.run([helper, "--extract", invalid]).returncode or invalid.exists():
            raise RuntimeError("Installer accepted a modified manifest")
    print("PASS setup: install, upgrade, conflict refusal, manifest, zero-VS compile (win32/win64/linux), toolchain detection, uninstall, tamper refusal")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("setup", type=Path)
    parser.add_argument("--without-migration", action="store_true")
    args = parser.parse_args()
    verify_setup(args.setup.resolve(), args.without_migration)
