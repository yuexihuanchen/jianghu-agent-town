"""Local closed-loop market transaction benchmark; creates an isolated world per run."""
import argparse
import ctypes
from concurrent.futures import ThreadPoolExecutor
from collections import Counter
from contextlib import ExitStack, closing
import json
import math
import os
from pathlib import Path
import platform
import runpy
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from smoke import choose_port, read_agent_port, running, wait_for_game
Player = runpy.run_path(str(ROOT / "scripts/two-lives-e2e.py"))["Player"]


def resources(process):
    if os.name != "nt":
        fields = Path(f"/proc/{process.pid}/stat").read_text().rsplit(")", 1)[1].split()
        return (int(fields[11])+int(fields[12]))/os.sysconf("SC_CLK_TCK"), int(fields[21])*os.sysconf("SC_PAGE_SIZE")
    handle = ctypes.c_void_p(int(process._handle))
    stamps = [ctypes.c_uint64() for _ in range(4)]
    if not ctypes.windll.kernel32.GetProcessTimes(handle, *(ctypes.byref(s) for s in stamps)):
        raise ctypes.WinError()
    class Counters(ctypes.Structure):
        _fields_ = [("size",ctypes.c_uint32),("faults",ctypes.c_uint32)] + [
            (name,ctypes.c_size_t) for name in ("peak","working","pp","p","np","n","page","peakpage")]
    mem = Counters()
    mem.size = ctypes.sizeof(mem)
    if not ctypes.windll.kernel32.K32GetProcessMemoryInfo(handle,ctypes.byref(mem),mem.size):
        raise ctypes.WinError()
    return (stamps[2].value+stamps[3].value)/1e7, mem.working


