"""Build the OpenEasy Android QR example using the same Maven classpath as installation."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

BASE = Path(__file__).resolve().parent
OUT = BASE / "out"
EDK = BASE.parent if (BASE.parent / "install.py").is_file() else BASE.parents[1] / "edk/java"
sys.dont_write_bytecode = True
sys.path.insert(0, str(EDK))
from install import digest, verify_lock
from maven.resolve import resolve


def build():
    parser = argparse.ArgumentParser(description=__doc__)
    sdk = os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT")
    parser.add_argument("--sdk", type=Path, default=Path(sdk) if sdk else Path(os.getenv("LOCALAPPDATA", "")) / "Android/Sdk")
    parser.add_argument("--edk", type=Path, default=(EDK if EDK == BASE.parent else EDK / "out") / "openeasy-edk.jar")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--repository", action="append", default=[])
    parser.add_argument("--cache", type=Path)
    args = parser.parse_args()
    platforms = {}
    for path in (args.sdk / "platforms").glob("android-*/android.jar"):
        level = path.parent.name.removeprefix("android-").split(".")[0]
        if level.isdigit() and int(level) >= 28:
            platforms[int(level)] = path
    if not platforms or not args.edk.is_file():
        parser.error("Pass --sdk <Android SDK with platform >= 28> and --edk <openeasy-edk.jar>")

    OUT.mkdir(exist_ok=True)
    coords = (BASE / "maven.txt").read_text(encoding="utf-8").split()
    deps = resolve(coords, offline=args.offline, repositories=args.repository, cache=args.cache)
    verify_lock({coord: digest(path) for coord, path in deps}, BASE / "maven.lock.json")
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        work = Path(tmp)
        classpath = [args.edk, platforms[min(platforms)]]
        for i, (_, artifact) in enumerate(deps):
            if artifact.suffix == ".jar":
                classpath.append(artifact)
            else:
                with ZipFile(artifact) as aar:
                    for name in aar.namelist():
                        if name == "classes.jar" or (name.startswith("libs/") and name.endswith(".jar")):
                            jar = work / f"dep-{i}-{len(classpath)}.jar"
                            jar.write_bytes(aar.read(name))
                            classpath.append(jar)

        classes = work / "classes"
        javac = Path(os.environ["JAVA_HOME"]) / "bin/javac" if os.getenv("JAVA_HOME") else "javac"
        subprocess.run([javac, "-proc:none", "-encoding", "UTF-8", "--release", "8", "-cp",
                        os.pathsep.join(map(str, classpath)), "-d", classes,
                        *sorted((BASE / "src").rglob("*.java"))], check=True)
        with ZipFile(work / "classes.jar", "w") as jar:
            for path in sorted(classes.rglob("*.class")):
                jar.writestr(ZipInfo(path.relative_to(classes).as_posix()), path.read_bytes(), ZIP_DEFLATED)
        with ZipFile(OUT / "android_qr.aar", "w") as aar:
            for file in (work / "classes.jar", BASE / "AndroidManifest.xml"):
                aar.writestr(ZipInfo(file.name), file.read_bytes(), ZIP_DEFLATED)


if __name__ == "__main__":
    try:
        build()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
