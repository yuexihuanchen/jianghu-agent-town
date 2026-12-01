"""Local closed-loop market transaction benchmark; creates an isolated world per run."""
import argparse
import ctypes
from concurrent.futures import ThreadPoolExecutor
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


def case(binary, players, slow, seconds):
    with ExitStack() as stack:
        tmp = stack.enter_context(tempfile.TemporaryDirectory(dir=ROOT / "build"))
        db = Path(tmp)/"world.sqlite3"
        env = os.environ | {"PYTHONPATH":str(binary.parent/"rpc-python"),"PYTHONDONTWRITEBYTECODE":"1"}
        agent = stack.enter_context(running([sys.executable,"-B",ROOT/"agent/rpc_server.py","--port","0","--delay-ms","350"],env=env))
        port = choose_port()
        server = stack.enter_context(running([binary,str(port),str(read_agent_port(agent)),db,"42"]))
        wait_for_game(server,port)
        peers = [Player(port) for _ in range(players+int(slow))]
        for p in peers:
            stack.callback(p.close)
            assert p.act("trail")["ok"] and p.act("market")["ok"]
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
        with ThreadPoolExecutor(len(peers)) as pool:
            jobs = [pool.submit(worker,i) for i in range(len(peers))]
            cpu0, rss0 = resources(server)
            start = time.monotonic()
            barrier.wait()
            rows = [r for job in jobs[:players] for r in job.result()]
            elapsed = time.monotonic()-start
            cpu1,rss1 = resources(server)
            chat_results = jobs[-1].result() if slow else []
        def pct(values, q):
            return round(sorted(values)[math.ceil(len(values)*q)-1],3)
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
    args=parser.parse_args()
    result=dict(commit=subprocess.check_output(["git","rev-parse","HEAD"],text=True,cwd=ROOT).strip(),
                platform=platform.platform(),cpu=platform.processor(),world_seed=42,cases=[])
    for count in (4,16):
        for slow in (False,True):
            result["cases"].append(case(args.server.resolve(),count,slow,args.seconds))
    print(json.dumps(result,ensure_ascii=False,indent=2))
