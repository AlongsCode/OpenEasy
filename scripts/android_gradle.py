"""Optional Android Gradle Plugin backend. Use only explicitly installed or CLI-specified build code."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import xml.etree.ElementTree as ET
import zipfile

from android_aar import ANDROID

TEMPLATE = Path(__file__).resolve().parent / "gradle"
WRAPPER_SHA256 = "81a82aaea5abcc8ff68b3dfcb58b3c3c429378efd98e7433460610fecd7ae45f"


def _copy(source, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        if dest.read_bytes() != source.read_bytes():
            raise ValueError(f"Conflicting Gradle input {dest.name} from {source}")
        return
    shutil.copyfile(source, dest)


def _stage_resources(archives, libs):
    # Classes, assets, native binaries and the merged manifest are already staged
    # independently. Preserve each library's own namespace for AGP's R classes.
    for index, (directory, resources) in enumerate(archives.resources):
        package = ET.parse(directory / "AndroidManifest.xml").getroot().attrib["package"]
        with zipfile.ZipFile(libs / f"resources-{index}.aar", "w") as aar:
            aar.writestr("AndroidManifest.xml", f'<manifest package="{package}"/>')
            for name in resources:
                aar.write(directory / name, name)
            if directory in archives.symbols:
                aar.write(directory / "R.txt", "R.txt")


def build(args, work, libraries, archives, manifest, app, abi, java, tools, raw, mobile, project):
    wrapper = TEMPLATE / "gradle-wrapper.jar"
    if hashlib.sha256(wrapper.read_bytes()).hexdigest() != WRAPPER_SHA256:
        raise ValueError("Unexpected Gradle wrapper checksum. Refresh the OpenEasy toolchain.")
    if args.offline:
        home = Path(os.getenv("GRADLE_USER_HOME", Path.home() / ".gradle"))
        if not any((home / "wrapper/dists/gradle-8.13-bin").glob("*/gradle-8.13-bin.zip.ok")):
            raise ValueError("Gradle 8.13 is not cached. Build once without --offline.")
    if args.compile_sdk is None:
        platforms = [p.parent.name[8:] for p in (args.sdk / "platforms").glob("android-*/android.jar")]
        args.compile_sdk = max((int(v) for v in platforms if v.isdecimal() and 28 <= int(v) <= 36), default=None)
        if not args.compile_sdk:
            raise ValueError("Install Android SDK platform 28–36, or specify --compile-sdk.")

    # Keep the disposable Gradle project separate from the original project and all keys.
    main = project / "src/main"
    libs = project / "libs"
    libs.mkdir(parents=True)
    if args.icon:
        shutil.copytree(work / "icons/res", main / "res")
    for source in args.gradle_file:
        if source.suffix.lower() != ".json" or source.name.lower() == "openeasy.json":
            raise ValueError("--gradle-file expects an SDK JSON file")
        _copy(source, project / source.name)
    for index, jar in enumerate(libraries.jars):
        _copy(jar, libs / f"library-{index}.jar")
    for source in [work / "MainActivity.java", *libraries.sources]:
        _copy(source, main / "java/org/alongscode/openeasy" / source.name)
    for source, relative in libraries.gradle_sources:
        _copy(source, main / relative)
    _copy(app, main / "jniLibs" / abi / "libeasy_app.so")
    for name, (source, _, _) in archives.extra.items():
        _copy(source, main / ("jniLibs/" + name[4:] if name.startswith("lib/") else name))
    _stage_resources(archives, libs)

    class Assets:
        def write(self, source, name, compression):
            _copy(source, main / name)

    mobile.add_notices(Assets())
    for path, asset in libraries.notices:
        _copy(path, main / asset)
    xml = ET.parse(manifest)
    root = xml.getroot()
    root.attrib.pop("package", None)
    root.find("application").attrib.pop(ANDROID + "extractNativeLibs", None)
    root.find("application").attrib.pop(ANDROID + "debuggable", None)
    sdk = root.find("uses-sdk")
    def sdk_version(key, fallback):
        value = sdk.get(ANDROID + key) if sdk is not None else None
        return int(value) if value and value.isdecimal() else fallback

    cfg = dict(projectDir=str(args.project_dir), appId=args.app_id, abi=abi,
               compileSdk=args.compile_sdk, buildTools=tools.name, debuggable=args.adb_debug,
               minSdk=sdk_version("minSdkVersion", 28), targetSdk=sdk_version("targetSdkVersion", 35),
               versionCode=args.version_code, versionName=args.version_name,
               placeholders=dict(args.manifest_placeholder))
    if sdk is not None:
        root.remove(sdk)
    xml.write(main / "AndroidManifest.xml", encoding="utf-8", xml_declaration=True)
    (project / "openeasy.json").write_text(json.dumps(cfg), encoding="utf-8")
    (project / "settings.gradle").write_text("rootProject.name = 'OpenEasy'\n", encoding="utf-8")
    (project / "gradle.properties").write_text(
        "android.overridePathCheck=true\nandroid.useAndroidX=true\norg.gradle.daemon.idletimeout=120000\n"
        "org.gradle.jvmargs=-Xmx2048m -Dfile.encoding=UTF-8\n", encoding="utf-8")
    script = (TEMPLATE / "build.gradle").read_text(encoding="utf-8")
    for plugin in [*libraries.gradle_scripts, args.gradle_script]:
        if plugin:
            print(f"[Gradle] {plugin.parent.name}/{plugin.name}", flush=True)
            script += "\n" + plugin.read_text(encoding="utf-8-sig") + "\n"
    (project / "build.gradle").write_text(script, encoding="utf-8")
    env = dict(os.environ, ANDROID_HOME=str(args.sdk), ANDROID_SDK_ROOT=str(args.sdk))
    cmd = [java / "java", "-Dfile.encoding=UTF-8", "-cp", wrapper, "org.gradle.wrapper.GradleWrapperMain",
           "--console=plain", "--max-workers=4"]
    if args.offline:
        cmd.append("--offline")
    # Only terminate our own Gradle client. A shared daemon may serve other builds.
    with subprocess.Popen([*cmd, "assembleDebug"], cwd=project, env=env) as process:
        try:
            while process.poll() is None:
                if args.adb_stop_file and args.adb_stop_file.exists():
                    raise SystemExit(0)
                try:
                    process.wait(timeout=0.4)
                except subprocess.TimeoutExpired:
                    continue
        finally:
            if process.poll() is None:
                process.terminate()
        if process.returncode:
            raise ValueError(f"Gradle assembleDebug failed ({process.returncode})")
    apks = list((project / "build/outputs/apk/debug").glob("*.apk"))
    if len(apks) != 1:
        raise ValueError("Expected one Gradle debug APK. Check custom plugins and split settings.")
    with zipfile.ZipFile(apks[0]) as apk:
        for name in ("classes.dex", f"lib/{abi}/libeasy_app.so"):
            if name not in apk.namelist():
                raise ValueError(f"Gradle APK missing {name}")
    shutil.copyfile(apks[0], raw)
