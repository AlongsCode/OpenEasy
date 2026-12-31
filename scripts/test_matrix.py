"""Run Windows / WSL compiler regression checks with an isolated output directory per build."""
import argparse
import json
import os
import subprocess
import sys
import tempfile
import time
from contextlib import contextmanager
from pathlib import Path

from verify_release import elf, pe, require, validate


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = json.loads((ROOT / "scripts/thirdrt.json").read_text(encoding="utf-8"))
THIRDRT_EXAMPLES = {
    "eImgConverter_demo",
    "iconv_demo",
    "WNet_demo",
    "EInterProcess_demo",
    "linux_support_demo",
}


def load_examples(manifest):
    example_keys = manifest.get("example_keys")
    if example_keys:
        return {key: f"{folder}/{folder}.eproj" for key, folder in example_keys.items()}
    return {Path(src).stem: name for src, name in manifest.get("examples", {}).items() if src.endswith(".e")}


EXAMPLES = load_examples(MANIFEST)
SUPPORT_EXPECTED = ("LOCK=真 NODE=42 BIG=1000000000000000000000000000000 CN=Easy XML=真 "
                    "RX=真 OPEN=真 SQL=真 FMT=0042 MD5=900150983cd24fb0d6963f7d28e17f72 "
                    "BUF=5 LEAP=2 DATE=2024年2月10日 ZODIAC=龙").encode("utf-8")
TARGETS = {
    "win32-dynamic": [],
    "win64-dynamic": ["--x64"],
    "win32-static": ["--static"],
    "win64-static": ["--x64", "--static"],
    "linux-x64-glibc": ["--linux-x64", "--static"],
}
LINUX = {"bmp_operate_demo", "ecompress_demo", "ecompress_async_demo", "erpc_modern_demo",
         "internet_v3_fullstack_demo", "json_struct_attrs_demo", "modern_flow_demo"}


def run(*args, cwd=ROOT, timeout=120, env=None):
    proc = subprocess.run(args, cwd=cwd, env=env, input=b"\n", capture_output=True, timeout=timeout)
    if proc.returncode:
        log = (proc.stdout + proc.stderr).decode("utf-8", errors="replace")
        raise RuntimeError(f"{args} returned {proc.returncode}\n{log[-2000:]}")
    return proc.stdout


@contextmanager
def build_directory():
    temp = tempfile.TemporaryDirectory(dir=ROOT, prefix="temp_matrix_")
    try:
        yield temp.name
    finally:
        # WSL may briefly hold the working directory after its child exits.
        for attempt in range(6):
            try:
                temp.cleanup()
                break
            except PermissionError as error:
                if getattr(error, "winerror", None) != 32 or attempt == 5:
                    raise
                time.sleep(0.05 * (2 ** attempt))


def wsl_path(path):
    return run("wsl.exe", "--exec", "wslpath", "-a", path).decode().strip()


@contextmanager
def built_program(package, project, target):
    flags = TARGETS[target]
    linux = "--linux-x64" in flags
    dynamic = "--static" not in flags
    with build_directory() as temp:
        cwd = Path(temp)
        exe = cwd / ("program" if linux else "program.exe")
        options = [*flags, "--toolchain", package] if flags else []
        run(package / "easycl/easycl.exe", "compile", project, *options, "-o", exe, cwd=cwd)
        if linux:
            elf(exe.read_bytes(), True)
            command = ["wsl.exe", "--exec", "./program"]
        else:
            machine = 0x8664 if "--x64" in flags else 0x14C
            pe(exe.read_bytes(), machine, False)
            core = cwd / "ert.fne"
            require(core.exists() == dynamic, f"{target}: unexpected ERT deployment")
            require(not (cwd / "krnln.fne").exists(), f"{target}: old runtime deployed")
            if dynamic:
                pe(core.read_bytes(), machine, True)
            command = [exe]
        yield cwd, command


def compile_case(package, project, target, legacy=False, expected=None):
    with built_program(package, project, target) as (cwd, command):
        if project.name == Path(EXAMPLES["json_struct_attrs_demo"]).name:
            run(sys.executable, "-X", "utf8", ROOT / "easycl/tests/json_struct_smoke.py", *command, cwd=cwd)
        if expected is not None:
            raw = run(*command, cwd=cwd)
            require(raw == expected, f"{target}: {project.name} expected {expected!r}, got {raw!r}")
            if target == "linux-x64-glibc" and project.name == Path(EXAMPLES["linux_support_demo"]).name:
                sysroot = package / "sysroot/linux-x64-glibc"
                if not sysroot.is_dir():
                    sysroot = package / "static_lib/linux-x64-glibc"
                lib = wsl_path(sysroot)
                raw = run("wsl.exe", "--exec", f"{lib}/ld-linux-x86-64.so.2",
                          "--library-path", lib, "./program", cwd=cwd)
                require(raw == expected, f"glibc 2.28: {project.name} got {raw!r}")
        if project.name == Path(EXAMPLES["eImgConverter_demo"]).name:
            signatures = {
                "jpg": b"\xff\xd8", "bmp": b"BM", "tif": b"II*\0", "png": b"\x89PNG",
                "ppm": b"P6", "pgm": b"P5", "pbm": b"P1", "pcx": b"\x0a\x05",
                "pic": b"\x53\x80\xf6\x34", "sgi": b"\x01\xda",
            }
            for ext, signature in signatures.items():
                data = (cwd / f"转换示例.{ext}").read_bytes()
                require(data.startswith(signature), f"{target}: incorrect {ext} signature")
        if legacy:
            raw = run(*command, cwd=cwd)
            require(any("XP=真 SQL=1 RESET=真".encode(enc) in raw for enc in ("gbk", "utf-8")),
                    f"{target}: unexpected legacy output {raw!r}")
    print(f"PASS {target:16} {project.name}", flush=True)


