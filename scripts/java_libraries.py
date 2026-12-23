"""Resolve linked JARs and AARs from a new or prebuilt EasyCL Android ELF."""
import hashlib
import json
import re
import struct


def _sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _records(elf):
    # The existing native_abi() check restricts inputs to little-endian ELF64.
    # Read the named section, never infer dependencies from user string literals.
    offset, = struct.unpack_from("<Q", elf, 40)
    stride, count, names = struct.unpack_from("<HHH", elf, 58)
    if not count:
        return
    if stride < 64 or names >= count or offset + count * stride > len(elf):
        raise ValueError("Invalid ELF section table")

    def section(index):
        name, start, size = struct.unpack_from("<I20xQQ", elf, offset + stride * index)
        return name, start, start + size

    _, base, limit = section(names)
    for index in range(count):
        name, start, end = section(index)
        if not elf.startswith(b".openeasy.java\0", base + name, limit):
            continue
        if end > len(elf) or end == start or elf[end - 1]:
            raise ValueError("Invalid Java EDK section")
        for entry in elf[start:end - 1].split(b"\0"):
            match = re.fullmatch(rb"([A-Za-z_][A-Za-z_0-9]*):([0-9a-f]{64})", entry)
            if not match:
                raise ValueError("Invalid Java EDK dependency")
            yield tuple(part.decode("ascii") for part in match.groups())


class JavaLibraries:
    def __init__(self, root, elf):
        self.sources = []
        self.permissions = set()
        self.notices = []
        self.gradle_scripts = []
        self.gradle_sources = []
        self.jars = []
        seen = set()
        selected = {}
        archives = []
        for name, expected in dict.fromkeys(_records(elf)):
            directory = root / "libs" / name / "android"
            if not (directory / "manifest.json").is_file():
                directory = root / "lib/android" / name
            metadata = (directory / "manifest.json").read_bytes()
            if hashlib.sha256(metadata).hexdigest() != expected:
                raise ValueError(f"{name}: different Java support library installed, please recompile")
            manifest = json.loads(metadata)
            if manifest["format"] != 1 or manifest["id"] != name:
                raise ValueError(f"Invalid Java EDK metadata: {name}")
            # Each installed library is a resolved, immutable graph. Do not let D8
            # pick an arbitrary version when combining independently published FNEs.
            for coord, checksum in manifest.get("maven", {}).get("artifacts", {}).items():
                gav, ext = coord.rsplit("@", 1)
                group, artifact, _, *classifier = gav.split(":")
                key = (group, artifact, *classifier, ext)
                prior, sha, library = selected.setdefault(key, (coord, checksum, name))
                if (coord, checksum) != (prior, sha):
                    raise ValueError(f"Maven conflict: {library} uses {prior}, {name} uses {coord}. "
                                     "Reinstall the libraries with the same version and checksum.")
            self.permissions.update(manifest["permissions"])
            local = {}
            for relative, digest in manifest["files"].items():
                path = directory / relative
                path.resolve().relative_to(directory.resolve())
                if _sha256(path) != digest:
                    raise ValueError(f"{name}: modified {relative}, reinstall this support library")
                if relative == "plugin.gradle":
                    if digest not in seen:
                        self.gradle_scripts.append(path)
                        seen.add(digest)
                    continue
                if relative.startswith("gradle-src/"):
                    self.gradle_sources.append((path, path.resolve().relative_to((directory / "gradle-src").resolve())))
                    continue
                if relative.startswith("aar/"):
                    _, archive, entry = relative.split("/", 2)
                    if not re.fullmatch(r"classes\.jar|libs/[^/]+\.jar", entry):
                        local.setdefault(archive, {})[entry] = digest
                        continue
                elif relative.startswith("licenses/"):
                    self.notices.append((path, f"assets/java-edk/{name}/{relative}"))
                    continue
                elif relative == f"EasyBridge_{name}.java":
                    self.sources.append(path)
                if path.suffix.lower() == ".jar" and digest not in seen:
                    self.jars.append(path)
                    seen.add(digest)
            order = manifest.get("aarOrder", list(local))
            if set(order) != set(local) or len(order) != len(local):
                raise ValueError(f"{name}: inconsistent AAR order, reinstall the library")
            for archive in order:
                archives.append((directory / "aar" / archive, local[archive]))
        # Android's merger consumes higher-priority manifests first.
        self.aars = dict(sorted(archives, key=lambda item: item[0].name != "main"))
        if self.jars:
            self.sources.append(root / "tools/java-edk/bridge/EasyAndroid.java")

    def activity(self, source):
        if not self.jars:
            return source
        anchor = "class MainActivity extends Activity"
        if source.count(anchor) != 1:
            raise ValueError("Android Activity template changed. Check Java EDK attachment.")
        return source.replace(anchor, "class MainActivity extends EasyActivity")
