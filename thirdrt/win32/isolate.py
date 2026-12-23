"""Use the same Rust COFF isolation as the Internet support library."""
import argparse
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "scripts"))
from isolate_staticlib import find_rust_tool, isolate_coff_archive

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source")
    parser.add_argument("output")
    parser.add_argument("target", choices=["i686-pc-windows-msvc", "x86_64-pc-windows-msvc"])
    args = parser.parse_args()
    sysroot = subprocess.check_output(["rustc", "--print", "sysroot"], text=True).strip()
    commands = (root / "ert/commands.tsv").read_text(encoding="utf-8").splitlines()[1:]
    public = {line.split("\t")[3].replace("krnln_", "win32_", 1) for line in commands}
    public.update({"win32_ProcessNotifyLib", "win32_static_lib_info"})
    isolate_coff_archive(
        args.source, args.output, "x86" if args.target.startswith("i686") else "x64",
        "__edk_win32_", public, find_rust_tool(sysroot, "rust-objcopy.exe"),
        find_rust_tool(sysroot, "rust-lld.exe"), ("krnln_GetInterface_", "win32_GetInterface_"),
    )


if __name__ == "__main__":
    main()
