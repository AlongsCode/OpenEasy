"""Compile both AAR targets. Add --device SERIAL to run the consumer under ART."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import uuid
import zipfile


def run_consumer(root: Path, serial: str):
    sdk = Path(os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT") or
               Path.home() / "AppData/Local/Android/Sdk")
    d8 = max(sdk.glob("build-tools/*/lib/d8.jar"),
             key=lambda p: tuple(int(v) for v in p.parents[1].name.split(".") if v.isdigit()), default=None)
    if d8 is None:
        raise SystemExit("Install Android build-tools and set ANDROID_HOME")

    def adb(*args, check=True):
        try:
            result = subprocess.run([sdk / "platform-tools/adb", "-s", serial, *args],
                                    timeout=30 if check else 5, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        except subprocess.TimeoutExpired:
            if not check:
                return ""
            raise SystemExit(f"ADB timeout on {serial}: {' '.join(map(str, args))}") from None
        output = result.stdout.decode("utf-8", "replace").strip()
        if result.returncode and check:
            raise RuntimeError(output or f"adb exited with status {result.returncode}")
        return output

    abi = adb("shell", "getprop", "ro.product.cpu.abi").split("\n")[-1]
    if abi not in ("x86_64", "arm64-v8a", "armeabi-v7a"):
        raise SystemExit(f"Unsupported device ABI: {abi}")
    folder = root / abi
    library = folder / "liboe_Calc.so"
    with zipfile.ZipFile(folder / "Calc.aar") as aar:
        library.write_bytes(aar.read(f"jni/{abi}/{library.name}"))
    dex = folder / "test.jar"
    java = Path(os.environ["JAVA_HOME"]) / "bin/java" if os.getenv("JAVA_HOME") else "java"
    subprocess.run([java, "-cp", d8, "com.android.tools.r8.D8", "--min-api", "28", "--output", dex,
                    folder / "classes.jar", folder / "UseCalc.class"], check=True)
    remote = "/data/local/tmp/openeasy-aar-" + uuid.uuid4().hex
    adb("shell", "mkdir", remote)
    try:
        adb("push", dex, library, remote + "/")
        adb("shell", "chmod", "444", f"{remote}/{dex.name}")
        dalvik = "dalvikvm32" if abi == "armeabi-v7a" else "dalvikvm64"
        log = adb("shell", dalvik, f"-Djava.library.path={remote}", "-cp", f"{remote}/{dex.name}", "UseCalc")
        if "UseCalc passed" not in log:
            raise AssertionError(log)
        print(f"{serial} ({abi}): Java AAR assertions passed")
    finally:
        adb("shell", "rm", "-f", f"{remote}/{dex.name}", f"{remote}/{library.name}", check=False)
        adb("shell", "rmdir", remote, check=False)


def test(compiler: Path, toolchain: Path, device=None):
    example = Path(__file__).resolve().parents[2] / "examples/安卓-导出计算库/安卓-导出计算库.eproj"
    hint = toolchain / "tools/android-ndk.path"
    if hint.is_file() and not os.getenv("ANDROID_NDK_HOME") and not os.getenv("ANDROID_NDK_ROOT"):
        os.environ["ANDROID_NDK_HOME"] = hint.read_text(encoding="utf-8-sig").strip()
    javac = Path(os.environ["JAVA_HOME"]) / "bin/javac" if os.getenv("JAVA_HOME") else "javac"
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        consumer = root / "UseCalc.java"
        consumer.write_text("""
            import org.alongscode.openeasy.lib.Calc;
            import java.util.Arrays;
            class UseCalc {
                public static void main(String[] args) {
                    if (Calc.求和(40, 2) != 42 || !Calc.取反(false) ||
                        Calc.乘积(1.5, 2f) != 3.0 || Calc.传递长整数(5000000000L) != 5000000000L)
                        throw new AssertionError("scalar");
                    if (Calc.累加(2) != 7 || Calc.累加(3) != 10) throw new AssertionError("state");
                    Calc.清零();
                    if (Calc.累加(0) != 0) throw new AssertionError("reset");

                    if (!"咖啡☕🍵 × 3".equals(Calc.生成摘要("咖啡☕🍵", 3)) ||
                        !" × 0".equals(Calc.生成摘要("", 0))) throw new AssertionError("text");
                    try {
                        Calc.生成摘要("A" + (char) 0 + "B", 1);
                        throw new AssertionError("embedded NUL");
                    } catch (IllegalArgumentException expected) {
                        // A failed conversion must not poison the next call.
                    }
                    byte[] data = {0, -1};
                    byte[] frame = Calc.添加帧头(data);
                    if (!Arrays.equals(frame, new byte[]{79, 69, 0, -1}) ||
                        !Arrays.equals(Calc.添加帧头(new byte[0]), new byte[]{79, 69}))
                        throw new AssertionError("binary");
                    frame[2] = 1;
                    if (!Arrays.equals(data, new byte[]{0, -1})) throw new AssertionError("binary alias");

                    Calc.商品 item = new Calc.商品();
                    item.名称 = "咖啡";
                    item.库存 = 8;
                    Calc.商品 sold = Calc.登记销售(item, 3);
                    if (sold.库存 != 5 || item.库存 != 8 || !"咖啡".equals(sold.名称))
                        throw new AssertionError("record");
                    int[] counts = {2, 5, 8};
                    Calc.统计结果 result = Calc.汇总(counts);
                    if (result.总计 != 15 || !Arrays.equals(counts, result.明细) ||
                        Calc.汇总(new int[0]).明细.length != 0 || Calc.合计(new int[0]) != 0)
                        throw new AssertionError("array");
                    try {
                        Calc.计算增量(result, 1);  // No preceding period, index 0 fails inside ERT.
                        throw new AssertionError("missing bounds error");
                    } catch (Calc.EasyException e) {
                        if (e.code == 0 || !e.source.startsWith("ERT")) throw new AssertionError(e);
                    }
                    if (Calc.计算增量(result, 2) != 3) throw new AssertionError("runtime recovery");
                    result.明细[0] = 99;
                    if (counts[0] != 2) throw new AssertionError("array alias");

                    try {
                        Calc.安全取值(counts, 0);
                        throw new AssertionError("missing exception");
                    } catch (Calc.EasyException e) {
                        if (e.code != 400 || !"索引超出范围".equals(e.getMessage()) ||
                            e.source == null || e.callStack == null) throw new AssertionError(e);
                    }
                    if (Calc.安全取值(counts, 1) != 2) throw new AssertionError("recovery");
                    System.out.println("UseCalc passed");
                }
            }
        """, encoding="utf-8")
        for flag, abi, elf_class, machine in [
            ("--android-x64", "x86_64", 2, 62),
            ("--android-arm64", "arm64-v8a", 2, 183),
            ("--android-armv7a", "armeabi-v7a", 1, 40),
        ]:
            output = root / abi / "Calc.aar"
            output.parent.mkdir()
            subprocess.run([compiler, "compile", example, "--toolchain", toolchain, flag, "-o", output], check=True)
            with zipfile.ZipFile(output) as aar:
                assert b'android:minSdkVersion="28"' in aar.read("AndroidManifest.xml")
                assert b"org.alongscode.openeasy.lib.Calc$*" in aar.read("proguard.txt")
                native = aar.read(f"jni/{abi}/liboe_Calc.so")
                assert native[:6] == bytes([0x7F, ord("E"), ord("L"), ord("F"), elf_class, 1]) and int.from_bytes(native[18:20], "little") == machine
                classes = output.parent / "classes.jar"
                classes.write_bytes(aar.read("classes.jar"))
            subprocess.run([javac, "-proc:none", "-encoding", "UTF-8", "--release", "8", "-cp", classes,
                            "-d", output.parent, consumer], check=True)
        if device:
            run_consumer(root, device)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("toolchain", type=Path)
    parser.add_argument("--device", help="ADB serial of an Android 9+ x86_64 or arm64-v8a device")
    args = parser.parse_args()
    test(args.compiler.resolve(), args.toolchain.resolve(), args.device)
