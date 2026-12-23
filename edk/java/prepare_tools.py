"""Stage the pinned host-only Java tools. These jars never enter an application DEX."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

sys.dont_write_bytecode = True
from maven.resolve import HOME, prepare, resolve

HERE = Path(__file__).resolve().parent
MERGER = "com.android.tools.build:manifest-merger:31.7.3"


def matches(path, sha):
    return path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == sha


def stage(destination, offline):
    lock = json.loads((HERE / "tools.lock.json").read_text(encoding="utf-8"))
    # Only the merger entry point is used. The Android toolchain's POM also
    # includes unrelated SDK manager, device debugging and signing libraries.
    runtime = HERE / "merger/out/lib"
    if any(not matches(runtime / Path(k).name, sha) for k, sha in lock.items() if k.startswith("merger/")):
        runtime.mkdir(parents=True, exist_ok=True)
        for _, jar in resolve([MERGER], offline=offline):
            sha = lock.get("merger/lib/" + jar.name)
            if sha and matches(jar, sha):
                shutil.copyfile(jar, runtime / jar.name)
    prepare(HOME, offline)
    for relative, sha in lock.items():
        group, name = relative.split("/", 1)
        source = HOME / name if group == "maven" else runtime / Path(name).name
        if not matches(source, sha):
            raise ValueError(f"Missing or changed host tool: {source}")
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        if not matches(target, sha):
            shutil.copyfile(source, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="Destination tools/java-edk directory")
    parser.add_argument("--offline", action="store_true")
    options = parser.parse_args()
    stage(options.destination, options.offline)
