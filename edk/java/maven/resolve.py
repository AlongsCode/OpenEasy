"""Use a pinned Apache Maven distribution as a library, without running builds or plugins."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from urllib.parse import unquote, urlparse
from urllib.request import urlopen
from zipfile import ZipFile


HERE = Path(__file__).resolve().parent
HOME = Path.home() / ".openeasy/maven"
MAVEN = "apache-maven-3.9.11"
CENTRAL = "https://repo.maven.apache.org/maven2/"
GOOGLE = "https://dl.google.com/dl/android/maven2/"
SHA512 = ("03e2d65d4483a3396980629f260e25cac0d8b6f7f2791e4dc20bc83f9514db8d"
          "0f05b0479e699a5f34679250c49c8e52e961262ded468a20de0be254d8207076")


def prepare(destination, offline=False):
    """Extract only the Maven classpath and its notices. No separate Maven install is needed."""
    filename = MAVEN + "-bin.zip"
    archive = HOME / filename
    HOME.mkdir(parents=True, exist_ok=True)
    if not archive.exists():
        if offline:
            raise ValueError(f"Missing {archive} in offline mode")
        url = CENTRAL + "org/apache/maven/apache-maven/3.9.11/" + filename
        with tempfile.TemporaryDirectory(dir=HOME) as tmp:
            download = Path(tmp) / filename
            with urlopen(url, timeout=60) as source, download.open("wb") as output:
                shutil.copyfileobj(source, output)
            if hashlib.sha512(download.read_bytes()).hexdigest() != SHA512:
                raise ValueError(f"Invalid SHA-512 for {url}")
            download.replace(archive)
    if hashlib.sha512(archive.read_bytes()).hexdigest() != SHA512:
        raise ValueError(f"Invalid SHA-512 for {archive}")
    with ZipFile(archive) as source:
        for name in source.namelist():
            if re.fullmatch(re.escape(MAVEN) + r"/(LICENSE|NOTICE|lib/[^/]+\.(jar|license))", name):
                output = Path(destination) / name
                output.parent.mkdir(parents=True, exist_ok=True)
                data = source.read(name)
                if not output.is_file() or output.read_bytes() != data:
                    output.write_bytes(data)
    return Path(destination) / MAVEN


def repository_url(value):
    url = str(value)
    if not url.startswith(("https:", "file:")) and Path(url).is_dir():
        url = Path(url).resolve().as_uri()
    parsed = urlparse(url)
    if parsed.scheme == "file" and not parsed.netloc and parsed.path.startswith("/"):
        # Resolver 1.9 decodes each %xx as a separate character. Supply Unicode paths.
        return unquote(url).replace("%", "%25")
    if parsed.scheme == "https" and parsed.hostname and not parsed.username and not parsed.password:
        return url
    raise ValueError(f"Use an HTTPS URL or local directory as Maven repository: {url}")


def resolve(coordinates, *, repositories=(), offline=False, cache=None):
    """Return the effective Maven runtime classpath as (group:artifact:version@type, Path) pairs."""
    coordinates = list(coordinates)
    if not coordinates:
        return []
    for name in coordinates:
        if not re.fullmatch(r"(?:[A-Za-z0-9_][A-Za-z0-9_.+-]*:){2}[A-Za-z0-9_][A-Za-z0-9_.+-]*(?:@(?:aar|jar|pom))?", name):
            raise ValueError(f"Expected group:artifact:version[@aar|@jar|@pom], got {name!r}")
    repos = list(dict.fromkeys(repository_url(repo) for repo in (repositories or (CENTRAL, GOOGLE))))
    maven = HERE / MAVEN
    if not maven.is_dir():
        maven = prepare(HOME, offline)
    java = Path(os.environ["JAVA_HOME"]) / "bin/java" if os.getenv("JAVA_HOME") else "java"
    local = Path(cache or HOME / "repository").resolve()
    with tempfile.TemporaryDirectory(prefix="oe-maven-") as tmp:
        result = Path(tmp) / "resolved.json"
        subprocess.run([java, "-Dfile.encoding=UTF-8", "-Dorg.slf4j.simpleLogger.defaultLogLevel=error",
                        "-cp", maven / "lib/*", HERE / "Resolver.java", result, local, str(offline).lower(),
                        str(len(repos)), *repos, *coordinates], check=True)
        return [(name, Path(path)) for name, path in json.loads(result.read_text(encoding="utf-8"))]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prepare", type=Path, help="Install the Maven runtime and license files")
    parser.add_argument("--repository", action="append", default=[])
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--cache", type=Path)
    parser.add_argument("coordinates", nargs="*")
    args = parser.parse_args()
    if args.prepare:
        prepare(args.prepare, args.offline)
    for name, path in resolve(args.coordinates, repositories=args.repository, offline=args.offline, cache=args.cache):
        print(name, path)
