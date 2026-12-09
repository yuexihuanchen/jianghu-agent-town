"""Build and launch Zhongnan from a source checkout."""
import argparse
from contextlib import ExitStack, contextmanager
import hashlib
import ipaddress
import re
from getpass import GetPassWarning, getpass
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import warnings

from scripts.smoke import ROOT, choose_port, read_agent_port, request, running, wait_for_game


def executable(name, configured, candidates=()):
    if configured:
        path = Path(configured).expanduser().resolve()
        if path.is_file():
            return str(path)
        raise RuntimeError(f"找不到 {name}：{path}")
    found = shutil.which(name)
    if found:
        return found
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    raise RuntimeError(f"找不到 {name}。请参考 README 安装原生依赖。")


def python_runtime(cache, override, env):
    if override:
        return executable("Python", override)
    environment = cache / "venv"
    interpreter = environment / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    if not interpreter.is_file():
        subprocess.run([sys.executable, "-m", "venv", environment], env=env, check=True)
    requirements = ROOT / "agent/requirements-portable.txt"
    fingerprint = hashlib.sha256(requirements.read_bytes()).hexdigest()
    stamp = environment / "jianghu-requirements.sha256"
    if not stamp.exists() or stamp.read_text().strip() != fingerprint:
        subprocess.run([interpreter, "-m", "pip", "install", "--no-cache-dir", "-r", requirements],
                       env=env, check=True)
        stamp.write_text(fingerprint + "\n")
    return str(interpreter)


def build_server(build, interpreter, prefix, env):
    cmake = executable("cmake", None, [ROOT / ".local/cmake/cmake/data/bin/cmake"])
    configuration = [
        cmake, "-S", str(ROOT / "server"), "-B", str(build),
        "-DCMAKE_BUILD_TYPE=Release", "-DZHONGNAN_USE_BUNDLED_RPC=OFF",
        "-DZHONGNAN_RPC_PYTHON_DIR=" + str(build / "rpc-python"),
        "-DPython3_EXECUTABLE=" + interpreter,
    ]
    if prefix:
        configuration.append("-DCMAKE_PREFIX_PATH=" + str(prefix))
    if os.name == "nt":
        ninja = shutil.which("ninja", path=env["PATH"])
        compiler = shutil.which("g++", path=env["PATH"])
        if not ninja or not compiler:
            raise RuntimeError("Windows 构建需要 MSYS2 UCRT64 的 g++ 和 ninja，请将它们加入 PATH。")
        configuration += ["-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + ninja,
                          "-DCMAKE_CXX_COMPILER=" + compiler]
    subprocess.run(configuration, env=env, check=True)
    subprocess.run([cmake, "--build", build, "--parallel", "2"], env=env, check=True)


@contextmanager
def profile_lock(folder, name):
    folder.mkdir(parents=True, exist_ok=True)
    with (folder / name).open("a+b") as lock:
        try:
            if os.name == "nt":
                import msvcrt
                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise RuntimeError(f"目录正在使用：{folder}") from error
        yield


def ready(port, host="127.0.0.1"):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        try:
            if request(port, "launcher-readiness", host).get("ok"):
                return
        except (OSError, ValueError, EOFError):
            pass
        time.sleep(0.2)
    raise RuntimeError("C++ 服务和离线 Agent 未通过就绪检查。")


MODEL_FIELDS = {
    "ZHONGNAN_MODEL_BASE_URL": "模型 API 基地址：",
    "ZHONGNAN_MODEL_NAME": "模型名称：",
    "ZHONGNAN_MODEL_API_KEY": "API 密钥（隐藏输入）：",
}


