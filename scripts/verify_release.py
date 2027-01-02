"""Check the installed OpenEasy release, independently of any build directories."""
import argparse
import hashlib
import json
import mmap
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def pe(data, machine, dll, gui=False):
    require(data[:2] == b"MZ", "missing DOS header")
    offset, = struct.unpack_from("<I", data, 60)
    signature, arch, sections, _, _, _, opt_size, flags, magic = struct.unpack_from(
        "<4sHHIIIHHH", data, offset)
    require(signature == b"PE\0\0" and arch == machine and
            magic == {0x14C: 0x10B, 0x8664: 0x20B}[machine] and
            bool(flags & 0x2000) == dll and sections > 0 and
            offset + 24 + opt_size + sections * 40 <= len(data), "invalid PE type or architecture")
    if gui:
        require(struct.unpack_from("<H", data, offset + 24 + 68)[0] == 2, "expected Windows GUI subsystem")
    for i in range(sections):
        size, start = struct.unpack_from("<II", data, offset + 24 + opt_size + 40 * i + 16)
        require(start + size <= len(data), "truncated PE section")


def elf(data, linked=False, machine=62):
    expected_class = 1 if machine == 40 else 2
    min_len = 52 if expected_class == 1 else 64
    require(data[:4] == b"\x7fELF" and data[4] == expected_class and data[5] == 1 and len(data) >= min_len,
            "expected little-endian ELF32" if expected_class == 1 else "expected little-endian ELF64")
    kind, arch = struct.unpack_from("<HH", data, 16)
    require(arch == machine and kind in ((2, 3) if linked else (1,)), f"unexpected ELF type/machine {kind}/{arch}")
    if not linked:
        return
    require(expected_class == 2, "linked ELF version inspection only supports ELF64")
    # Only read version requirements (.gnu.version_r), ignoring embedded text and definitions.
    shoff, = struct.unpack_from("<Q", data, 40)
    stride, count = struct.unpack_from("<HH", data, 58)
    require(stride == 64 and shoff + stride * count <= len(data), "invalid ELF section table")
    versions = []
    for i in range(count):
        _, typ, _, _, start, length, strings, entries = struct.unpack_from(
            "<IIQQQQII", data, shoff + stride * i)
        if typ != 0x6ffffffe:
            continue
        require(strings < count and start + length <= len(data), "bad ELF version table")
        base, size = struct.unpack_from("<QQ", data, shoff + stride * strings + 24)
        pos = start
        for entry in range(entries):
            require(pos + 16 <= start + length, "truncated Elf64_Verneed")
            _, num, _, aux, step = struct.unpack_from("<HHIII", data, pos)
            cursor = pos + aux
            for aux_index in range(num):
                require(cursor + 16 <= start + length, "truncated Elf64_Vernaux")
                name, nxt = struct.unpack_from("<II", data, cursor + 8)
                end = data.find(b"\0", base + name, base + size)
                require(end >= 0, "invalid ELF version string")
                label = data[base + name:end]
                if label.startswith(b"GLIBC_") and label != b"GLIBC_PRIVATE":
                    versions.append(tuple(map(int, label[6:].split(b"."))))
                require(nxt or aux_index == num - 1, "short ELF auxiliary chain")
                cursor += nxt
            require(step or entry == entries - 1, "short ELF version chain")
            pos += step
    require(versions, "missing GLIBC version requirements")
    highest = max(versions)
    require(highest <= (2, 28), "requires GLIBC_" + ".".join(map(str, highest)))
    return highest


def archive(data, machine):
    require(data[:8] == b"!<arch>\n", "invalid ar header")
    pos = 8
    objects = 0
    while pos < len(data):
        header = data[pos:pos + 60]
        require(header[58:] == b"`\n", "invalid ar member")
        size = int(header[48:58])
        pos += 60
        require(0 <= size <= len(data) - pos, "truncated ar member")
        member = header[:16].strip()
        if member in (b"/", b"/SYM64/"):
            # Only linker-visible names matter. Rust's internal module paths can contain historical names.
            symbols = data[pos:pos + size]
            if b"krnln_fn" in symbols or b"edk_krnln_cmd" in symbols:
                require(not re.search(rb"(?:^|\0)(?:__imp_)?_?(?:krnln_fn|edk_krnln_cmd)", symbols),
                        "legacy command in static archive index")
        elif member != b"//":
            obj = data[pos:pos + min(size, 64)]
            if machine in (40, 62, 183):
                elf(obj, machine=machine)
                objects += 1
            else:
                special = obj[:4] == b"\0\0\xff\xff"
                arch, = struct.unpack_from("<H", obj, 6 if special else 0)
                require(arch == machine and size >= 20, f"invalid COFF machine {arch:#x} at {pos}")
                if not special or obj[4:6] != b"\0\0":
                    objects += 1
        pos += size + size % 2
    require(pos == len(data) and objects, "empty, misaligned or import-only archive")


