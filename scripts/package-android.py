"""Build a signed OpenEasy debug APK from an EasyCL project or Android application library."""
import argparse
from contextlib import contextmanager
import importlib.util
import json
import sys
import os
from pathlib import Path
import re
import time
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
installed = Path(__file__).resolve().parent.name == "tools"
HOST = ROOT / ("tools/android-host" if installed else "ide_algui/algui/examples/mobile/android")
sys.dont_write_bytecode = True
import android_adb
from android_project import launcher_icon, load_settings
from java_libraries import JavaLibraries
from android_aar import ANDROID, AndroidArchives, placeholder

ACTIVITY = "org.alongscode.openeasy.MainActivity"
spec = importlib.util.spec_from_file_location("algui_packaging", HOST / "package_apk.py")
mobile = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mobile)
if installed:
    mobile.ROOT = ROOT / "licenses/AlGUI"


@contextmanager
def scratch(prefix, directory):
    temp = tempfile.TemporaryDirectory(prefix=prefix, dir=directory)
    try:
        yield Path(temp.name).resolve()
    finally:
        # Windows scanners and the Gradle daemon can briefly hold APKs open.
        # Failure to remove a scratch file must not hide the build result.
        for attempt in range(10):
            try:
                temp.cleanup()
                break
            except OSError as error:
                busy = isinstance(error, PermissionError) or getattr(error, "winerror", 0) in (32, 145)
                if not busy or attempt == 9:
                    print(f"Cannot clean temporary APK files: {error}", file=sys.stderr)
                    break
                time.sleep(0.2)


def run(*cmd):
    subprocess.run(cmd, check=True)


def run_java_tool(prefix, args, argfile, *, javac=False):
    # A deep Maven graph can exceed CreateProcess's 32K UTF-16 command line.
    if len(subprocess.list2cmdline([*prefix, *args]).encode("utf-16le")) < 60000:
        run(*prefix, *args)
        return
    # javac tokenizes quoted arguments; D8 expects one literal path/argument per line.
    lines = [os.fspath(arg) for arg in args]
    if any("\n" in line or "\r" in line for line in lines):
        raise ValueError("A Java tool argument contains a newline")
    if javac:
        lines = [json.dumps(line, ensure_ascii=False) for line in lines]
    argfile.write_text("\n".join(lines) + "\n", encoding="utf-8")
    run(*prefix, "@" + str(argfile))


def find_ndk(root, sdk):
    override = os.getenv("ANDROID_NDK_HOME") or os.getenv("ANDROID_NDK_ROOT")
    if override:
        return Path(override).resolve()
    bundled = root / "tools/android-ndk"
    if bundled.is_dir():
        return bundled.resolve()
    if any((sdk / "ndk").glob("[0-9]*/source.properties")):
        return mobile.newest(sdk / "ndk", "[0-9]*")
    # Optional machine-local setting. It is never included in the release archive.
    hint = root / "tools/android-ndk.path"
    if hint.is_file():
        return (hint.parent / hint.read_text(encoding="utf-8-sig").strip()).resolve()
    raise SystemExit("Install NDK (Side by side) in Android SDK Manager or set ANDROID_NDK_HOME.")


def check_stop(args):
    if args.adb_stop_file and args.adb_stop_file.exists():
        raise SystemExit(0)


def host_manifest(args, work, libraries, abi, java):
    ET.register_namespace("android", ANDROID[1:-1])
    xml = ET.parse(HOST / "AndroidManifest.xml")
    xml.getroot().set("package", args.app_id)
    xml.getroot().set(ANDROID + "versionCode", str(args.version_code))
    xml.getroot().set(ANDROID + "versionName", args.version_name)
    declared = {node.get(ANDROID + "name") for node in xml.findall("uses-permission")}
    for permission in sorted(libraries.permissions - declared):
        print(f"Java EDK request: {permission}", flush=True)
        xml.getroot().insert(0, ET.Element("uses-permission", {ANDROID + "name": permission}))
    application = xml.find("application")
    application.set(ANDROID + "label", args.label)
    activity = application.find("activity")
    activity.set(ANDROID + "name", ACTIVITY)
    activity.set(ANDROID + "configChanges", "orientation|screenSize|keyboardHidden")
    archives = AndroidArchives(libraries.aars, abi, mobile.native_abi)
    if args.adb_debug:
        application.set(ANDROID + "debuggable", "true")
    if args.icon:
        parent = work / "icons"
        launcher_icon(args.icon, parent / "res", application)
        if args.backend == "light":
            archives.resources.append((parent, [p.relative_to(parent).as_posix()
                                               for p in parent.rglob("oe_launcher.*")]))
    manifest = archives.merge_manifest(xml, work, java, args.manifest_overlay, args.manifest_placeholder)
    return archives, manifest


