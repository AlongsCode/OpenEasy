"""Focused device selection and debugger ownership checks. No device required."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import call, patch

import android_adb as adb


class AndroidDebug(unittest.TestCase):
    def setUp(self):
        exe = patch.object(Path, "is_file", return_value=True)
        self.addCleanup(exe.stop)
        exe.start()

    def test_abi_and_selection(self):
        devices = ("List of devices attached\nemulator-5554 device model:NX789S transport_id:1\n"
                   "phone unauthorized transport_id:2")
        with patch.object(adb, "_run", side_effect=[devices, "x86_64,x86,arm64-v8a"]):
            self.assertEqual(adb.select_device(".", "emulator-5554", "arm64-v8a"), "emulator-5554")
        with patch.object(adb, "_run", return_value=devices):
            with self.assertRaisesRegex(SystemExit, "--device"):
                adb.select_device(".")
            with self.assertRaisesRegex(SystemExit, "unauthorized"):
                adb.select_device(".", "phone")
        with patch.object(adb, "_run", return_value=devices.replace("unauthorized", "device")):
            with self.assertRaisesRegex(SystemExit, "--device"):
                adb.select_device(".")
        with patch.object(adb, "_run", side_effect=[devices, "x86_64,x86"]):
            with self.assertRaisesRegex(SystemExit, "arm64-v8a"):
                adb.select_device(".", "emulator-5554", "arm64-v8a")

    def test_usb_selected_over_emulator(self):
        devices = ("List of devices attached\nemulator-5554 device model:Emulator\n"
                   "PHONE1 device usb:1-1 model:Handset transport_id:2")
        sock = "localabstract:oe_dbg_" + "a" * 16
        def run(prefix, *args, **kwargs):
            if args == ("devices", "-l"):
                return devices
            self.assertEqual(prefix[1:], ["-s", "PHONE1"])
            if "getprop" in args:
                return "arm64-v8a"
            if "pidof" in args:
                return "42"
            if "--list" in args:
                return f"UsbFfs {sock} tcp:3456"
            return "ok"
        with patch.object(adb, "_run", side_effect=run) as commands, patch.object(adb, "_follow") as follow:
            adb.deploy(".", "test.apk", "org.test", ".Main", "arm64-v8a", serial="PHONE1", debug=True,
                       source_port=3456, token="a" * 32)
            commands.assert_any_call(adb._adb(".", "PHONE1"), "shell", "am", "start", "-S",
                                     "-n", "org.test/.Main", timeout=60)
            self.assertFalse(any("--no-streaming" in c.args for c in commands.call_args_list))
            self.assertEqual(follow.call_args.args[2], "42")
            self.assertEqual(commands.call_args.args[1:], ("reverse", "--remove", sock))

    def test_usb_rejected(self):
        with patch.object(adb, "_run", side_effect=SystemExit("offline")) as run:
            with self.assertRaisesRegex(SystemExit, "adb reverse"), adb._source_route(["adb"], 3456, "a" * 32):
                self.fail("must not start after failed reverse")
            run.assert_called_once()
        with patch.object(adb, "select_device", return_value="phone"), \
                patch.object(adb, "_run", side_effect=SystemExit("INSTALL_FAILED_USER_RESTRICTED")):
            with self.assertRaisesRegex(SystemExit, "USB 安装"):
                adb.deploy(".", "test.apk", "org.test", ".Main", "arm64-v8a", debug=True)

    def test_stop_during_install(self):
        with TemporaryDirectory() as root, patch.object(adb, "select_device", return_value="emulator-5554"):
            signal = Path(root) / "stop"
            def install(*args, **kwargs):
                if args[1] == "install":
                    signal.touch()
                return "ok"
            with patch.object(adb, "_run", side_effect=install) as run:
                adb.deploy(".", "test.apk", "org.test", ".Main", "x86_64", debug=True, stop_file=signal)
                self.assertTrue(any("--no-streaming" in x.args for x in run.call_args_list))
                self.assertFalse(any("start" in x.args for x in run.call_args_list))

    def test_source_route_ownership(self):
        sock = "localabstract:oe_dbg_" + "a" * 16
        for target in ("tcp:3456", "tcp:4567"):
            with self.subTest(target=target), patch.object(adb, "_run", return_value=f"host-10 {sock} {target}") as run:
                with self.assertRaises(KeyboardInterrupt), adb._source_route(["adb"], 3456, "a" * 32):
                    raise KeyboardInterrupt
                run.assert_any_call(["adb"], "reverse", "--no-rebind", sock, "tcp:3456")
                self.assertEqual(call(["adb"], "reverse", "--remove", sock) in run.call_args_list,
                                 target == "tcp:3456")

    def test_stop_does_not_affect_new_process_or_forward(self):
        for pid in ("123", "456"):
            with self.subTest(pid=pid), patch.object(adb, "select_device", return_value="one"), \
                    patch.object(adb, "_pid", side_effect=["123", pid]), \
                    patch.object(adb, "_follow", side_effect=KeyboardInterrupt), \
                    patch.object(adb.subprocess, "run", return_value=adb.subprocess.CompletedProcess([], 0, b"123\n")), \
                    patch.object(adb, "_run") as run:
                run.side_effect = lambda *args, **kwargs: (f"one tcp:8700 jdwp:{pid}" if "--list" in args else "Status: ok")
                adb.deploy(".", "test.apk", "org.test", ".Main", "x86_64", debug=True, debug_port=8700)
                one = adb._adb(".", "one")
                run.assert_any_call(one, "forward", "--no-rebind", "tcp:8700", "jdwp:123")
                self.assertEqual(call(one, "shell", "am", "force-stop", "org.test") in run.call_args_list,
                                 pid == "123")
                self.assertEqual(call(one, "forward", "--remove", "tcp:8700") in run.call_args_list,
                                 pid == "123")


if __name__ == "__main__":
    unittest.main()