ERT = b"87258059a3ac402492c639ed2c6c1fa3"
LEGACY = b"d09f2340818511d396f6aaf844c7e325"
PROVIDERS = {"ert.fne": ERT, "win32.fne": b"207b557719734aceb6554da832b44d7e",
             "algui.fne": b"3b5158792b1848d5ac8e6c358753ddd6"}


def check_lib_meta(data, expected_stem):
    raw = bytes(data)
    require(len(raw.strip()) > 0, "empty lib.meta.json")
    require(not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is not allowed in lib.meta.json")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as e:
        raise ValueError(f"invalid UTF-8 in lib.meta.json: {e}") from e
    try:
        meta = json.loads(text)
    except json.JSONDecodeError as e:
        raise ValueError(f"invalid JSON in lib.meta.json: {e}") from e
    require(isinstance(meta, dict), "lib.meta.json root must be a JSON object")
    require(meta.get("schema_version") == 2, f"expected schema_version 2, got {meta.get('schema_version')!r}")
    require(isinstance(meta.get("commands"), list), "lib.meta.json commands must be a list")
    require(isinstance(meta.get("types"), list), "lib.meta.json types must be a list")
    require(isinstance(meta.get("constants"), list), "lib.meta.json constants must be a list")
    guid = meta.get("guid")
    require(isinstance(guid, str) and len(guid.strip()) > 0, "lib.meta.json missing non-empty guid")
    file_stem = meta.get("file_stem")
    require(isinstance(file_stem, str) and file_stem.lower() == expected_stem.lower(),
            f"lib.meta.json file_stem {file_stem!r} does not match {expected_stem!r}")


def check_artifact(name, data):
    if name.startswith("ToBeDel/"):
        if name == "ToBeDel/krnln.fne":
            require(data.find(LEGACY) != -1, "expected the old conversion library")
        return
    if name.endswith(".e"):
        require(data.find(ERT) != -1 and data.find(LEGACY) == -1, "example requires conversion to ERT")
    if name.startswith("libs/") and name.endswith((".fne", "_static.lib", "_static.a")):
        require(data.find(LEGACY) == -1, "legacy runtime GUID outside ToBeDel")
        guid = PROVIDERS.get(Path(name).name)
        if guid:
            require(data.find(guid) != -1, "wrong provider identity")
            require((guid == ERT) == (data.find(ERT) != -1), "unexpected core library")
        if name.endswith(".fne"):
            require(data.find(b"krnln_fn") == data.find(b"edk_krnln_cmd") == -1, "legacy command in FNE")
        for symbol in (b"krnln.fne", "krnln.fne".encode("utf-16le")):
            require(data.find(symbol) == -1, f"old runtime dependency: {symbol!r}")


def validate(root, linux_ide=False, *, write_manifest=False, without_migration=False, exclude_libs=None, self_check=True):
    manifest = json.loads(Path(__file__).with_name("thirdrt.json").read_text(encoding="utf-8"))
    excluded = {name.lower() for name in (exclude_libs or ())}
    errors = []
    files = []
    records = []

    def check(path, test=None, *args):
        try:
            name = path.relative_to(root).as_posix()
            require(path.resolve().is_relative_to(root.resolve()), "file outside the release")
            with path.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
                if test:
                    test(data, *args)
                check_artifact(name, data)
                records.append({"path": name, "sha256": hashlib.sha256(data).hexdigest().upper()})
                files.append(path)
        except (OSError, ValueError, struct.error) as e:
            errors.append(f"{path}: {e}")

    windows = ["ert", "win32", "algui", "algui_gauge", *manifest["windows"]]
    for name in windows:
        check(root / "libs" / name / "lib.meta.json", check_lib_meta, name)
    for arch, machine, tools in (
        ("win32", 0x14C, ("easy_fne_host32.exe", "easycl/easycl.exe", "easycl/sdkprobe.exe")),
        ("win64", 0x8664, ("easy_fne_host64.exe", "EasyLens.exe", "EasyLibView.exe", "easycl/sdkprobe64.exe")),
    ):
        for name in tools:
            check(root / name, pe, machine, False, name in ("EasyLens.exe", "EasyLibView.exe"))
        check(root / "libs/win32/native" / arch / "win32_static.res")
        for name in windows:
            if name.lower() in excluded:
                continue
            native = root / "libs" / name / "native" / arch
            check(native / (name + ".fne"), pe, machine, True)
            check(native / (name + "_static.lib"), archive, machine)
    if without_migration:
        require(not (root / "ToBeDel").exists() and not (root / "easy_migrate.exe").exists(),
                "unexpected migration layer")
    else:
        check(root / "easy_migrate.exe", pe, 0x14C, False)
        legacy = root / "ToBeDel"
        check(legacy / "krnln.fne", pe, 0x14C, True)
        for extra in legacy.glob("*"):
            if extra.name.lower() != "krnln.fne":
                errors.append(f"only krnln.fne belongs in ToBeDel: {extra}")
    for name in ("ERT.md", "CHANGELOG.md", "licenses/AlGUI/LICENSE"):
        check(root / name)
    if (root / "icudtl.dat").exists():
        check(root / "icudtl.dat")
    def check_ai_markdown(data):
        raw = bytes(data)
        require(len(raw.strip()) > 0, "empty AI knowledge document")
        require(not raw.startswith(b"\xef\xbb\xbf"), "UTF-8 BOM is not allowed in AI knowledge document")
        try:
            raw.decode("utf-8")
        except UnicodeDecodeError as e:
            raise ValueError(f"invalid UTF-8: {e}") from e

    # 易镜内置 AI Agent 知识规范层（确保随 EasyMaxCoreSetup.exe 与清单同步分发并校验 SHA-256）
    for name in (
        "ai/AGENTS.md",
        "ai/skills/algui-ui-design/SKILL.md",
        "ai/skills/win32-classic-ui/SKILL.md",
        "ai/skills/ert-core-api/SKILL.md",
        "ai/skills/compile-self-fix/SKILL.md",
        "ai/skills/easy-modern-syntax/SKILL.md",
        "ai/skills/easy-attributes/SKILL.md",
        "ai/skills/easy-backend-concurrency/SKILL.md",
        "ai/skills/git-package-publish/SKILL.md",
        "ai/skills/openeasy-mcp-cli/SKILL.md",
    ):
        check(root / name, check_ai_markdown)
    # 支持库配套技能文档（libs/<name>/SKILL.md）：必选现代高频库 + 已随库同步的所有 SKILL.md
    required_lib_skills = (
        "eobs", "es3", "emq", "esql", "internet", "eonnx",
        "Exmlrpc", "redis", "eproto", "sqlite3", "EDataStructure",
    )
    checked_lib_skills = set()
    for lib_name in required_lib_skills:
        skill_path = root / "libs" / lib_name / "SKILL.md"
        check(skill_path, check_ai_markdown)
        checked_lib_skills.add(skill_path.resolve())
    libs_root = root / "libs"
    if libs_root.is_dir():
        for skill_path in sorted(libs_root.glob("*/SKILL.md")):
            if skill_path.resolve() not in checked_lib_skills:
                check(skill_path, check_ai_markdown)
    check(root / "tools/easy_toolchain.exe", pe, 0x8664, False, True)
    check(root / "tools/easy_pkg.exe", pe, 0x8664, False, False)
    for mobile_tool in ("tools/openeasy-mobilec.exe", "tools/openeasy-bindgen.exe"):
        if (root / mobile_tool).is_file():
            check(root / mobile_tool, pe, 0x8664, False)
    mobile_rt_root = root / "mobile_rt"
    if mobile_rt_root.is_dir():
        for mf in sorted(p for p in mobile_rt_root.rglob("*") if p.is_file()):
            check(mf)
    check(root / "tools/llvm/bin/clang.exe", pe, 0x8664, False)
    check(root / "tools/llvm/bin/lld.exe", pe, 0x8664, False)
    check(root / "tools/easy_android.exe", pe, 0x8664, False)
    check(root / "tools/easy_android", elf, True)
    for file in ("gradle/build.gradle", "gradle/gradle-wrapper.properties",
                 "source_debug/runtime.cpp", "source_debug/source_debug_wire.hpp", "source_debug/source_debug_values.hpp"):
        check(root / "tools" / file)
    sdk = root / "tools/java-edk"
    check(sdk / "easy_java_edk.exe", pe, 0x8664, False)
    check(sdk / "easy_java_edk", elf, True)
    for file in ("README.md", "JAR导入.md", "导出AAR.md", "openeasy-scan.jar", "openeasy-edk.jar", "include/edk/abi.hpp",
                 "example/AndroidManifest.xml", "example/res/values/strings.xml",
                 "example/src/org/alongscode/example/MemoryMonitor.java",
                 "example/src/org/alongscode/example/MemoryReader.kt",
                 "maven/Resolver.java", "merger/MergeManifest.java",
                 "merger/licenses/README.md", "merger/licenses/Kotlin-NOTICE.txt", "merger/licenses/Apache-2.0.txt",
                 "proto-example/protobuf.gradle", "proto-example/gradle-src/proto/contact.proto", "proto-example/licenses/protobuf/LICENSE",
                 "proto-example/src/org/alongscode/example/ContactCardStore.java",
                 "qr-example/AndroidManifest.xml", "qr-example/maven.txt",
                 "qr-example/maven.lock.json", "qr-example/src/org/alongscode/example/QrCode.java",
                 "bridge/aar.hpp", "bridge/bridge.cpp", "bridge/bridge.hpp", "bridge/EasyAndroid.java"):
        check(sdk / file)
    for file in ("AndroidManifest.xml", "build.ps1", "src/org/alongscode/media/CameraActivity.java",
                 "src/org/alongscode/media/Media.java", "src/org/alongscode/media/Photo.java"):
        check(sdk / "media-example" / file)
    java_demos = ("android_memory", "android_qr", "android_proto", "android_media", *manifest["android_java"])
    for demo in java_demos:
        check(root / "libs" / demo / "lib.meta.json", check_lib_meta, demo)
    for arch, machine in (("win32", 0x14C), ("win64", 0x8664)):
        check(sdk / "proxy" / arch / "java_proxy.fne", pe, machine, True)
        for demo in java_demos:
            check(root / "libs" / demo / "native" / arch / (demo + ".fne"), pe, machine, True)

    def check_digest(data, expected):
        require(hashlib.sha256(data).hexdigest() == expected, "changed file digest")

    check(root / "tools/gradle/gradle-wrapper.jar", check_digest,
          "81a82aaea5abcc8ff68b3dfcb58b3c3c429378efd98e7433460610fecd7ae45f")
    tool_lock = Path(__file__).resolve().parents[1] / "edk/java/tools.lock.json"
    for relative, sha in json.loads(tool_lock.read_text(encoding="utf-8")).items():
        check(sdk / relative, check_digest, sha)

    def check_java_demo(name, required):
        demo = root / "libs" / name / "android"
        check(demo / "manifest.json")
        check(demo / "adapter.cpp")
        bundle = json.loads((demo / "manifest.json").read_text(encoding="utf-8"))
        expected = {f"EasyBridge_{name}.java", "library.jar", *required}
        require(bundle["id"] == name and expected.issubset(bundle["files"]), f"incomplete Android example: {name}")
        for relative, digest in sorted(bundle["files"].items()):
            path = demo / relative
            require(path.resolve().is_relative_to(demo.resolve()) and path.relative_to(demo).as_posix() == relative
                    and ".." not in path.parts, f"invalid Android library path: {relative}")
            check(path, check_digest, digest)
        return bundle

    check(sdk / "build-library.ps1")
    for name in manifest["android_java"]:
        check(sdk / "libraries" / f"{name}.md")
        check_java_demo(name, {"aar/main/AndroidManifest.xml"})
    check_java_demo("android_proto", {"plugin.gradle", "gradle-src/proto/contact.proto", "licenses/protobuf/LICENSE"})
    check_java_demo("android_memory", {"aar/main/AndroidManifest.xml", "deps/kotlin-stdlib.jar", "aar/main/res/values/strings.xml",
                                       "licenses/kotlin-stdlib/LICENSE.txt"})
    qr = check_java_demo("android_qr", {"aar/main/AndroidManifest.xml", "licenses/journeyapps/COPYING", "licenses/zxing/LICENSE", "licenses/zxing/NOTICE"})
    pinned = json.loads((sdk / "qr-example/maven.lock.json").read_text(encoding="utf-8"))
    require(qr["maven"]["artifacts"] == pinned and len(qr["aarOrder"]) == 2, "QR dependency lock mismatch")
    media = check_java_demo("android_media", {"aar/main/AndroidManifest.xml", "licenses/journeyapps/COPYING",
                                              "licenses/zxing/LICENSE", "licenses/zxing/NOTICE"})
    require(media["maven"]["artifacts"] == pinned and media["aarOrder"][1:] == qr["aarOrder"][1:],
            "Camera and QR dependency locks differ")
    require("android.permission.CAMERA" in media.get("permissions", []) and
            any(c.get("fallible") and c["name"] == "识别二维码" for c in media["commands"]),
            "Android media example requires camera access and a fallible QR reader")
    for coordinate, sha in pinned.items():
        if coordinate.endswith("@jar"):
            require(sha in qr["files"].values(), f"missing QR dependency: {coordinate}")
        else:
            aar = qr["aarOrder"][1]
            require(aar.startswith(sha[:16]) and f"aar/{aar}/classes.jar" in qr["files"],
                    f"missing QR AAR: {coordinate}")
    for name in ("AndroidManifest.xml", "MainActivity.java"):
        check(root / "tools/android-host" / name)
    notices = root / "licenses/AlGUI/third_party/NOTICES.md"
    check(notices)
    if notices.is_file():
        for link in sorted(set(re.findall(r"\]\(([^)]+)\)", notices.read_text(encoding="utf-8")))):
            if ":" not in link:
                require(not link.startswith("/") and ".." not in link and "\\" not in link, f"bad link: {link}")
                check(notices.parent / link)
    for dep in ("yyjson", "libiconv", "boost", "libtorrent", "openssl", "llvm"):
        check(root / f"licenses/LICENSE-{dep}.txt")
    for name in manifest.get("examples", {}).values():
        check(root / "examples" / name)
    for proj_name in manifest.get("example_projects", {}).values():
        proj_path = root / "examples" / proj_name
        check(proj_path)
        if proj_path.is_file():
            proj_meta = json.loads(proj_path.read_text(encoding="utf-8"))
            src_dir = proj_meta.get("sourceDir")
            if src_dir:
                src_root = root / "examples" / src_dir
                require(src_root.is_dir(), f"missing example project sourceDir: {src_dir}")
                src_files = sorted(p for p in src_root.rglob("*") if p.is_file())
                require(bool(src_files), f"empty example project sourceDir: {src_dir}")
                for sf in src_files:
                    check(sf)
    example_dirs = manifest.get("example_dirs", {})
    for src_rel, dir_name in example_dirs.items():
        dir_root = root / "examples" / dir_name
        require(dir_root.is_dir(), f"missing example dir: {dir_name}")
        dir_files = sorted(p for p in dir_root.rglob("*") if p.is_file())
        require(bool(dir_files), f"empty example dir: {dir_name}")
        has_eproj = any(p.suffix.lower() == ".eproj" for p in dir_files)
        has_mobile_v1 = src_rel.startswith("mobile_rt/examples/") and any(
            p.name.lower().endswith(".e.txt") for p in dir_files
        )
        require(has_eproj or has_mobile_v1, f"example dir missing .eproj: {dir_name}")
        for df in dir_files:
            check(df)
    example_dir_names = set(example_dirs.values())
    for key, dir_name in manifest.get("example_keys", {}).items():
        require(dir_name in example_dir_names, f"example_keys[{key!r}] references unknown example_dir: {dir_name}")
    android = ["ert", "algui", *manifest["android"]]
    require(len(set(android)) == len(android) and set(android) <= set(windows),
            "invalid Android library list or missing host FNE")
    permissions = manifest["android_permissions"]
    for permission, providers in permissions.items():
        require(set(providers) <= set(android), f"{permission}: unknown Android library")
    for name in android:
        required = sorted(key for key, providers in permissions.items() if name in providers)
        directory = root / "libs" / name / "android"
        if not required:
            require(not (directory / "native.cpp").exists(), f"obsolete Android dependency record: {name}")
            continue
        check(directory / "manifest.json")
        check(directory / "native.cpp")
        metadata = (directory / "manifest.json").read_bytes()
        bundle = json.loads(metadata)
        require(bundle == {"format": 1, "id": name, "permissions": required, "files": {}},
                f"incorrect native Android permissions: {name}")
        key = f'{name}:{hashlib.sha256(metadata).hexdigest()}'
        require(f'"{key}"' in (directory / "native.cpp").read_text(encoding="utf-8"),
                f"Android dependency digest mismatch: {name}")
    for abi, machine in (("android-arm64-v8a", 183), ("android-x86_64", 62)):
        for name in android:
            if name.lower() in excluded:
                continue
            check(root / "libs" / name / "native" / abi / f"lib{name}_static.a", archive, machine)
    for name in android:
        if name.lower() in excluded:
            continue
        arm32_lib = root / "libs" / name / "native/android-armeabi-v7a" / f"lib{name}_static.a"
        if name == "algui" and not arm32_lib.exists():
            continue
        check(arm32_lib, archive, 40)
    for name in ["ert", "algui", *manifest["linux"]]:
        if name.lower() in excluded:
            continue
        check(root / "libs" / name / "native/linux-x64-glibc" / f"lib{name}_static.a", archive, 62)
    sysroot = root / "sysroot/linux-x64-glibc"
    for name in ("libX11.so", "libxcb.so", "libfontconfig.so", "libfreetype.so"):
        check(sysroot / name, elf_header_shared)
    check(sysroot / "libstdc++.a", archive, 62)
    check(sysroot / "libeasy_source_debug.a", archive, 62)
    for name in ("crt1", "Scrt1", "crti", "crtn", "crtbegin", "crtbeginS", "crtbeginT", "crtend", "crtendS"):
        check(sysroot / (name + ".o"), elf)
    for name in ("c_nonshared", "gcc", "gcc_eh"):
        check(sysroot / f"lib{name}.a", archive, 62)
    for name in ("c", "dl", "gcc_s", "m", "pthread", "rt"):
        check(sysroot / f"lib{name}.so")
    for name in ("ld-linux-x86-64.so.2", "libc.so.6", "libdl.so.2", "libgcc_s.so.1", "libm.so.6",
                 "libmvec.so.1", "libpthread.so.0", "librt.so.1", "libutil.so.1"):
        check(sysroot / name, elf_header_shared)
    if sysroot.is_dir():
        for stray in sorted(sysroot.glob("lib*_static.a")):
            errors.append(f"support library archive does not belong in sysroot: {stray}")
    if linux_ide or any((root / f).exists() for f in ("EasyLens", "libalgui.so")):
        for name in ("EasyLens", "libalgui.so"):
            check(root / name, elf, True)
    for path in ("ert", "easycl.exe", "static_lib", "lib/x64", "lib_x64", "lib/win64", "lib/android",
                 "static_lib_x64", "static_lib_linux_x64", "sysroot/linux-x64-glibc/libc.a"):
        if (root / path).exists():
            errors.append(f"obsolete output: {path}")
    legacy_win32 = root / "lib/win32"
    if legacy_win32.is_dir():
        for extra in sorted(legacy_win32.iterdir()):
            if extra.name.lower() != "ert.fne":
                errors.append(f"obsolete output: lib/win32/{extra.name}")
    # Check unmanaged files too. The IDE may discover additional FNEs even
    # though they are deliberately excluded from the release manifest.
    managed = set(files)
    for path in root.rglob("*"):
        relative = path.relative_to(root)
        if relative.parts[0] == "ToBeDel":
            continue
        if re.match(r"^(lib)?krnln([._]|$)", path.name, re.I):
            errors.append(f"legacy artifact outside the migration layer: {path}")
        elif (relative.parts[0] in ("libs", "lib") and path.suffix.lower() == ".fne"
              and path not in managed and path.is_file()):
            if LEGACY in path.read_bytes():
                errors.append(f"unmanaged legacy runtime outside ToBeDel: {path}")
    if errors:
        raise SystemExit("\n".join(errors))
    if self_check and sys.platform == "win32" and "ert" not in excluded:
        ide_exe = root / "EasyLens.exe"
        if ide_exe.is_file():
            with tempfile.TemporaryDirectory(prefix="easylens_self_check_") as check_tmp:
                check_env = os.environ.copy()
                check_env["EASY_NO_CRASH_DIALOG"] = "1"
                check_env["EASYCORE_CONFIG"] = str(Path(check_tmp) / "settings.json")
                try:
                    proc = subprocess.run(
                        [str(ide_exe), "--self-check"],
                        cwd=str(root),
                        env=check_env,
                        capture_output=True,
                        timeout=30,
                    )
                    if proc.returncode != 0:
                        detail = (proc.stderr + proc.stdout).decode("utf-8", errors="replace").strip()
                        errors.append(
                            f"{ide_exe}: --self-check failed (exit {proc.returncode:#x})"
                            + (f": {detail[-500:]}" if detail else "")
                        )
                except subprocess.TimeoutExpired:
                    errors.append(f"{ide_exe}: --self-check timed out after 30s")
    if errors:
        raise SystemExit("\n".join(errors))
    index = root / "ert-manifest.json"
    require(len(managed) == len(files), "duplicate release entries")
    records.sort(key=lambda item: item["path"])
    manifest_bytes = (json.dumps(records, indent=2) + "\n").encode("utf-8")
    if write_manifest:
        index.write_bytes(manifest_bytes)
    elif not excluded:
        require(json.loads(index.read_text(encoding="utf-8-sig")) == records, "release manifest mismatch")
    print(f"Release OK: ERT + {len(windows)-1} Windows / {len(manifest['linux'])+1} Linux libraries "
          f"/ {len(android)-1} Android libraries per ABI x 3 ({len(files)} files"
          + (f", excluded: {', '.join(sorted(excluded))}" if excluded else "") + ")")
    if excluded:
        return [*files, ("bin/ert-manifest.json", manifest_bytes)]
    return [*files, index]


def package(root, files, destination):
    """Only distribute validated entries. Exclude local configuration and unlisted user libraries."""
    with zipfile.ZipFile(destination, "x", zipfile.ZIP_DEFLATED, compresslevel=4) as output:
        for item in files:
            if isinstance(item, tuple):
                arcname, raw = item
                entry = zipfile.ZipInfo(arcname)
                entry.create_system = 3
                entry.external_attr = 0o100644 << 16
                entry.compress_type = zipfile.ZIP_DEFLATED
                output.writestr(entry, raw)
                continue
            path = item
            entry = zipfile.ZipInfo.from_file(path, "bin/" + path.relative_to(root).as_posix())
            entry.create_system = 3
            executable = path.name in ("EasyLens", "ld-linux-x86-64.so.2", "easy_android", "easy_java_edk")
            entry.external_attr = (0o100755 if executable else 0o100644) << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            with path.open("rb") as src, output.open(entry, "w") as dst:
                shutil.copyfileobj(src, dst, 1024 * 1024)
    with zipfile.ZipFile(destination) as result:
        bad = result.testzip()
        require(bad is None and len(result.namelist()) == len(files), f"ZIP validation failed: {bad}")
    digest = hashlib.sha256()
    with destination.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
    print(f"ZIP OK: {len(files)} files, SHA-256 {digest.hexdigest()}")


def elf_header_shared(data):
    require(data[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", data, 16) == (3, 62),
            "expected ELF64 x86-64 shared library")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path)
    parser.add_argument("--linux-ide", action="store_true")
    parser.add_argument("--zip", type=Path, help="create a new verified ZIP with the canonical bin/ layout")
    parser.add_argument("--write-manifest", action="store_true", help="record SHA-256 after validating all managed files")
    parser.add_argument("--without-migration", action="store_true", help="require a package with no converter or old FNEs")
    parser.add_argument("--no-self-check", dest="no_self_check", action="store_true",
                        help="skip EasyLens.exe --self-check startup verification")
    parser.add_argument("--no-smoke", dest="no_self_check", action="store_true",
                        help=argparse.SUPPRESS)
    args = parser.parse_args()
    checked = validate(args.bin, args.linux_ide, write_manifest=args.write_manifest,
                       without_migration=args.without_migration, self_check=not args.no_self_check)
    if args.zip:
        package(args.bin, checked, args.zip)
