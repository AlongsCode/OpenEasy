#!/usr/bin/env python3
"""隔离 Rust 静态库内部符号，仅保留公开入口与命令/组件导出符号。"""

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
import os
import shutil
import struct
import subprocess
import sys
import tempfile


def find_rust_tool(
    sysroot: str, tool_name: str, fallback_names: tuple[str, ...] = ()
) -> str:
    rustlib = os.path.join(sysroot, "lib", "rustlib")
    if os.path.isdir(rustlib):
        for host in os.listdir(rustlib):
            candidate = os.path.join(rustlib, host, "bin", tool_name)
            if os.path.isfile(candidate):
                return candidate
    for name in (tool_name, *fallback_names):
        found = shutil.which(name)
        if found:
            return found
    raise FileNotFoundError(
        f"Cannot locate {tool_name} under Rust sysroot {sysroot}. "
        "Please install LLVM tools via: rustup component add llvm-tools"
    )


def load_public_symbols(
    commands_tsv: str,
    exported_symbols: list[str],
    public_symbols_file: str = "",
) -> list[str]:
    syms: list[str] = []
    for sym in exported_symbols:
        sym = sym.strip()
        if sym:
            syms.append(sym)
    if commands_tsv:
        with open(commands_tsv, "r", encoding="utf-8-sig") as f:
            next(f, None)  # header
            for line in f:
                parts = line.rstrip("\r\n").split("\t")
                if len(parts) >= 4 and parts[3].strip():
                    syms.append(parts[3].strip())
    if public_symbols_file:
        with open(public_symbols_file, "r", encoding="utf-8-sig") as f:
            for line in f:
                sym = line.strip()
                if sym and not sym.startswith("#"):
                    syms.append(sym)
    return list(dict.fromkeys(syms))


def is_public_coff_symbol(sym: str, public_names: set[str]) -> bool:
    if sym in public_names:
        return True
    if sym.startswith("_"):
        stripped = sym[1:]
        if stripped in public_names:
            return True
        if "@" in stripped and stripped.split("@", 1)[0] in public_names:
            return True
    return False


def collect_coff_defined_syms(body: bytes):
    if len(body) < 20:
        return set()
    sig1, sig2 = struct.unpack_from("<HH", body, 0)
    if sig1 == 0 and sig2 == 0xFFFF:
        return None  # short import object
    _machine, _nsec, _ts, sym_ptr, nsyms, _opt_sz, _chars = struct.unpack_from(
        "<HHIIIHH", body, 0
    )
    if sym_ptr == 0 or nsyms == 0:
        return set()
    str_off = sym_ptr + nsyms * 18

    def read_name(rec_off: int) -> str:
        first4, second4 = struct.unpack_from("<II", body, rec_off)
        if first4 == 0:
            end = body.find(b"\x00", str_off + second4)
            if end == -1:
                end = len(body)
            return body[str_off + second4 : end].decode("ascii", errors="replace")
        return body[rec_off : rec_off + 8].split(b"\x00", 1)[0].decode(
            "ascii", errors="replace"
        )

    syms = set()
    i = 0
    while i < nsyms:
        rec_off = sym_ptr + i * 18
        _val, sec_num, _typ, storage, naux = struct.unpack_from(
            "<IhHBB", body, rec_off + 8
        )
        # IMAGE_SYM_CLASS_EXTERNAL (2) with positive section, or WEAK_EXTERNAL (105)
        if (storage == 2 and sec_num > 0) or storage == 105:
            syms.add(read_name(rec_off))
        i += 1 + naux
    return syms


