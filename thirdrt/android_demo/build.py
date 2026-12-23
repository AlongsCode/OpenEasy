"""Compile the Java/Kotlin Android EDK example with a stock JDK and the Kotlin CLI."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from urllib.request import urlopen
import zipfile

BASE = Path(__file__).resolve().parent
OUT = BASE / "out"
# D8 8.10 reads Kotlin metadata through 2.2. The digest is from Maven Central's
# kotlin-stdlib-2.2.21.module, not from the downloaded JAR itself.
STDLIB = "org/jetbrains/kotlin/kotlin-stdlib/2.2.21/kotlin-stdlib-2.2.21.jar"
SHA256 = "6558a3d233da56a20934b32159f9db5f86ed5816ef098f78a2c223dc6abb79dd"


def stdlib_jar(home, offline):
    target = OUT / "deps/kotlin-stdlib.jar"
    candidates = [target, home / "lib/kotlin-stdlib.jar", Path.home() / ".m2/repository" / STDLIB]
    for jar in ([offline] if offline else candidates):
        if jar.is_file() and hashlib.sha256(jar.read_bytes()).hexdigest() == SHA256:
            return jar
    if offline:
        raise SystemExit("--stdlib must be the original Kotlin 2.2.21 runtime JAR from Maven Central")
    print("Downloading kotlin-stdlib 2.2.21 from Maven Central")
    with urlopen("https://repo.maven.apache.org/maven2/" + STDLIB, timeout=30) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise SystemExit("Kotlin standard library SHA-256 mismatch")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return target


def default_sdk():
    root = os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT")
    return Path(root) if root else Path(os.getenv("LOCALAPPDATA", "")) / "Android/Sdk"


def default_kotlin():
    home = os.getenv("KOTLIN_HOME")
    if home:
        return Path(home)
    command = shutil.which("kotlinc")
    if command:
        return Path(command).resolve().parents[1]
    if os.getenv("ProgramFiles"):
        programs = Path(os.environ["ProgramFiles"])
        for pattern in ("JetBrains/IntelliJ IDEA*/plugins/Kotlin/kotlinc", "Android/Android Studio/plugins/Kotlin/kotlinc"):
            for directory in sorted(programs.glob(pattern), reverse=True):
                if (directory / "lib/kotlin-compiler.jar").is_file():
                    return directory
    return None


def android_jar(sdk):
    # Select the oldest installed platform that supports the OpenEasy Android target.
    platforms = {}
    for jar in (sdk / "platforms").glob("android-*/android.jar"):
        level = jar.parent.name.removeprefix("android-").split(".")[0]
        if level.isdigit() and int(level) >= 28:
            platforms[int(level)] = jar
    if not platforms:
        raise SystemExit("Install an Android SDK platform >= 28 and pass --sdk <Android SDK>")
    return platforms[min(platforms)]


def build():
    parser = argparse.ArgumentParser(description=__doc__)
    api = BASE.parent / "openeasy-edk.jar"
    if not api.is_file():
        api = BASE.parents[1] / "edk/java/out/openeasy-edk.jar"
    parser.add_argument("--edk", type=Path, default=api)
    parser.add_argument("--sdk", type=Path, default=default_sdk())
    parser.add_argument("--kotlin-home", type=Path, default=default_kotlin())
    parser.add_argument("--stdlib", type=Path, help="Offline copy of kotlin-stdlib-2.2.21.jar")
    args = parser.parse_args()
    if not args.edk.is_file():
        parser.error("Build edk/java/build.py first or pass --edk <openeasy-edk.jar>")
    home = args.kotlin_home
    if not home or not (home / "lib/kotlin-compiler.jar").is_file():
        parser.error("Set KOTLIN_HOME or pass --kotlin-home <kotlinc>")
    jdk = Path(os.environ["JAVA_HOME"]) / "bin" if os.getenv("JAVA_HOME") else Path()
    stdlib = stdlib_jar(home, args.stdlib)
    cp = os.pathsep.join(map(str, (args.edk, android_jar(args.sdk), stdlib)))
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as temp:
        classes = Path(temp) / "classes"
        subprocess.run([jdk / "java", "-cp", home / "lib/kotlin-compiler.jar",
                        "org.jetbrains.kotlin.cli.jvm.K2JVMCompiler", "-jvm-target", "1.8",
                        "-language-version", "2.2", "-api-version", "2.2",
                        "-no-stdlib", "-no-reflect", "-classpath", cp,
                        "-d", classes, *sorted((BASE / "src").rglob("*.kt"))], check=True)
        subprocess.run([jdk / "javac", "-proc:none", "-encoding", "UTF-8", "--release", "8",
                        "-cp", cp + os.pathsep + str(classes), "-d", classes, *sorted((BASE / "src").rglob("*.java"))], check=True)
        with zipfile.ZipFile(Path(temp) / "classes.jar", "w") as jar:
            for path in sorted(classes.rglob("*")):
                if path.is_file():
                    jar.writestr(zipfile.ZipInfo(path.relative_to(classes).as_posix()),
                                 path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
        with zipfile.ZipFile(OUT / "android_memory.aar", "w") as aar:
            for name in ("classes.jar", "AndroidManifest.xml", "res/values/strings.xml"):
                path = (Path(temp) if name == "classes.jar" else BASE) / name
                aar.writestr(zipfile.ZipInfo(name), path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    (OUT / "deps").mkdir(exist_ok=True)
    if stdlib.resolve() != OUT / "deps/kotlin-stdlib.jar":
        shutil.copyfile(stdlib, OUT / "deps/kotlin-stdlib.jar")
    notices = OUT / "licenses/kotlin-stdlib"
    (notices / "third_party").mkdir(parents=True, exist_ok=True)
    for name in ("LICENSE.txt", "NOTICE.txt", "COPYRIGHT.txt", "README.md",
                 "third_party/gwt_license.txt", "third_party/guava_license.txt",
                 "third_party/threetenbp_license.txt", "third_party/boost_LICENSE.txt"):
        shutil.copyfile(home / "license" / name, notices / name)


if __name__ == "__main__":
    build()