def model_configuration(env, enabled):
    supplied = {key: env.pop(key, "").strip() for key in MODEL_FIELDS}
    if not enabled:
        return {}
    for key, prompt in MODEL_FIELDS.items():
        if not supplied[key]:
            if not sys.stdin.isatty():
                raise RuntimeError("请在交互终端输入模型设置，或预先设置 ZHONGNAN_MODEL_* 环境变量。")
            if key.endswith("_API_KEY"):
                try:
                    with warnings.catch_warnings():
                        warnings.simplefilter("error", GetPassWarning)
                        supplied[key] = getpass(prompt).strip()
                except GetPassWarning:
                    raise RuntimeError("当前终端无法隐藏密钥输入，请换终端或使用环境变量。") from None
            else:
                supplied[key] = input(prompt).strip()
        if not supplied[key]:
            raise RuntimeError("模型地址、名称和密钥均为必填项。")
    return supplied


def player_profile(save_dir, index):
    if index == 0:
        return save_dir / "guest.token"
    if index == 1:
        return save_dir / "partner.token"
    return save_dir / f"player-{index + 1}.token"


def player_log(save_dir, index):
    if index == 0:
        return save_dir / "player.log"
    if index == 1:
        return save_dir / "partner.log"
    return save_dir / f"player-{index + 1}.log"


def connect_host_for(listen):
    if not listen or listen == "0.0.0.0":
        return "127.0.0.1"
    return listen