def isolate_coff_archive(
    src_lib: str,
    dst_lib: str,
    machine_arg: str,
    prefix: str,
    public_names: set[str],
    objcopy: str,
    rust_lld: str,
    public_prefix_rename: tuple[str, str] = ("", ""),
) -> None:
    with open(src_lib, "rb") as f:
        data = f.read()
    if not data.startswith(b"!<arch>\n"):
        raise ValueError(f"Not a valid COFF archive: {src_lib}")

    with tempfile.TemporaryDirectory(prefix="edk_iso_") as work_dir:
        pos = 8
        longnames = b""
        defined_syms = set()
        coff_files = []
        dll_imports = defaultdict(list)  # dll_name -> [(sym_name, name_type)]
        idx = 0

        while pos < len(data):
            if pos % 2 == 1:
                pos += 1
            if pos + 60 > len(data):
                break
            hdr = data[pos : pos + 60]
            name = hdr[:16].decode("ascii", errors="replace").strip()
            size = int(hdr[48:58].decode("ascii", errors="replace").strip())
            body = data[pos + 60 : pos + 60 + size]
            pos += 60 + size

            if name == "//":
                longnames = body
                continue
            if name == "/":
                continue

            real = name.rstrip("/")
            if name.startswith("/") and name[1:].isdigit():
                off = int(name[1:])
                end = longnames.find(b"\x00", off)
                if end == -1:
                    end = longnames.find(b"\n", off)
                if end == -1:
                    end = len(longnames)
                real = longnames[off:end].decode("ascii", errors="replace").strip("/")

            if body[:4] == b"\x00\x00\xff\xff":
                parts = body[20:].split(b"\x00")
                sym_name = parts[0].decode("ascii")
                dll_name = parts[1].decode("ascii")
                flags = struct.unpack_from("<H", body, 18)[0]
                name_type = (flags >> 2) & 7
                dll_imports[dll_name].append((sym_name, name_type))
            elif (
                real.lower().endswith(".dll")
                or b"__IMPORT_DESCRIPTOR_" in body
                or b"__NULL_IMPORT_DESCRIPTOR" in body
            ):
                continue
            else:
                idx += 1
                out_path = os.path.join(work_dir, f"m{idx:04d}.obj")
                with open(out_path, "wb") as out:
                    out.write(body)
                ds = collect_coff_defined_syms(body)
                if ds is not None:
                    coff_files.append(out_path)
                    defined_syms |= ds

        keep = {s for s in defined_syms if is_public_coff_symbol(s, public_names)}
        source, dest = public_prefix_rename
        overrides = {
            s: s.replace(source, dest, 1)
            for s in defined_syms
            if source and s.removeprefix("_").startswith(source)
        }
        to_rename = sorted(defined_syms - keep)

        if to_rename:
            redef_path = os.path.join(work_dir, "redef.txt")
            with open(redef_path, "w", encoding="utf-8") as f:
                for s in to_rename:
                    f.write(f"{s} {overrides.get(s, prefix + s)}\n")

            def run_objcopy(obj_path: str) -> None:
                r = subprocess.run(
                    [objcopy, f"--redefine-syms={redef_path}", obj_path],
                    capture_output=True,
                    text=True,
                )
                if r.returncode != 0:
                    raise RuntimeError(f"rust-objcopy failed on {obj_path}: {r.stderr}")

            workers = min(8, max(1, os.cpu_count() or 4))
            with ThreadPoolExecutor(max_workers=workers) as ex:
                list(ex.map(run_objcopy, coff_files))

        inputs = list(coff_files)
        for dll_name, items in dll_imports.items():
            # Deduplicate identical imports across archive members
            seen_items = list(dict.fromkeys(items))
            stem = os.path.splitext(dll_name)[0]
            def_path = os.path.join(work_dir, f"{stem}.def")
            imp_lib = os.path.join(work_dir, f"{stem}.lib")
            with open(def_path, "w", encoding="utf-8") as f:
                f.write(f"LIBRARY {dll_name}\nEXPORTS\n")
                for sym_name, name_type in seen_items:
                    if (
                        machine_arg == "x86"
                        and name_type == 3
                        and sym_name.startswith("_")
                        and "@" in sym_name
                    ):
                        undec = sym_name[1:].split("@", 1)[0]
                        f.write(f"  {sym_name} == {undec}\n")
                    elif (
                        machine_arg == "x86"
                        and name_type == 2
                        and sym_name.startswith("_")
                    ):
                        f.write(f"  {sym_name} == {sym_name[1:]}\n")
                    else:
                        f.write(f"  {sym_name}\n")
            r = subprocess.run(
                [
                    rust_lld,
                    "-flavor",
                    "link",
                    "/lib",
                    f"/machine:{machine_arg}",
                    f"/def:{def_path}",
                    f"/out:{imp_lib}",
                ],
                capture_output=True,
                text=True,
            )
            if r.returncode != 0:
                raise RuntimeError(f"rust-lld /def failed for {dll_name}: {r.stderr}")
            inputs.append(imp_lib)

        tmp_out = os.path.join(work_dir, "isolated.lib")
        rsp_path = os.path.join(work_dir, "lib.rsp")
        with open(rsp_path, "w", encoding="utf-8") as f:
            f.write(f'/OUT:"{tmp_out}"\n')
            for p in inputs:
                f.write(f'"{p}"\n')

        r = subprocess.run(
            [rust_lld, "-flavor", "link", "/lib", f"@{rsp_path}"],
            capture_output=True,
            text=True,
        )
        if r.returncode != 0:
            raise RuntimeError(f"rust-lld /lib failed: {r.stderr}")

        os.makedirs(os.path.dirname(os.path.abspath(dst_lib)), exist_ok=True)
        shutil.copyfile(tmp_out, dst_lib)
        print(
            f"[isolate_staticlib] {os.path.basename(dst_lib)}: "
            f"public={len(keep)}, isolated={len(to_rename)}, "
            f"coff_objs={len(coff_files)}, dll_imports={list(dll_imports.keys())}"
        )