def case(binary, players, slow, seconds, mixed=False):
    with ExitStack() as stack:
        tmp = stack.enter_context(tempfile.TemporaryDirectory(dir=ROOT / "build"))
        db = Path(tmp)/"world.sqlite3"
        existing_py = os.environ.get("PYTHONPATH", "")
        py_paths = [str(binary.parent/"rpc-python"), str(ROOT/"build/rpc-python")]
        if existing_py:
            py_paths.append(existing_py)
        env = os.environ | {"PYTHONPATH": os.pathsep.join(py_paths), "PYTHONDONTWRITEBYTECODE":"1"}
        agent = stack.enter_context(running([sys.executable,"-B",ROOT/"agent/rpc_server.py","--port","0","--delay-ms","350"],env=env))
        port = choose_port()
        server = stack.enter_context(running([binary,str(port),str(read_agent_port(agent)),db,"42"]))
        wait_for_game(server,port)
        peers = [Player(port) for _ in range(players+(int(slow) if not mixed else 0))]
        for p in peers:
            stack.callback(p.close)
            if mixed:
                assert p.act("look")["ok"]
            else:
                assert p.act("trail")["ok"] and p.act("market")["ok"]
        if not mixed:
            with closing(sqlite3.connect(db)) as conn:
                conn.execute("UPDATE life_actor SET herbs=10000")
                conn.commit()
        barrier = threading.Barrier(len(peers)+1)
        def worker(index):
            peer = peers[index]
            samples = []
            barrier.wait()
            deadline = time.monotonic()+seconds
            while time.monotonic()<deadline:
                start = time.perf_counter()
                chat = index==players
                reply = peer.send("life_chat",life=1,message="还记得我吗？") if chat else peer.act("sell")
                samples.append((1000*(time.perf_counter()-start),reply.get("world_step_us",0),
                                bool(reply["ok"] and (not chat or not reply["degraded"]))))
            return samples

        def mixed_worker(index):
            peer = peers[index]
            samples = []
            role = index % 8
            period = 2.0 if role == 0 else 0.25
            stance = ""
            step = 0
            barrier.wait()
            start = time.monotonic() + (index / players) * period
            planned = start
            while planned < start + seconds:
                time.sleep(max(0, planned-time.monotonic()))
                if role == 0:
                    op = "dialogue"
                    reply = peer.send("life_chat", life=1, message="今日如何练剑？")
                elif step % 4 == 3:
                    op = "snapshot"
                    reply = peer.act("look")
                elif role in (1,2):
                    op = "sparring"
                    reply = peer.act({"high":"duck","low":"parry"}.get(stance,"spar"))
                    if reply["ok"]:
                        stance = reply["stance"]
                else:
                    op = "movement"
                    reply = peer.act("right" if step % 2 == 0 else "left")
                outcome = reply.get("error","degraded" if reply.get("degraded") else "ok")
                samples.append((op,1000*(time.monotonic()-planned),reply.get("world_step_us"),
                                outcome,len(reply.get("peers",[]))))
                planned += period
                step += 1
            return samples

        with ThreadPoolExecutor(len(peers)) as pool:
            jobs = [pool.submit(mixed_worker if mixed else worker,i) for i in range(len(peers))]
            cpu0, rss0 = resources(server)
            start = time.monotonic()
            barrier.wait()
            rows = [r for job in jobs[:players] for r in job.result()]
            elapsed = time.monotonic()-start
            cpu1,rss1 = resources(server)
            chat_results = jobs[-1].result() if slow and not mixed else []
        def pct(values, q):
            return round(sorted(values)[math.ceil(len(values)*q)-1],3)
        if mixed:
            operations = {}
            for op in sorted({r[0] for r in rows}):
                observations = [r for r in rows if r[0]==op]
                latency = [r[1] for r in observations]
                outcomes = Counter(r[3] for r in observations)
                operations[op] = dict(attempts=len(observations),successes=outcomes.pop("ok",0),
                                      p95_ms=pct(latency,.95),p99_ms=pct(latency,.99),failures=dict(outcomes))
            return dict(players=players,seconds=round(elapsed,2),qps=round(len(rows)/elapsed,1),
                        operations=operations,largest_peer_snapshot=max(r[4] for r in rows),
                        world_command_p99_us=pct([r[2] for r in rows if r[2] is not None],.99),
                        cpu_one_core_pct=round(100*(cpu1-cpu0)/elapsed,1),rss_end_mib=round(rss1/1048576,1))
        delays = [r[0] for r in rows]
        return dict(players=players,slow_agent=slow,seconds=round(elapsed,2),transactions=len(rows),
                    successes=sum(r[2] for r in rows),qps=round(len(rows)/elapsed,1),
                    trade_p95_ms=pct(delays,.95),trade_p99_ms=pct(delays,.99),
                    world_command_p99_us=pct([r[1] for r in rows],.99),
                    cpu_one_core_pct=round(100*(cpu1-cpu0)/elapsed,1),
                    rss_end_mib=round(rss1/1048576,1),chat_ok=sum(r[2] for r in chat_results),
                    chat_total=len(chat_results))


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("server",type=Path)
    parser.add_argument("--seconds",type=int,default=8)
    parser.add_argument("--mixed", action="store_true", help="measure movement, sparring, snapshots and slow dialogue")
    parser.add_argument("--players", nargs="+", type=int, help="concurrent player counts")
    args=parser.parse_args()
    if args.seconds < 1 or any(not 4 <= count <= 128 for count in args.players or []):
        parser.error("seconds must be positive and player counts must be in 4..128")
    result=dict(commit=subprocess.check_output(["git","rev-parse","HEAD"],text=True,cwd=ROOT).strip(),
                platform=platform.platform(),cpu=platform.processor(),world_seed=42,cases=[])
    if args.mixed:
        result["workload"] = "paced mixed operations; one in eight players requests 350 ms Mock dialogue"
    for count in args.players or ((4,16,32,64,96) if args.mixed else (4,16)):
        for slow in ((True,) if args.mixed else (False,True)):
            result["cases"].append(case(args.server.resolve(),count,slow,args.seconds,args.mixed))
    print(json.dumps(result,ensure_ascii=False,indent=2))