def check_strings(value):
    if isinstance(value, str):
        require("\x00" not in value, "unexpected NUL in exported JSON")
    elif isinstance(value, list):
        for item in value:
            check_strings(item)
    elif isinstance(value, dict):
        for key, item in value.items():
            check_strings(key)
            check_strings(item)


def verify_source(cli, project):
    for mode in ([], ["--json"]):
        content = run(cli, "source", project, *mode).decode("utf-8-sig")
        if mode:
            check_strings(json.loads(content))
        require(content and "\x00" not in content, f"bad source text in {project.name}")


def clear_toolchain_overrides():
    for key in ("EASY_LIB_DIR", "EASYCORE_CORE_LIB", "EASY_FNE_HOST32", "EASY_FNE_HOST64",
                "EASY_TOOLCHAIN_ROOT", "EASYCORE_LEGACY_LIB_DIR"):
        os.environ.pop(key, None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "bin")
    parser.add_argument("--without-migration", action="store_true", help="test a release without conversion tools")
    parser.add_argument("--full", action="store_true", help="compile all supported example/target pairs")
    parser.add_argument("--ide-test", type=Path, help="also run easy_ide_core_test.exe")
    parser.add_argument("--corpus", type=Path, help="also parse and decompile a read-only directory of historical projects")
    args = parser.parse_args()
    if args.corpus and not args.ide_test:
        parser.error("--corpus requires --ide-test")
    package = args.bin.resolve()
    validate(package, without_migration=args.without_migration)
    clear_toolchain_overrides()
    cli = package / "easycl/easycl.exe"
    examples = package / "examples"
    require(LINUX <= EXAMPLES.keys(), "missing Linux examples")
    count = 0
    for key, rel_path in EXAMPLES.items():
        if key in THIRDRT_EXAMPLES:
            continue
        if not args.full and key != "json_struct_attrs_demo":
            continue
        project = examples / rel_path
        android_only = key.startswith("universal_android_") or key == "android_exports"
        if android_only:
            run(cli, "check", project, "--android-x64")
        else:
            run(cli, "check", project)
        verify_source(cli, project)
        if key == "android_exports":
            # AAR signatures are checked against Java. The device test is in easycl/tests/android_aar.py.
            continue
        if android_only:
            for desktop in ("--x64", "--linux-x64"):
                result = subprocess.run([cli, "check", project, desktop], capture_output=True, timeout=30)
                require(result.returncode and b"10201" in result.stderr and b"Android" in result.stderr,
                        f"Android commands leaked to {desktop}")
            continue
        for target in TARGETS:
            if target.startswith("linux") and key not in LINUX and not key.startswith("universal_"):
                continue
            compile_case(package, project, target)
            count += 1
    # Calls execute left-to-right before variable reads. Check both operator
    # and variadic forms, integer widths, signed zero and three catch paths.
    divmod_output = (b"72|72|842|6|2|3|2|16|2|1.5|3.5|4|8|9007199254740993|1|-1|"
                     b"-9223372036854775807|-9223372036854775808|-2147483648|0|128|1|-1|3")
    divmod_project = ROOT / "easycl/tests/data/divmod.e"
    run(cli, "check", divmod_project)
    for target in TARGETS:
        compile_case(package, divmod_project, target, expected=divmod_output)
    # Command and six operators must agree on empty strings, prefixes, high
    # bytes produced by 字符(), and differences near vector and page boundaries.
    text_project = ROOT / "easycl/tests/data/text_compare.e"
    run(cli, "check", text_project)
    for target in TARGETS:
        compile_case(package, text_project, target, expected=b"OK")
    # Run the same 14-library example on Windows, WSL and packaged glibc 2.28.
    project = examples / EXAMPLES["linux_support_demo"]
    run(cli, "check", project)
    verify_source(cli, project)
    expected = SUPPORT_EXPECTED
    for target in TARGETS:
        compile_case(package, project, target, expected=expected)
    if args.full:
        print(run(sys.executable, "-B", "-X", "utf8", ROOT / "scripts/test_semantics.py",
                  "--bin", package, "--desktop-only").decode().strip())
        names = MANIFEST["linux"]
        sysroot = package / "sysroot/linux-x64-glibc"
        if not sysroot.is_dir():
            sysroot = package / "static_lib/linux-x64-glibc"
        lib = wsl_path(sysroot)
        print(run("wsl.exe", "--exec", "bash", "scripts/check-linux-libs.sh", lib,
                  *names, timeout=300).decode().strip().splitlines()[-1])
    # Run the shipped FNE example against all dynamic and static outputs.
    fne_projects = {
        key: examples / EXAMPLES[key]
        for key in ("iconv_demo", "EInterProcess_demo", "eImgConverter_demo", "WNet_demo")
    }
    for fne_project in fne_projects.values():
        run(cli, "check", fne_project)
        verify_source(cli, fne_project)
    for target in TARGETS:
        compile_case(package, fne_projects["iconv_demo"], target,
                     expected="GBK=4 UTF8=中文".encode("utf-8"))
        compile_case(package, fne_projects["EInterProcess_demo"], target,
                     expected=b"IPC=OpenEasy")
        compile_case(package, fne_projects["eImgConverter_demo"], target,
                     expected=b"jpg=1 bmp=1 tif=1 png=1 ppm=1 pgm=1 pbm=1 pcx=1 pic=1 sgi=1 ")
        if target.startswith("win"):
            compile_case(package, fne_projects["WNet_demo"], target,
                         expected=b"SPEED=4294967295 LEN=0")
    mobilec = package / "tools/openeasy-mobilec.exe"
    mobile_demo = examples / "移动端-液态玻璃起步演示"
    mobile_checks = 0
    if mobilec.is_file() and mobile_demo.is_dir():
        mobile_project = mobile_demo / "液态玻璃起步演示.eproj"
        if not mobile_project.is_file():
            mobile_project = next(mobile_demo.glob("*.eproj"), None)
        require(mobile_project is not None and mobile_project.is_file(),
                f"missing .eproj in {mobile_demo}")
        for target in ("android", "harmony"):
            run(mobilec, "check", mobile_project, "--target", target)
            print(f"PASS mobile-{target:9} {mobile_project.name}", flush=True)
            mobile_checks += 1
    if not args.without_migration:
        with build_directory() as tmp:
            def migrate(source):
                output = Path(tmp) / source.name
                target_dir = package / "libs" if (package / "libs").is_dir() else package / "lib/win32"
                run(package / "easy_migrate.exe", "convert", source,
                    "--legacy-dir", package / "ToBeDel", "--target-dir", target_dir,
                    "--out", output, cwd=package)
                return output

            for encoding, exports in (("gbk", ("越甲", "越乙")), ("utf8", ("越𠮷", "越𠀀"))):
                project = ROOT / f"easycl/tests/data/dll_exports_{encoding}.e"
                project = migrate(project)
                run(cli, "check", project)
                text = run(cli, "source", project).decode("utf-8-sig")
                for name, value in zip(exports, (27, 53)):
                    require(f".子程序 {name}, 整数型, 公开" in text and f"返回 ({value})" in text,
                            f"lost {encoding} symbol {name!r}")
                print(f"PASS {project.name}")
            for stem in ("mysql_xplib", "xplib_mysql"):
                project = migrate(ROOT / f"thirdrt/xplib/tests/{stem}.e")
                for target in TARGETS:
                    if target.startswith("win"):
                        compile_case(package, project, target, legacy=True)
    if args.ide_test:
        if (package / "libs").is_dir():
            os.environ["EASYCORE_CORE_LIB"] = str(package / "libs/ert/native/win64/ert.fne")
            os.environ["EASY_LIB_DIR"] = str(package / "libs")
        else:
            os.environ["EASYCORE_CORE_LIB"] = str(package / "lib/win64/ert.fne")
            os.environ["EASY_LIB_DIR"] = str(package / "lib/win64")
        for bits in ("32", "64"):
            os.environ[f"EASY_FNE_HOST{bits}"] = str(package / f"easy_fne_host{bits}.exe")
        os.environ["EASYCL_PATH"] = str(cli)
        corpus = ["--corpus", args.corpus.resolve()] if args.corpus else []
        with tempfile.TemporaryDirectory(prefix="temp_ide_tests_") as tmp:
            os.environ["TEMP"] = os.environ["TMP"] = tmp
            log = run(args.ide_test.resolve(), *corpus, cwd=package, timeout=300)
        for line in log.decode("utf-8", errors="replace").splitlines():
            if "corpus=" in line:
                print(line)
        require(b"RESULT=PASS" in log, "IDE core tests failed")
        print("PASS IDE core")
    mobile_summary = f", {mobile_checks} mobile checks" if mobile_checks else ""
    print(f"PASS {count} example builds, {len(TARGETS)} divmod runs, "
          f"{len(TARGETS)} text comparison runs, {len(TARGETS)} iconv runs, "
          f"{len(TARGETS)} eImgConverter runs, {len(TARGETS)} EInterProcess runs, 4 WNet runs, 8 legacy builds, 2 encoding fixtures{mobile_summary}")


if __name__ == "__main__":
    main()