def build_single_obj_gnu_ar(
    obj_path: str, member_name: str, global_syms: list[str], dst_a: str
) -> None:
    """Packs a single ELF relocatable `.o` into a standard GNU `.a` with `/` symbol index."""
    with open(obj_path, "rb") as f:
        obj_bytes = f.read()

    def ar_hdr(name: bytes, size: int) -> bytes:
        return (
            name.ljust(16, b" ")
            + b"0           "
            + b"0     "
            + b"0     "
            + b"100644  "
            + str(size).encode("ascii").ljust(10, b" ")
            + b"`\n"
        )

    strtab = b"".join(s.encode("ascii") + b"\x00" for s in global_syms)
    sym_body_size = 4 + 4 * len(global_syms) + len(strtab)
    sym_pad = sym_body_size % 2
    member_offset = 8 + 60 + sym_body_size + sym_pad

    sym_body = bytearray()
    sym_body.extend(struct.pack(">I", len(global_syms)))
    for _ in global_syms:
        sym_body.extend(struct.pack(">I", member_offset))
    sym_body.extend(strtab)

    out = bytearray(b"!<arch>\n")
    out.extend(ar_hdr(b"/", len(sym_body)))
    out.extend(sym_body)
    if sym_pad:
        out.append(ord("\n"))
    out.extend(ar_hdr((member_name + "/").encode("ascii"), len(obj_bytes)))
    out.extend(obj_bytes)
    if len(obj_bytes) % 2 == 1:
        out.append(ord("\n"))

    os.makedirs(os.path.dirname(os.path.abspath(dst_a)), exist_ok=True)
    with open(dst_a, "wb") as f:
        f.write(out)


def isolate_elf_archive(
    src_a: str,
    dst_a: str,
    public_syms: list[str],
    objcopy: str,
    rust_lld: str,
) -> None:
    with tempfile.TemporaryDirectory(prefix="edk_elf_") as work_dir:
        keep_path = os.path.join(work_dir, "keep.txt")
        with open(keep_path, "w", encoding="utf-8") as f:
            for s in public_syms:
                f.write(s + "\n")

        merged_o = os.path.join(work_dir, "lib_isolated.o")
        cmd = [rust_lld, "-flavor", "gnu", "-r", "-o", merged_o]
        for s in public_syms:
            cmd += ["-u", s]
        cmd.append(src_a)
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"rust-lld -flavor gnu -r failed: {r.stderr}")

        r2 = subprocess.run(
            [objcopy, f"--keep-global-symbols={keep_path}", merged_o],
            capture_output=True,
            text=True,
        )
        if r2.returncode != 0:
            raise RuntimeError(f"rust-objcopy --keep-global-symbols failed: {r2.stderr}")

        build_single_obj_gnu_ar(merged_o, "lib_isolated.o", public_syms, dst_a)
        print(
            f"[isolate_staticlib] {os.path.basename(dst_a)} (ELF): "
            f"public={len(public_syms)}, localized_obj={os.path.getsize(merged_o)} B"
        )


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Isolate internal symbols in a Rust EDK staticlib archive."
    )
    ap.add_argument("src_lib")
    ap.add_argument("dst_lib")
    ap.add_argument("--target", required=True)
    ap.add_argument("--prefix", default="__edk_lib_")
    ap.add_argument("--commands-tsv", default="")
    ap.add_argument("--public-symbols-file", default="")
    ap.add_argument("--public-symbol", action="append", default=[])
    args = ap.parse_args()

    sysroot = subprocess.check_output(["rustc", "--print", "sysroot"], text=True).strip()
    exe_suffix = ".exe" if os.name == "nt" else ""
    objcopy = find_rust_tool(
        sysroot,
        "rust-objcopy" + exe_suffix,
        fallback_names=("llvm-objcopy" + exe_suffix,),
    )
    rust_lld = find_rust_tool(sysroot, "rust-lld" + exe_suffix)

    tsv = args.commands_tsv
    if not tsv and not args.public_symbol and not args.public_symbols_file:
        default_tsv = os.path.join(
            os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "commands.tsv"
        )
        if os.path.isfile(default_tsv):
            tsv = default_tsv

    public_syms = load_public_symbols(tsv, args.public_symbol, args.public_symbols_file)
    if not public_syms:
        raise ValueError(
            "No public symbols specified. Pass --commands-tsv, --public-symbols-file, or --public-symbol."
        )

    if "-linux-" in args.target:
        isolate_elf_archive(args.src_lib, args.dst_lib, public_syms, objcopy, rust_lld)
        return 0

    if args.target.startswith("i686-"):
        machine_arg = "x86"
    elif args.target.startswith("x86_64-"):
        machine_arg = "x64"
    elif args.target.startswith("aarch64-"):
        machine_arg = "arm64"
    else:
        raise ValueError(f"Unsupported Windows COFF target: {args.target}")

    isolate_coff_archive(
        args.src_lib,
        args.dst_lib,
        machine_arg,
        args.prefix,
        set(public_syms),
        objcopy,
        rust_lld,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
