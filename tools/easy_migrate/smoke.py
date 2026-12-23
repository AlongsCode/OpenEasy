"""Run against explicitly trusted x86 FNE directories. No tracked fixture is modified."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


here = Path(__file__).resolve().parent
data = here.parents[1] / "easycl" / "tests" / "data"
parser = argparse.ArgumentParser()
parser.add_argument("--tools", type=Path, default=here / "build-x86")
parser.add_argument("--legacy-dir", type=Path, required=True)
parser.add_argument("--target-dir", type=Path, required=True)
parser.add_argument("--host", type=Path, required=True)
parser.add_argument("--easycl", type=Path, default=here.parents[1] / "easycl" / "build-x86" / "easycl.exe")
parser.add_argument("--timeout-test", action="store_true")
args = parser.parse_args()
exe = args.tools / "easy_migrate.exe"
designer = args.tools / "easy_migrate_test.exe"
easycl = args.easycl.resolve()
resolved_target = args.target_dir.resolve()
if resolved_target.name.lower() == "libs":
    toolchain = resolved_target.parent
elif resolved_target.parent.name.lower() == "lib":
    toolchain = resolved_target.parents[1]
else:
    toolchain = resolved_target
env = dict(os.environ, EASY_FNE_HOST32=str(args.host.resolve()))
dirs = ["--legacy-dir", args.legacy_dir, "--target-dir", args.target_dir]


def find_fne(root, stem):
    for candidate in (
        root / stem / "native" / "win32" / f"{stem}.fne",
        root / "libs" / stem / "native" / "win32" / f"{stem}.fne",
        root / f"{stem}.fne",
        root / "lib" / "win32" / f"{stem}.fne",
    ):
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(f"Missing {stem}.fne under {root}")


def run(*argv, status, environment=env):
    p = subprocess.run([exe, *argv], capture_output=True, env=environment, timeout=40)
    report = json.loads(p.stdout)
    assert report["status"] == status, report["issues"]
    assert p.returncode == {"blocked": 1, "repair": 2}.get(status, 0)
    return report


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


with tempfile.TemporaryDirectory() as temp:
    folder = Path(temp)
    for name in ("console_return", "counted_console", "blank", "component_forms"):
        source = data / (name + ".e")
        out = folder / source.name
        log = out.with_suffix(".json")
        original = digest(source)
        info = run("inspect", source, status="inspected")
        assert info["runtime"] == "krnln" and not info["resolved"]
        assert info["sha256"] == original
        result = run("convert", source, *dirs, "--out", out, "--report", log, status="converted")
        assert json.loads(log.read_bytes()) == result and original == digest(source)
        # Fully resolved calls keep their record lengths, including inside folded loops.
        assert result["pending"] == 0
        assert all(b["newOffset"] == b["offset"] for b in result["bindings"] if "command" in b)
        converted = run("inspect", out, status="inspected")
        assert (converted["sourceMajor"], converted["sourceMinor"]) == (5, 1)
        deps = converted["dependencies"]
        assert deps[0]["file"] == "ert" and deps[0]["guid"] == "87258059a3ac402492c639ed2c6c1fa3"
        assert deps[1:-1] == info["dependencies"][1:]
        assert [r["file"].lower() for r in result["resolved"]] == ["krnln.fne", "ert.fne", "win32.fne"]
        if info["forms"]:
            assert deps[-1]["file"] == "win32"
            if name == "component_forms":
                assert deps[1]["file"] == "BmpOperate" and deps[2]["file"] == "btdownload"
            subprocess.run([designer, out, args.target_dir], env=env, timeout=40, check=True)
        else:
            assert result["restored"] and [d["file"] for d in deps] == ["ert", "win32"]
        print(f"{name} OK")

    previous = digest(out)
    run("convert", source, *dirs, "--out", out, status="blocked")
    run("convert", source, *dirs, "--out", source, status="blocked")
    again = folder / "again.e"
    run("convert", out, *dirs, "--out", again, status="blocked")
    assert digest(source) == original and digest(out) == previous and not again.exists()

    missing = folder / "missing"
    missing.mkdir()
    shutil.copyfile(find_fne(args.target_dir, "ert"), missing / "ert.fne")
    blocked = folder / "blocked.json"
    result = run("convert", data / "blank.e", "--legacy-dir", args.legacy_dir, "--target-dir",
                 missing, "--out", again, "--report", blocked, status="blocked")
    assert "win32" in result["issues"][-1]["message"] and not again.exists()
    assert json.loads(blocked.read_bytes()) == result
    # Conversion needs no extensions in either directory.
    shutil.copyfile(find_fne(args.target_dir, "win32"), missing / "win32.fne")
    result = run("convert", data / "component_forms.e", "--legacy-dir", args.legacy_dir,
                 "--target-dir", missing, "--out", again, status="converted")
    assert not result["issues"]
    deps = run("inspect", again, status="inspected")["dependencies"]
    assert [d["file"] for d in deps] == ["ert", "BmpOperate", "btdownload", "win32"]
    subprocess.run([designer, again, missing], env=env, timeout=40, check=True)

    # Even an actual spec command must keep its slot and ID without spec.fne.
    partial = folder / "partial.e"
    source = data / "constant_count.e"
    result = run("convert", source, "--legacy-dir", args.legacy_dir,
                 "--target-dir", missing, "--out", partial, status="converted")
    assert result["pending"] == 0 and result["restored"] > 1
    deps = run("inspect", partial, status="inspected")["dependencies"]
    assert deps[1:-1] == result["dependencies"][1:]
    calls = [b for b in result["bindings"] if b.get("slot") == 1]
    assert calls and all(b["newSlot"] == 1 and b["newCommand"] == b["command"] for b in calls)

    # Deleted custom types, their members, and old variable IDs survive only
    # in the lost-program names. Conversion must keep readable pending text
    # with fresh declarations, then the compiler must restore and build it.
    stale = folder / "stale_members.ert.e"
    stale_source = data / "stale_members.e"
    original = digest(stale_source)
    result = run("convert", stale_source, *dirs, "--out", stale, status="repair")
    assert result["pending"] == 8 and result["restored"] > 0
    repairs = [i for i in result["issues"] if i["severity"] == "repair"]
    assert len(repairs) == result["pending"]
    assert any(i.get("handler") == "_时钟2_周期事件" and i.get("offset") == 248 for i in repairs)
    assert original == digest(stale_source)
    checked = subprocess.run([str(easycl), "check", str(stale), "--x64", "--toolchain", str(toolchain)],
                             capture_output=True, encoding="utf-8", errors="replace", timeout=120)
    assert checked.returncode == 0, checked.stderr
    built = folder / "stale_members.exe"
    subprocess.run([str(easycl), "compile", str(stale), "--x64", "--toolchain", str(toolchain),
                    "-o", str(built)], check=True, capture_output=True, timeout=120)
    assert built.is_file() and built.stat().st_size > 0
    print("stale custom-type members OK")

    # Legacy compiled .ec (stripped statementOffsets/blocks and local names) must upgrade cleanly
    # to a UTF-8 ERT FileType::Module .ec, while WTLE password-encrypted .ec fails closed.
    legacy_ec = folder / "legacy_mod.ec"
    enc_ec = folder / "legacy_mod_enc.ec"
    ert_ec = folder / "ert_mod.ec"
    subprocess.run([designer, "--make-legacy-ec", data / "console_return.e", legacy_ec, enc_ec],
                   check=True, capture_output=True, timeout=40)
    ec_res = run("convert", legacy_ec, *dirs, "--out", ert_ec, status="converted")
    assert ec_res["fileType"] == 3 and ec_res["pending"] == 0 and ec_res["restored"] > 0
    ec_insp = run("inspect", ert_ec, status="inspected")
    assert ec_insp["runtime"] == "ert" and ec_insp["fileType"] == 3 and ec_insp["charset"] == 5
    ec_chk = subprocess.run([str(easycl), "check", str(ert_ec), "--toolchain", str(toolchain)],
                            capture_output=True, encoding="utf-8", errors="replace", timeout=60)
    assert ec_chk.returncode == 0, ec_chk.stderr
    enc_out = folder / "enc_out.ec"
    enc_res = run("convert", enc_ec, *dirs, "--out", enc_out, status="blocked")
    assert not enc_out.exists() and enc_res["issues"]
    print("legacy .ec auto-upgrade & WTLE fail-closed OK")

    shutil.copyfile(missing / "ert.fne", missing / "krnln.fne")
    run("inspect", source, "--legacy-dir", missing, status="blocked")
    if args.timeout_test:
        env2 = dict(env, EASY_FNE_HOST32=str(designer.resolve()))
        result = run("inspect", source, "--legacy-dir", args.legacy_dir, status="blocked", environment=env2)
        assert "15" in result["issues"][-1]["message"]
    print("Identity, missing dependency and no-overwrite checks OK")