def build_light(work, libraries, archives, manifest, app, abi, java, tools, raw, android_jar, payload):
    aapt = tools / "aapt2"
    subprocess.run([aapt, "link", "-I", android_jar, "--manifest", manifest.name, "-o", raw.name,
                    *archives.link_options(aapt, work)], cwd=work, check=True)
    libraries.sources.extend(sorted((work / "generated").rglob("R.java")))
    classes, dex = work / "classes", work / "dex"
    classes.mkdir()
    dex.mkdir()
    classpath = os.pathsep.join(map(str, (android_jar, *libraries.jars)))
    run_java_tool([java / "javac", "-J-Dfile.encoding=UTF-8"],
                  ["--release", "8", "-proc:none", "-processorpath", classes, "-encoding", "UTF-8",
                   "-classpath", classpath, "-d", classes, "-h", work, work / "MainActivity.java", *libraries.sources],
                  work / "javac.args", javac=True)
    header = next(work.glob("*MainActivity.h")).read_text(encoding="utf-8")
    for symbol in re.findall(r"Java_\w+", header):
        if symbol.encode("ascii") + b"\0" not in payload:
            raise SystemExit(f"The application is missing JNI export {symbol}")
    run_java_tool([java / "java", "-cp", tools / "lib/d8.jar", "com.android.tools.r8.D8"],
                  ["--debug", "--min-api", "28", "--lib", android_jar, "--output", dex,
                   *sorted(classes.rglob("*.class")), *libraries.jars], work / "d8.args")
    with zipfile.ZipFile(raw, "a") as apk:
        for file in sorted(dex.glob("classes*.dex")):
            apk.write(file, file.name, zipfile.ZIP_DEFLATED)
        for path, asset in libraries.notices:
            apk.write(path, asset, zipfile.ZIP_DEFLATED)
        mobile.add_notices(apk)
        apk.write(app, f"lib/{abi}/libeasy_app.so", zipfile.ZIP_STORED)
        archives.write_entries(apk)


