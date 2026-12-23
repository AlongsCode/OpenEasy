"""Merge Android manifests and link verified AAR contents with the Android SDK."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import xml.etree.ElementTree as ET
import zipfile

ANDROID = "{http://schemas.android.com/apk/res/android}"
NAME = ANDROID + "name"
HERE = Path(__file__).resolve().parent
INSTALLED = HERE.name == "tools"
MERGER = (HERE / "java-edk" if INSTALLED else HERE.parent / "edk/java") / "merger"
LIB = (MERGER if INSTALLED else MERGER / "out") / "lib"


def placeholder(text):
    key, sep, value = text.partition("=")
    if not sep or not re.fullmatch(r"[^\s{}=]+", key) or key in ("applicationId", "packageName"):
        raise ValueError(f"invalid or reserved manifest placeholder: {key!r} (use NAME=VALUE)")
    return key, value


def _read_manifest(path):
    data = path.read_bytes()
    if b"<!DOCTYPE" in data.replace(b"\0", b"").upper():
        raise ValueError(f"{path}: unsupported manifest DOCTYPE")
    try:
        root = ET.fromstring(data)
    except ET.ParseError as error:
        raise ValueError(f"{path}: {error}") from error
    if root.tag != "manifest":
        raise ValueError(f"{path}: expected a manifest root element")
    return root


def _check_providers(application):
    owners = {}
    for provider in application.findall("provider"):
        for authority in provider.get(ANDROID + "authorities", "").split(";"):
            if authority and owners.setdefault(authority, provider.get(NAME)) != provider.get(NAME):
                raise ValueError(f"duplicate Android content provider authority {authority}")


class AndroidArchives:
    """Only consume files authenticated by the dependency records in the linked ELF."""
    def __init__(self, aars, abi, native_abi):
        self.manifests = []
        self.packages = set()
        self.resources = []
        self.symbols = set()
        self.extra = {}
        seen = set()
        for directory, files in aars.items():
            key = tuple(sorted(files.items()))
            if key in seen:
                continue
            seen.add(key)
            if "AndroidManifest.xml" not in files:
                raise ValueError(f"{directory}: missing AndroidManifest.xml")
            manifest = (directory / "AndroidManifest.xml").resolve()
            package = _read_manifest(manifest).get("package", "")
            if not re.fullmatch(r"[A-Za-z_]\w*(\.[A-Za-z_]\w*)*", package):
                raise ValueError(f"{manifest}: expected a library package name")
            self.packages.add(package)
            self.manifests.append(str(manifest))
            resources = []
            native = set()
            for name, digest in files.items():
                path = directory / name
                if name.startswith("res/"):
                    resources.append(name)
                elif name == "R.txt":
                    self.symbols.add(directory)
                elif name.startswith("assets/"):
                    self._add(name, path, digest, zipfile.ZIP_DEFLATED)
                elif name.startswith("jni/"):
                    _, cpu, filename = name.split("/")
                    native.add(cpu)
                    if cpu == abi:
                        if filename == "libeasy_app.so" or native_abi(path) != abi:
                            raise ValueError(f"{path}: invalid {abi} library or reserved name")
                        self._add(f"lib/{abi}/{filename}", path, digest, zipfile.ZIP_STORED)
            if native and abi not in native:
                raise ValueError(f"{directory}: missing JNI binaries for {abi}, available: {sorted(native)}")
            if resources:
                self.resources.append((directory, resources))

    def merge_manifest(self, xml, work, java, overlays=(), placeholders=()):
        """Run the official merger once over the entire graph. Earlier library declarations win."""
        manifest = work / "AndroidManifest.xml"
        if not (self.manifests or overlays or placeholders):
            xml.write(manifest, encoding="utf-8", xml_declaration=True)
            return manifest
        if not LIB.is_dir() or not any(LIB.glob("*.jar")):
            raise ValueError(f"Android manifest merger missing at {LIB}. Refresh the OpenEasy toolchain.")
        # A tools:overrideLibrary-only overlay must inherit the application's
        # SDK values, otherwise ManifestMerger2 treats it as a minSdk=1 build.
        sdk = xml.find("uses-sdk")
        minimum = sdk.get(ANDROID + "minSdkVersion")
        target = sdk.get(ANDROID + "targetSdkVersion")
        for path in overlays:
            config = _read_manifest(path).find("uses-sdk")
            if config is not None:
                minimum = config.get(ANDROID + "minSdkVersion", minimum)
                target = config.get(ANDROID + "targetSdkVersion", target)
        if minimum.isdecimal() and int(minimum) < int(sdk.get(ANDROID + "minSdkVersion")):
            raise ValueError("manifest overlay cannot lower the native host's minSdkVersion")
        # Use UTF-8 stdin so the manifest list cannot overflow the Windows command line.
        # The Android API takes high priority inputs first; the last CLI overlay wins.
        inputs = dict(applicationId=xml.getroot().get("package"), libraries=self.manifests,
                      minSdk=minimum, targetSdk=target,
                      overlays=[str(path.resolve()) for path in reversed(overlays)],
                      placeholders=dict(placeholders))
        xml.write(work / "OpenEasyManifest.xml", encoding="utf-8", xml_declaration=True)
        result = subprocess.run([java / "java", "-Dfile.encoding=UTF-8",
                                 "-Djavax.xml.accessExternalDTD=", "-Djavax.xml.accessExternalSchema=",
                                 "-cp", LIB / "*", MERGER / "MergeManifest.java"],
                                cwd=work, input=json.dumps(inputs), encoding="utf-8", errors="replace",
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode:
            raise ValueError(f"Android manifest merge failed:\n{result.stdout.strip()}")
        if result.stdout.strip():
            print(result.stdout.strip(), flush=True)
        root = _read_manifest(manifest)
        application = root.find("application")
        if application is None:
            raise ValueError("merged manifest has no application")
        _check_providers(application)
        original = {node.get(NAME) for node in xml.findall("uses-permission")}
        for item in root:
            if item.tag.startswith("uses-permission") and item.get(NAME) not in original:
                print(f"AAR request: {item.get(NAME)}", flush=True)
        return manifest

    def _add(self, entry, path, digest, compression):
        prior = self.extra.setdefault(entry, (path, digest, compression))
        if prior[1] != digest:
            raise ValueError(f"conflicting APK entry {entry} from {prior[0]} and {path}")

    def link_options(self, aapt2, work):
        if not self.resources:
            return []
        options = ["--java", "generated"]
        if self.packages:
            options.extend(["--extra-packages", ":".join(sorted(self.packages))])
        for index, (source, paths) in enumerate(self.resources):
            stage = work / f"aar{index}"
            for name in paths:
                dest = stage / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source / name, dest)
            # AAPT2 for Windows cannot enumerate non-ASCII parent directories via --dir.
            subprocess.run([aapt2, "compile", "--dir", "res", "-o", "compiled.zip"], cwd=stage, check=True)
            # Positional archives keep AAPT2's duplicate resource diagnostics.
            options.append(stage.name + "/compiled.zip")
        return options

    def write_entries(self, apk):
        existing = set(apk.namelist())
        for name, (path, _, compression) in self.extra.items():
            if name in existing:
                raise ValueError(f"{path}: APK entry {name} already exists")
            apk.write(path, name, compression)
