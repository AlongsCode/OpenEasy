"""Build the Java 8 EDK annotations and the standalone JDK 17 metadata scanner."""
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

BASE = Path(__file__).resolve().parent
OUT = BASE / "out"


def compile_classes(name, release, classes):
    javac = Path(os.environ.get("JAVA_HOME", "")) / "bin/javac" if os.getenv("JAVA_HOME") else "javac"
    subprocess.run([javac, "-encoding", "UTF-8", "-proc:none", "--release", release,
                    "-classpath", classes, "-d", classes, *sorted((BASE / name).rglob("*.java"))],
                   check=True)


def make_jar(classes, name, main=None):
    # Stable entry order and timestamps allow byte-for-byte distribution checks.
    manifest = "Manifest-Version: 1.0\r\n"
    if main:
        manifest += f"Main-Class: {main}\r\n"
    target = classes.parent / name
    with zipfile.ZipFile(target, "w") as jar:
        jar.writestr(zipfile.ZipInfo("META-INF/MANIFEST.MF"), manifest + "\r\n")
        for file in sorted(classes.rglob("*.class")):
            jar.writestr(zipfile.ZipInfo(file.relative_to(classes).as_posix()),
                         file.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    target.replace(OUT / name)


def build():
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as work:
        classes = Path(work) / "classes"
        compile_classes("api", "8", classes)
        make_jar(classes, "openeasy-edk.jar")
        compile_classes("scanner", "17", classes)
        make_jar(classes, "openeasy-scan.jar", "org.alongscode.edk.scan.Scanner")


if __name__ == "__main__":
    build()
