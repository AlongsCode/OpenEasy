"""Build the EDK wrapper. Gradle generates the actual Contact class for the app."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from urllib.request import urlopen
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

BASE = Path(__file__).resolve().parent
OUT = BASE / "out"
EDK = BASE.parent if (BASE.parent / "install.py").is_file() else BASE.parents[1] / "edk/java/out"
VERSION = "3.25.5"


def tool(artifact, suffix, checksum, offline):
    name = f"{artifact}-{VERSION}{suffix}"
    cache = OUT / name
    if cache.is_file():
        data = cache.read_bytes()
    elif offline:
        raise ValueError(f"Missing {cache} in offline mode")
    else:
        url = f"https://repo.maven.apache.org/maven2/com/google/protobuf/{artifact}/{VERSION}/{name}"
        with urlopen(url, timeout=60) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != checksum:
        raise ValueError(f"Unexpected SHA-256 for {name}")
    if not cache.is_file():
        cache.write_bytes(data)
    return cache


def build():
    parser = argparse.ArgumentParser(description=__doc__)
    sdk = os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT")
    parser.add_argument("--sdk", type=Path, default=Path(sdk) if sdk else Path(os.getenv("LOCALAPPDATA", "")) / "Android/Sdk")
    parser.add_argument("--edk", type=Path, default=EDK / "openeasy-edk.jar")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--protoc", type=Path, help="Path to a local protoc 25.5 executable")
    args = parser.parse_args()
    platforms = {}
    for path in (args.sdk / "platforms").glob("android-*/android.jar"):
        level = path.parent.name.removeprefix("android-").split(".")[0]
        if level.isdigit() and int(level) >= 28:
            platforms[int(level)] = path
    if not platforms or not args.edk.is_file():
        parser.error("Pass --sdk <Android SDK with platform >= 28> and --edk <openeasy-edk.jar>")
    if not args.protoc and os.name != "nt":
        parser.error("Pass --protoc <path to protoc 25.5>")
    OUT.mkdir(exist_ok=True)
    protoc = args.protoc or tool("protoc", "-windows-x86_64.exe",
        "b0a77918138b42de5692c94ad5c099c203cede89b1132acc614ddffc82672da9", args.offline)
    lite = tool("protobuf-javalite", ".jar",
        "79a3ff51ac2a8b1be7fffa228483d64974f17f3effffd966b054d87179e45634", args.offline)
    javac = Path(os.environ["JAVA_HOME"]) / "bin/javac" if os.getenv("JAVA_HOME") else "javac"
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        work = Path(tmp)
        subprocess.run([protoc.resolve(), "--proto_path=.", f"--java_out=lite:{work}", "contact.proto"],
                       cwd=BASE / "gradle-src/proto", check=True)
        classes = work / "classes"
        classpath = [args.edk, platforms[min(platforms)], lite]
        subprocess.run([javac, "-proc:none", "-encoding", "UTF-8", "--release", "8", "-cp",
                        os.pathsep.join(map(str, classpath)), "-d", classes, *work.rglob("*.java"),
                        *sorted((BASE / "src").rglob("*.java"))], check=True)
        # Keep generated code off the runtime classpath; the protobuf plugin owns it.
        name = "org/alongscode/example/ContactCardStore.class"
        with ZipFile(OUT / "android_proto.jar", "w") as jar:
            jar.writestr(ZipInfo(name), (classes / name).read_bytes(), ZIP_DEFLATED)


if __name__ == "__main__":
    try:
        build()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
