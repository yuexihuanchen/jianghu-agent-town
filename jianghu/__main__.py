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


def play(godot, build, interpreter, cache, save_dir, env, verify, model, portable=False, two_lives=False,
         host=None, world_port=17860):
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
        game_env = env | {"ZHONGNAN_LISTEN_IPV4": listen}
        game = stack.enter_context(running(
            [server, str(game_port), str(agent_port), save_dir / "world.sqlite3"], env=game_env))
        wait_for_game(game, game_port, listen)
        ready(game_port, listen)
        if host:
            print(f"共享世界地址 {host}:{game_port}", flush=True)
        command = [godot] if portable else [godot, "--path", str(ROOT / "client")]
        if two_lives or host:
            command.append("res://two_lives.tscn")
        if two_lives:
            partner = command + ["--log-file", str(save_dir / "partner.log"), "--", f"--port={game_port}",
                                 "--profile=" + str(save_dir / "partner.token")]
            command += ["--log-file", str(save_dir / "player.log")]
            partner_client = stack.enter_context(running(partner, env=env, stdout=None))
        verify_log = save_dir / "godot.log"
        if portable and verify:
            command += ["--log-file", str(verify_log)]
        if verify:
            command += ["--headless", "--max-fps", "120", "--", f"--journey-smoke={game_port}"]
        else:
            command += ["--", f"--port={game_port}", f"--host={listen}"]
        command.append("--profile=" + str(save_dir / "guest.token"))
        print(f"游戏与 Agent 已就绪（模式：{mode}）。", flush=True)
        if verify:
            result = subprocess.run(command, env=env, timeout=120, capture_output=True)
            output = verify_log.read_bytes() if portable and verify_log.exists() else result.stdout
            sys.stdout.buffer.write(output)
            if result.returncode or b"PASS:" not in output or b"SCRIPT ERROR:" in output + result.stderr:
                raise RuntimeError(result.stderr.decode("utf-8", errors="replace") or "Godot 未完成验收。")
        else:
            with subprocess.Popen(command, env=env) as client:
                try:
                    while client.poll() is None or (two_lives and partner_client.poll() is None):
                        if agent.poll() is not None or game.poll() is not None:
                            raise RuntimeError("游戏服务意外退出。")
                        time.sleep(0.2)
                    if client.returncode:
                        raise RuntimeError(f"Godot 退出码为 {client.returncode}。")
                finally:
                    if client.poll() is None:
                        client.terminate()
                        try:
                            client.wait(timeout=3)
                        except subprocess.TimeoutExpired:
                            client.kill()


def main():
    parser = argparse.ArgumentParser(description="构建并启动终南山试玩版")
    parser.add_argument("--portable", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--godot", help="已安装的 Godot 4.5.1 可执行文件")
    parser.add_argument("--prefix", type=Path, help="依赖安装前缀，例如 MSYS2 的 ucrt64")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/play")
    parser.add_argument("--runtime-python", help="复用已装好 requirements-portable.txt 的 Python")
    parser.add_argument("--save-dir", type=Path, default=ROOT / ".local/play/save")
    parser.add_argument("--skip-build", action="store_true", help="复用前次构建")
    parser.add_argument("--model", action="store_true", help="启用真实模型，由终端输入设置")
    parser.add_argument("--verify", action="store_true", help="临时存档跑端到端验收，退出后自动清理")
    world = parser.add_mutually_exclusive_group()
    world.add_argument("--two-lives", action="store_true", help="开启两世人生共享世界并打开两个玩家窗口")
    world.add_argument("--host-world", metavar="IPv4", help="在指定局域网 IPv4 地址创建共享世界")
    world.add_argument("--join-world", metavar="IPv4", help="加入指定局域网 IPv4 地址的共享世界")
    parser.add_argument("--world-port", type=int, default=17860, help="创建或加入的世界端口")
    parser.add_argument("--profile-name", default="player", help="加入世界使用的本机档案名")
    options = parser.parse_args()
    address = options.host_world or options.join_world
    if address:
        try:
            ip = ipaddress.IPv4Address(address)
        except ipaddress.AddressValueError:
            parser.error("请输入 IPv4 地址")
        local_networks = ("127.0.0.0/8","10.0.0.0/8","172.16.0.0/12","192.168.0.0/16")
        if not any(ip in ipaddress.IPv4Network(network) for network in local_networks):
            parser.error("共享世界支持本机和局域网 IPv4 地址")
        if options.portable or options.verify or not 1 <= options.world_port <= 65535:
            parser.error("共享世界使用源码客户端，端口范围为 1 至 65535")
    if options.join_world and (options.model or not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", options.profile_name)):
        parser.error("加入时模型由房主配置，档案名使用英文字母、数字、短横线或下划线")
    if options.two_lives and (options.portable or options.verify):
        parser.error("--two-lives 使用源码客户端独立启动")
    if options.two_lives:
        options.save_dir = options.save_dir / "two-lives"
    elif options.host_world:
        options.save_dir = options.save_dir / "two-lives" / f"host-{options.world_port}"
    if options.model and options.verify:
        parser.error("--verify 使用离线模式，不能和 --model 同时使用")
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
        imported = subprocess.run([godot, "--headless", "--path", ROOT / "client", "--editor", "--import"],
                                  env=env, capture_output=True, timeout=120)
        if imported.returncode or b"SCRIPT ERROR:" in imported.stderr:
            raise RuntimeError(imported.stderr.decode("utf-8", errors="replace") or "Godot 素材导入失败。")
    if options.join_world:
        folder = options.save_dir.resolve() / "joined" / f"{address}-{options.world_port}" / options.profile_name
        with profile_lock(folder, "play.lock"):
            command = [godot, "--path", str(ROOT / "client"), "res://two_lives.tscn", "--",
                       f"--host={address}", f"--port={options.world_port}", "--profile=" + str(folder / "guest.token")]
            subprocess.run(command, env=env, check=True)
        return
    play(godot, build, interpreter, cache, options.save_dir.resolve(), env, options.verify, model,
         two_lives=options.two_lives, host=options.host_world, world_port=options.world_port)


if __name__ == "__main__":
    try:
        main()
    except (EOFError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"启动失败：{error}", file=sys.stderr)
        raise SystemExit(1) from None
    except KeyboardInterrupt:
        raise SystemExit(130) from None
