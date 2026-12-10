"""Verify the extracted app's bundled backend lifecycle under Xvfb."""

from __future__ import annotations

import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def wait_for(check, failure, process=None):
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        result = check()
        if result:
            return result
        if process is not None and process.poll() is not None:
            raise RuntimeError(f"Paraelio exited with status {process.returncode}. {failure}")
        time.sleep(0.1)
    raise RuntimeError(failure)


def request(socket_path, command):
    try:
        with socket.socket(socket.AF_UNIX) as connection:
            connection.settimeout(2)
            connection.connect(str(socket_path))
            args = {"timeout": 0} if command == "events" else {}
            connection.sendall(json.dumps({"command": command, "args": args}).encode() + b"\n")
            with connection.makefile("rb") as response:
                line = response.readline()
                return json.loads(line) if line else None
    except (FileNotFoundError, ConnectionRefusedError, ConnectionResetError, BrokenPipeError):
        return None


def dump_app_logs(root):
    logs = root / "state" / "paraelio" / "logs"
    for path in sorted(logs.glob("*.log")) if logs.is_dir() else []:
        print(f"--- {path.name} ---", file=sys.stderr)
        print(path.read_text(errors="replace"), file=sys.stderr)


def window_id(pid):
    windows = subprocess.check_output(["wmctrl", "-lp"], text=True, timeout=3)
    for line in windows.splitlines():
        window, _, owner, *_ = line.split(maxsplit=3)
        if int(owner) == pid:
            return window
    return None


def smoke(app_path):
    with tempfile.TemporaryDirectory(prefix="paraelio-smoke-") as directory:
        root = Path(directory)
        runtime = root / "runtime"
        runtime.mkdir(mode=0o700)
        socket_path = runtime / "muse-backend.sock"
        pid_file = root / "config/muse-backend/muse-backend.pid"
        env = {
            **os.environ,
            "XDG_CONFIG_HOME": str(root / "config"),
            "XDG_CACHE_HOME": str(root / "cache"),
            "XDG_DATA_HOME": str(root / "data"),
            "XDG_STATE_HOME": str(root / "state"),
            "XDG_RUNTIME_DIR": str(runtime),
            "QT_QPA_PLATFORM": "xcb",
            "QT_QUICK_BACKEND": "software",
        }
        wm = subprocess.Popen(["openbox"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        app = None
        try:
            wait_for(
                lambda: subprocess.run(
                    ["wmctrl", "-m"], check=False, stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL, timeout=3
                ).returncode == 0,
                "The X11 window manager did not start.",
            )
            app = subprocess.Popen([app_path], env=env)
            reply = wait_for(
                lambda: request(socket_path, "status"),
                "The bundled backend did not answer IPC.",
                process=app,
            )
            if reply.get("ok") is not True or "is_playing" not in reply.get("data", {}):
                raise RuntimeError("The bundled backend returned an invalid playback status.")
            backend_pid = int(pid_file.read_text())
            window = wait_for(lambda: window_id(app.pid), "Paraelio did not open a window.")

            first_instance = request(socket_path, "events")["data"]["instance"]
            # The backend service is either the managed process or its bootloader's child.
            process_group = os.getpgid(backend_pid)
            bootloader_status = Path(f"/proc/{process_group}/status").read_text().splitlines()
            if f"PPid:\t{app.pid}" not in bootloader_status:
                raise RuntimeError("The backend is outside the process group started by Paraelio.")
            os.kill(backend_pid, signal.SIGKILL)

            def restarted_instance():
                events = request(socket_path, "events")
                if events and events["ok"] and events["data"]["instance"] != first_instance:
                    return events["data"]["instance"]
                return None

            instance = wait_for(
                restarted_instance, "The bundled backend did not restart after a crash.", process=app
            )
            backend_pid = int(pid_file.read_text())
            if request(socket_path, "queue")["data"]["instance"] != instance:
                raise RuntimeError("The restarted backend returned a queue from another instance.")

            subprocess.run(["wmctrl", "-ic", window], check=True, timeout=3)
            try:
                status = app.wait(timeout=15)
            except subprocess.TimeoutExpired:
                app.kill()
                app.wait()
                dump_app_logs(root)
                raise RuntimeError("Paraelio did not exit after its window was closed.") from None
            if status != 0:
                dump_app_logs(root)
                raise RuntimeError(f"Paraelio exited unsuccessfully (status {status}).")
            wait_for(
                lambda: not pid_file.exists() and not socket_path.exists()
                and not Path(f"/proc/{backend_pid}").exists(),
                "The bundled backend did not shut down cleanly.",
            )
        finally:
            for process in (app, wm):
                if process is not None and process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)
    print("Paraelio launched the bundled backend, recovered it after a crash, and shut it down.")


if __name__ == "__main__":
    smoke(Path(sys.argv[1]).resolve(strict=True))