def play(godot, build, interpreter, cache, save_dir, env, verify, model, portable=False, players=1,
         host=None, world_port=17860, legacy_story=False):
    binary_name = "zhongnan_server.exe" if os.name == "nt" else "zhongnan_server"
    server = build / binary_name
    generated = build / "rpc-python"
    if not server.is_file() or not (generated / "agent_pb2.py").is_file():
        raise RuntimeError("构建目录缺少可执行文件或 RPC 模块。请先运行构建。")
    agent_env = env | model | {"PYTHONPATH": os.pathsep.join(filter(None, (str(generated), env.get("PYTHONPATH"))))}
    mode = "model" if model else "mock"
    if model:
        env = env.copy()
        env.setdefault("ZHONGNAN_AGENT_TIMEOUT_MS", "5000")
    with ExitStack() as stack:
        if verify:
            save_dir = Path(stack.enter_context(tempfile.TemporaryDirectory(dir=cache)))
        stack.enter_context(profile_lock(save_dir, "play.lock"))
        agent = stack.enter_context(running(
            [interpreter, "-B", ROOT / "agent/rpc_server.py", "--mode", mode, "--port", "0"], env=agent_env))
        agent_port = read_agent_port(agent)
        game_port = world_port if host else choose_port()
        listen = host or "127.0.0.1"
        connect_host = connect_host_for(listen)
        game_env = env | {"ZHONGNAN_LISTEN_IPV4": listen}
        game = stack.enter_context(running(
            [server, str(game_port), str(agent_port), save_dir / "world.sqlite3"], env=game_env))
        wait_for_game(game, game_port, connect_host)
        ready(game_port, connect_host)
        if host:
            print(f"共享世界地址 {listen}:{game_port}（本机连接 {connect_host}:{game_port}）", flush=True)
        if players == 0:
            print(f"共享世界独立服务端已就绪（模式：{mode}）。按 Ctrl+C 停止。", flush=True)
            while True:
                if agent.poll() is not None or game.poll() is not None:
                    raise RuntimeError("游戏服务意外退出。")
                time.sleep(0.2)
        base_command = [godot] if portable else [godot, "--path", str(ROOT / "client")]
        if not portable:
            base_command.append("res://main.tscn" if (verify or legacy_story) else "res://two_lives.tscn")
        if verify:
            command = list(base_command)
            verify_log = save_dir / "godot.log"
            if portable:
                command += ["--log-file", str(verify_log)]
            command += ["--headless", "--max-fps", "120", "--", f"--journey-smoke={game_port}",
                        "--profile=" + str(player_profile(save_dir, 0))]
            print(f"游戏与 Agent 已就绪（模式：{mode}）。", flush=True)
            result = subprocess.run(command, env=env, timeout=120, capture_output=True)
            output = verify_log.read_bytes() if portable and verify_log.exists() else result.stdout
            sys.stdout.buffer.write(output)
            if result.returncode or b"PASS:" not in output or b"SCRIPT ERROR:" in output + result.stderr:
                raise RuntimeError(result.stderr.decode("utf-8", errors="replace") or "Godot 未完成验收。")
            return
        print(f"游戏与 Agent 已就绪（模式：{mode}，本地窗口：{players}）。", flush=True)
        clients = []
        try:
            for index in range(players):
                command = list(base_command)
                if not portable:
                    command += ["--log-file", str(player_log(save_dir, index))]
                command += ["--", f"--port={game_port}", f"--host={connect_host}",
                            "--profile=" + str(player_profile(save_dir, index))]
                clients.append(subprocess.Popen(command, env=env))
            while any(client.poll() is None for client in clients):
                if agent.poll() is not None or game.poll() is not None:
                    raise RuntimeError("游戏服务意外退出。")
                time.sleep(0.2)
            for client in clients:
                if client.returncode:
                    raise RuntimeError(f"Godot 退出码为 {client.returncode}。")
        finally:
            for client in clients:
                if client.poll() is None:
                    client.terminate()
            for client in clients:
                if client.poll() is None:
                    try:
                        client.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        client.kill()


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description="构建并启动终南山（统一多人世界）")
    parser.add_argument("--portable", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--godot", help="已安装的 Godot 4.5.1 可执行文件")
    parser.add_argument("--prefix", type=Path, help="依赖安装前缀，例如 MSYS2 的 ucrt64")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/play")
    parser.add_argument("--runtime-python", help="复用已装好 requirements-portable.txt 的 Python")
    parser.add_argument("--save-dir", type=Path, default=ROOT / ".local/play/save")
    parser.add_argument("--skip-build", action="store_true", help="复用前次构建")
    parser.add_argument("--model", action="store_true", help="启用真实模型，由终端输入设置")
    parser.add_argument("--verify", action="store_true", help="临时存档跑端到端验收，退出后自动清理")
    parser.add_argument("--legacy-story", action="store_true", help="显式启动旧版单人五章界面（res://main.tscn）")
    parser.add_argument("--players", type=int, default=None,
                        help="本机打开的玩家窗口数（默认 1；搭配 --host-world 时可设为 0 启动独立服务端）")
    world = parser.add_mutually_exclusive_group()
    world.add_argument("--two-lives", action="store_true", help="兼容别名：等价于 --players 2")
    world.add_argument("--host-world", metavar="IPv4", help="在指定 IPv4 地址创建共享世界（支持 0.0.0.0 全网卡监听）")
    world.add_argument("--join-world", metavar="HOST", help="加入指定局域网/公网 IPv4 或域名的共享世界")
    parser.add_argument("--world-port", type=int, default=17860, help="创建或加入的世界端口")
    parser.add_argument("--profile-name", default="player", help="加入世界使用的本机档案名")
    options = parser.parse_args(argv)
    if options.players is None:
        options.players = 2 if options.two_lives else 1
    elif options.two_lives and options.players != 2:
        parser.error("--two-lives 等价于 --players 2，不能与不同的 --players 值同时使用")
    if options.players < 0:
        parser.error("--players 不能为负数")
    if options.players == 0 and not options.host_world:
        parser.error("--players 0（独立服务端模式）需要搭配 --host-world 使用")
    if options.host_world:
        try:
            ipaddress.IPv4Address(options.host_world)
        except ipaddress.AddressValueError:
            parser.error("--host-world 需要合法的 IPv4 地址（例如 127.0.0.1、192.168.x.x 或 0.0.0.0）")
    if options.join_world:
        valid_host = False
        try:
            ipaddress.IPv4Address(options.join_world)
            valid_host = True
        except ipaddress.AddressValueError:
            valid_host = bool(re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?", options.join_world))
        if not valid_host:
            parser.error("--join-world 需要合法的 IPv4 地址或域名")
    if options.host_world or options.join_world:
        if options.portable or options.verify or not 1 <= options.world_port <= 65535:
            parser.error("共享世界使用源码客户端，端口范围为 1 至 65535")
    if options.join_world and (options.model or not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", options.profile_name)):
        parser.error("加入时模型由房主配置，档案名使用英文字母、数字、短横线或下划线")
    if options.players != 1 and (options.portable or options.verify or options.legacy_story):
        parser.error("多窗口或独立服务端模式不支持与 --portable / --verify / --legacy-story 同时使用")
    if options.legacy_story and (options.host_world or options.join_world):
        parser.error("--legacy-story 不支持共享世界联机参数")
    if options.two_lives:
        options.save_dir = options.save_dir / "two-lives"
    elif options.host_world:
        options.save_dir = options.save_dir / "two-lives" / f"host-{options.world_port}"
    if options.model and options.verify:
        parser.error("--verify 使用离线模式，不能和 --model 同时使用")
    return options


def main():
    options = parse_args()
    cache = ROOT / ".local/play"
    temporary = cache / "temp"
    temporary.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    model = model_configuration(env, options.model)
    env.update(TEMP=str(temporary), TMP=str(temporary), TMPDIR=str(temporary))
    prefix = options.prefix.resolve() if options.prefix else None
    if prefix:
        env["PATH"] = str(prefix / "bin") + os.pathsep + env.get("PATH", "")
    if os.name == "nt":
        appdata = cache / "godot"
        appdata.mkdir(exist_ok=True)
        env.update(APPDATA=str(appdata), LOCALAPPDATA=str(appdata))
    if options.portable:
        game = executable("JianghuGame.exe", ROOT / "game/JianghuGame.exe")
        play(game, ROOT / "server", sys.executable, cache, options.save_dir.resolve(),
             env, options.verify, model, portable=True)
        return
    needs_godot = options.join_world is not None or options.players > 0 or options.verify
    godot = None
    if needs_godot:
        godot = executable("godot", options.godot,
                           [Path("/Applications/Godot.app/Contents/MacOS/Godot"),
                            *sorted((ROOT / ".local/godot-4.5.1").glob("*console.exe"))])
    build = options.build_dir.resolve()
    interpreter = None
    with profile_lock(cache, "build.lock"):
        if not options.join_world:
            interpreter = python_runtime(cache, options.runtime_python, env)
            if not options.skip_build:
                build_server(build, interpreter, prefix, env)
        if needs_godot:
            imported = subprocess.run([godot, "--headless", "--path", ROOT / "client", "--editor", "--import"],
                                      env=env, capture_output=True, timeout=120)
            if imported.returncode or b"SCRIPT ERROR:" in imported.stderr:
                raise RuntimeError(imported.stderr.decode("utf-8", errors="replace") or "Godot 素材导入失败。")
    if options.join_world:
        folder = options.save_dir.resolve() / "joined" / f"{options.join_world}-{options.world_port}" / options.profile_name
        with profile_lock(folder, "play.lock"):
            command = [godot, "--path", str(ROOT / "client"), "res://two_lives.tscn",
                       "--log-file", str(folder / "player.log"), "--",
                       f"--host={options.join_world}", f"--port={options.world_port}",
                       "--profile=" + str(folder / "guest.token")]
            subprocess.run(command, env=env, check=True)
        return
    play(godot, build, interpreter, cache, options.save_dir.resolve(), env, options.verify, model,
         players=options.players, host=options.host_world, world_port=options.world_port,
         legacy_story=options.legacy_story)


if __name__ == "__main__":
    try:
        main()
    except (EOFError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"启动失败：{error}", file=sys.stderr)
        raise SystemExit(1) from None
    except KeyboardInterrupt:
        raise SystemExit(130) from None
