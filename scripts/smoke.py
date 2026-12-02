"""Check the local C++/Mock/SQLite round-trip and clean up both child processes."""
import argparse
from concurrent.futures import Future, TimeoutError as StartupTimeout
from contextlib import contextmanager, closing, suppress
import os
from pathlib import Path
import socket
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "agent"))
from framing import read_frame, write_frame


@contextmanager
def running(command, *, env=None, console_group=False, stdout=subprocess.PIPE):
    creationflags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" and console_group else 0
    with subprocess.Popen(command, stdout=stdout, text=True, encoding="utf-8",
                          env=env, creationflags=creationflags) as process:
        try:
            yield process
        finally:
            if process.poll() is None:
                with suppress(ProcessLookupError):
                    process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    with suppress(ProcessLookupError):
                        process.kill()
                    process.wait(timeout=5)


def read_startup_line(process, timeout=8):
    """Wait for one flushed stdout line, including on Windows pipes."""
    result = Future()

    def read_line():
        try:
            result.set_result(process.stdout.readline().strip())
        except (OSError, UnicodeError, ValueError) as error:
            result.set_exception(error)

    threading.Thread(target=read_line, daemon=True).start()
    try:
        return result.result(timeout)
    except StartupTimeout:
        raise RuntimeError("service did not announce its port within the startup timeout") from None


def read_agent_port(process):
    greeting = read_startup_line(process)
    if not greeting.isdecimal() or not 1 <= int(greeting) <= 65535:
        raise RuntimeError("Agent did not announce a valid loopback port")
    return int(greeting)


def choose_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def request(port, request_id, host="127.0.0.1"):
    with socket.create_connection((host, port), timeout=3) as sock:
        write_frame(sock, {"op": "ping", "id": request_id})
        return read_frame(sock)


def wait_for_game(game, port, host="127.0.0.1"):
    deadline = time.monotonic() + 5
    while game.poll() is None and time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=0.2):
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("C++ service did not start")


def verify_database(path):
    with closing(sqlite3.connect(path)) as connection:
        rows = connection.execute("SELECT id, agent_reply FROM smoke_requests").fetchall()
    if rows != [("smoke-1", "山门通信正常。")]:
        raise AssertionError(f"Unexpected database rows: {rows}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    options = parser.parse_args()
    output = ROOT / "build" / "smoke"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temporary:
        database = Path(temporary) / "probe.sqlite3"
        game_port = choose_port()
        mock_command = [sys.executable, "-B", str(ROOT / "agent" / "rpc_server.py"), "--port", "0"]
        with running(mock_command) as mock:
            agent_port = read_agent_port(mock)
            game_command = [str(options.server.resolve()), str(game_port), str(agent_port), str(database)]
            with running(game_command) as game:
                wait_for_game(game, game_port)
                expected = {"ok": True, "id": "smoke-1", "agent": "山门通信正常。", "stored": True}
                for _ in range(2):
                    response = request(game_port, "smoke-1")
                    if response != expected:
                        raise AssertionError(f"Unexpected response: {response}")
                verify_database(database)
                mock.terminate()
                mock.wait(timeout=2)
                unavailable = request(game_port, "smoke-2")
                if unavailable != {"ok": False, "id": "smoke-2", "error": "agent_unavailable"}:
                    raise AssertionError(f"Unexpected failure response: {unavailable}")
                verify_database(database)
    print("PASS: TCP frame, Python Mock reply, SQLite write and deduplication, Mock unavailable")


if __name__ == "__main__":
    main()