def package(args, work):
    sdk = args.sdk
    tools = mobile.newest(sdk / "build-tools", "[0-9]*")
    java = Path(os.environ["JAVA_HOME"]) / "bin" if os.getenv("JAVA_HOME") else Path()
    check_stop(args)
    app = args.lib
    if args.project:
        if not args.abi:
            raise SystemExit("A project needs --abi x86_64, --abi arm64-v8a or --abi armeabi-v7a")
        ndk = find_ndk(args.toolchain, sdk)
        os.environ["ANDROID_NDK_HOME"] = str(ndk)
        app = work / "libeasy_app.so"
        arch = {
            "x86_64": "--android-x64",
            "arm64-v8a": "--android-arm64",
            "armeabi-v7a": "--android-armv7a",
        }[args.abi]
        origin = ["--source-origin", args.source_origin] if args.source_origin else []
        hooks = ["--source-debug", args.debug_token] if args.source_debug else []
        run(args.toolchain / "easycl/easycl.exe", "compile", args.project, "--static", arch,
            "--toolchain", args.toolchain, *origin, *hooks, "-o", app)
        strip = next((ndk / "toolchains/llvm/prebuilt").glob("*/bin/llvm-strip.exe"), None)
        if strip:
            run(strip, "--strip-debug", app)
    abi = mobile.native_abi(app)
    if args.abi and abi != args.abi:
        raise SystemExit(f"Expected {args.abi}, found {abi}")
    payload = app.read_bytes()
    raw, aligned, signed = (work / name for name in ("raw.apk", "aligned.apk", "signed.apk"))
    check_stop(args)
    libraries = JavaLibraries(args.toolchain, payload)
    needs_gradle = bool(libraries.gradle_scripts or args.gradle_script or args.gradle_file)
    if args.backend == "auto":
        args.backend = "gradle" if needs_gradle else "light"
    if args.backend == "light" and needs_gradle:
        raise ValueError("This project uses a Gradle plugin or SDK file. Choose --backend gradle or auto.")
    print(f"[Android] {args.backend} | {abi} | {args.app_id}", flush=True)
    if args.compile_sdk and not (sdk / f"platforms/android-{args.compile_sdk}/android.jar").is_file():
        raise ValueError(f"Missing Android SDK Platform {args.compile_sdk}")
    archives, manifest = host_manifest(args, work, libraries, abi, java)
    source = (HOST / "MainActivity.java").read_text(encoding="utf-8")
    source = source.replace("org.alongscode.algui.demo", "org.alongscode.openeasy")
    source = source.replace('"algui_demo"', '"easy_app"')
    (work / "MainActivity.java").write_text(libraries.activity(source), encoding="utf-8")
    if args.backend == "gradle":
        import android_gradle
        for method in re.findall(r"private static native \S+ (\w+)\(", source):
            symbol = "Java_" + ACTIVITY.replace(".", "_") + "_" + method
            if symbol.encode("ascii") + b"\0" not in payload:
                raise ValueError(f"The application is missing JNI export {symbol}")
        # Some native plugin tools (including protoc on Windows) misread Unicode
        # project paths. Keep their workspace independent of the final APK path.
        with scratch("oe-gradle-", os.getenv("EASY_GRADLE_TEMP")) as stage:
            android_gradle.build(args, work, libraries, archives, manifest, app, abi, java, tools,
                                 raw, mobile, stage)
    else:
        platform = (sdk / f"platforms/android-{args.compile_sdk}" if args.compile_sdk else
                    mobile.newest(sdk / "platforms", "android-[0-9]*"))
        build_light(work, libraries, archives, manifest, app, abi, java, tools, raw,
                    platform / "android.jar", payload)
    check_stop(args)
    run(tools / "zipalign", "-P", "16", "4", raw, aligned)
    # Use a dedicated development key. Never open or change a user's release key.
    key = args.debug_key or (Path.home() / ".android" / "openeasy-debug.p12")
    if not key.exists():
        key.parent.mkdir(parents=True, exist_ok=True)
        run(java / "keytool", "-genkeypair", "-alias", "openeasy", "-keystore", key,
            "-storetype", "PKCS12", "-storepass", "android", "-keypass", "android",
            "-keyalg", "RSA", "-keysize", "2048", "-validity", "3650", "-dname", "CN=OpenEasy Debug")
    sign = [java / "java", "-jar", tools / "lib/apksigner.jar"]
    run(*sign, "sign", "--ks", key, "--ks-key-alias", "openeasy", "--ks-pass", "pass:android",
        "--out", signed, aligned)
    run(*sign, "verify", signed)
    run(tools / "zipalign", "-c", "-P", "16", "4", signed)
    # The temporary directory is on the destination volume. Publish only after
    # signature and alignment verification. Windows scanners may briefly hold the file.
    for attempt in range(10):
        try:
            signed.replace(args.output)
            break
        except PermissionError:
            if attempt == 9:
                raise
            time.sleep(0.2)
    print(f"{args.output} ({abi}, debug)")
    return abi


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    inp = parser.add_mutually_exclusive_group(required=True)
    inp.add_argument("--lib", type=Path)
    inp.add_argument("--project", type=Path)
    inp.add_argument("--list-devices", action="store_true", help="List ADB serial, state and model")
    inp.add_argument("--adb-stop", action="store_true", help="Stop --app-id on the selected device")
    parser.add_argument("--abi", choices=("arm64-v8a", "armeabi-v7a", "x86_64"))
    parser.add_argument("--toolchain", type=Path, default=ROOT if installed else ROOT / "bin")
    parser.add_argument("--source-origin", type=Path)
    parser.add_argument("--app-id")
    parser.add_argument("--label")
    parser.add_argument("--default-label", help=argparse.SUPPRESS)
    parser.add_argument("--default-app-id", help=argparse.SUPPRESS)
    parser.add_argument("--icon", type=Path)
    parser.add_argument("--version-code", type=int)
    parser.add_argument("--version-name")
    parser.add_argument("--compile-sdk", type=int)
    parser.add_argument("--android-config", type=Path, help="Defaults to <project>.android.json")
    parser.add_argument("--backend", choices=("auto", "light", "gradle"))
    parser.add_argument("--offline", action="store_true", help="Use cached Gradle dependencies")
    parser.add_argument("--gradle-script", type=Path, help="Append a trusted Groovy script to build.gradle")
    parser.add_argument("--gradle-file", action="append", type=Path, default=[], help="Stage an SDK JSON file")
    parser.add_argument("--adb-debug", action="store_true", help="Deploy, start and follow app logcat")
    parser.add_argument("--source-debug", type=int, metavar="PORT", help=argparse.SUPPRESS)
    parser.add_argument("--debug-token", help=argparse.SUPPRESS)
    parser.add_argument("--debug-port", type=int, help="Forward a local TCP port to the app's JDWP endpoint")
    parser.add_argument("--adb-stop-file", type=Path, help="Stop when the IDE signals via this file")
    parser.add_argument("--manifest-overlay", type=Path, action="append", default=[], metavar="FILE",
                        help="Higher priority application manifest (repeatable, last has highest priority)")
    parser.add_argument("--manifest-placeholder", type=placeholder, action="append", default=[], metavar="NAME=VALUE",
                        help="Value for a manifest placeholder (repeatable, applicationId comes from --app-id)")
    parser.add_argument("--device", help="Optional explicit adb serial for installing and launching")
    fallback = Path(os.getenv("LOCALAPPDATA", Path.home())) / "Android/Sdk"
    parser.add_argument("--sdk", type=Path, default=os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT") or fallback)
    parser.add_argument("--debug-key", type=Path, default=os.getenv("EASY_ANDROID_DEBUG_KEY"))
    parser.add_argument("-o", "--output", type=Path)
    opts = parser.parse_args()
    opts.sdk = opts.sdk.resolve()
    if opts.list_devices:
        android_adb.print_devices(opts.sdk)
        sys.exit(0)
    if opts.adb_stop:
        android_adb.stop(opts.sdk, opts.app_id, opts.device)
        sys.exit(0)
    if opts.debug_port is not None and (not opts.adb_debug or not 1 <= opts.debug_port <= 65535):
        parser.error("--debug-port requires --adb-debug and a port in 1..65535")
    if opts.source_debug is not None or opts.debug_token is not None:
        if not (opts.project and opts.adb_debug and 1 <= (opts.source_debug or 0) <= 65535
                and re.fullmatch(r"[0-9a-f]{32}", opts.debug_token or "")):
            parser.error("Source debugging requires a project, --adb-debug and a valid IDE session")
    if not opts.output or opts.output.suffix.lower() != ".apk":
        parser.error("Expected an APK output path")
    opts.output.parent.mkdir(parents=True, exist_ok=True)
    try:
        load_settings(opts)
        with scratch(".oe-apk-", opts.output.resolve().parent) as work:
            abi = package(opts, work)
    except (ValueError, OSError, ET.ParseError) as error:
        raise SystemExit(f"Android: {error}") from error
    except subprocess.CalledProcessError as error:
        raise SystemExit(f"{error.cmd[0]} exited with status {error.returncode}") from error
    if opts.device or opts.adb_debug:
        android_adb.deploy(opts.sdk, opts.output, opts.app_id, ACTIVITY, abi, serial=opts.device,
                           debug=opts.adb_debug, debug_port=opts.debug_port, stop_file=opts.adb_stop_file,
                           source_port=opts.source_debug, token=opts.debug_token)
