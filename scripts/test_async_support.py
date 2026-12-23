"""Exercise three async FNEs with the same Easy console program on Windows and Linux."""
import argparse
from contextlib import ExitStack
import http.server
from pathlib import Path
import socket
import socketserver
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]


def exercise(exe):
    # Use the same HTTP range and passive FTP servers as the native downlib test.
    sys.path.insert(0, str(ROOT / "thirdrt/downlib/tests"))
    import loopback

    class Http(loopback.Http):
        def do_GET(self):
            if self.path.endswith("/slow"):
                time.sleep(1)
            super().do_GET()

    # Only for the local ESSLayer fixture. Use its existing test_rsa_keypair inputs.
    p, q = (1 << 128) - 159, (1 << 128) - 173
    e = 65537
    d = pow(e, -1, (p - 1) * (q - 1))
    local = ("127.0.0.1", 0)
    with ExitStack() as stack:
        httpd = stack.enter_context(http.server.ThreadingHTTPServer(local, Http))
        ftp = stack.enter_context(socketserver.ThreadingTCPServer(local, loopback.Ftp))
        for server in (httpd, ftp):
            server.daemon_threads = True
            threading.Thread(target=server.serve_forever, args=(0.05,), daemon=True).start()
            stack.callback(server.shutdown)

        # TCP accepts the connection but no handshake response is sent.
        silent = stack.enter_context(socket.socket())
        silent.bind(local)
        silent.listen()
        with socket.socket() as available:
            available.bind(local)
            port = available.getsockname()[1]

        folder = stack.enter_context(tempfile.TemporaryDirectory(dir=Path.cwd()))
        output = Path(folder) / "transfer.bin"
        cmd = [exe, f"http://127.0.0.1:{httpd.server_port}/test",
               f"ftp://127.0.0.1:{ftp.server_address[1]}/test", str(output),
               str(port), f"{e:X}", f"{d:X}", f"{p*q:X}", str(silent.getsockname()[1])]
        result = subprocess.run(cmd, capture_output=True, timeout=25)
        size = len(loopback.data)
        expected = ["rpc-invalid=400", "rpc=真,reply-ok", "handshake-timeout=408",
                    "handshake=真", "no-transfer=409", f"download={size}", f"late={size}",
                    f"upload={size}", "stopped=499"]
        lines = result.stdout.decode("utf-8").splitlines()
        if result.returncode or lines != expected:
            raise SystemExit(f"exit {result.returncode}, expected {expected}, got {lines}\n"
                             + result.stderr.decode("utf-8", "replace")[-1000:])
        if output.read_bytes() != loopback.data or loopback.Ftp.stored != loopback.data:
            raise SystemExit("HTTP or FTP payload mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "bin")
    parser.add_argument("--wsl-python", default="python3", help="Python 3.9+ interpreter in WSL")
    parser.add_argument("--run", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.run:
        return exercise(args.run.resolve())
    from test_matrix import TARGETS, built_program, clear_toolchain_overrides, run, wsl_path
    clear_toolchain_overrides()
    project = ROOT / "easycl/tests/data/async_support.e"
    for target in TARGETS:
        with built_program(args.bin.resolve(), project, target) as (cwd, command):
            # Start both client and fixtures on the same side of the WSL network boundary.
            if target.startswith("linux"):
                python = [*command[:-1], args.wsl_python, "-B", wsl_path(Path(__file__).resolve())]
            else:
                python = [sys.executable, "-B", "-X", "utf8", Path(__file__).resolve()]
            run(*python, "--run", command[-1], cwd=cwd, timeout=40)
        print(f"PASS {target} RPC / ESSLayer / HTTP / FTP", flush=True)


if __name__ == "__main__":
    main()
