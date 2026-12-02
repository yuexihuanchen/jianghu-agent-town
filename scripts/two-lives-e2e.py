"""Run the shared-world acceptance against a temporary database and two Godot clients."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, closing
import os
from pathlib import Path
import socket
import sqlite3
import subprocess
import tempfile
import time
from uuid import uuid4
import sys

from smoke import ROOT, choose_port, read_frame, write_frame, running, wait_for_game


class Player:
    def __init__(self, port, token=None):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=6)
        reply = self.send("guest", **({"token": token} if token else {}))
        self.token = reply["token"]
        self.life = 1

    def send(self, op, key=None, **fields):
        write_frame(self.socket, {"op": op, "id": key or uuid4().hex, **fields})
        return read_frame(self.socket)

    def act(self, verb, key=None):
        return self.send("life", key, verb=verb, life=self.life)

    def close(self):
        self.socket.close()


def run(binary, godot):
    cache = ROOT / "build/life"
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        folder = Path(tmp)
        db = folder / "world.sqlite3"
        port, agent_port = choose_port(), choose_port()
        with ExitStack() as stack:
            service = stack.enter_context(running([binary, str(port), str(agent_port), db, "42"]))
            wait_for_game(service, port)
            players = [Player(port), Player(port)]
            for player in players:
                stack.callback(player.close)
                assert player.act("trail")["ok"]
            with ThreadPoolExecutor(2) as pool:
                results = list(pool.map(lambda p: p.act("pick","harvest"), players))
            assert sum(r["ok"] for r in results) == 1
            winner = players[0] if results[0]["ok"] else players[1]
            friend = next(p for p in players if p is not winner)
            assert winner.act("pick","harvest")["herbs"] == 1
            assert friend.act("look")["ripe"] is False
            assert friend.act("left")["tile"] == 1
            assert friend.act("pick")["error"] == "move_closer"
            assert winner.act("market")["ok"] and winner.act("sell")["coins"] == 3
            assert "售药" in winner.send("life_chat",message="记得吗？",life=1,npc="merchant")["message"]
            assert winner.send("life_chat",message="你好",life=1,npc="guo")["error"] == "life_action_unavailable"
            for scene, events in (
                ("huashan", ["watch_duel", "show_form"]),
                ("jueqing_valley", ["help_traveler", "ask_herbs", "valley_gate"]),
                ("xiangyang", ["take_medicine", "inspect_medicine", "deliver_medicine"]),
                ("peach_island", ["read_landmark", "read_stele", "explain_path"]),
            ):
                assert winner.act(scene)["scene"] == scene
                assert winner.act("trail")["error"] == "use_mountain_trail"
                assert winner.act("journey:" + events[1])["error"] == "journey_prerequisite"
                for event in events:
                    assert winner.act("journey:" + event)["ok"]
                coins = winner.act("look")["coins"]
                assert winner.act("journey:" + events[1])["coins"] == coins
                assert winner.act("market")["scene"] == "market"
            for event in ("take_errand","find_manifest","report_errand"):
                assert winner.act("journey:" + event)["ok"]
            assert winner.act("trail")["ok"] and winner.act("courtyard")["ok"]
            assert winner.act("tomb_room")["error"] == "use_mountain_trail"
            assert winner.act("left")["ok"] and winner.act("left")["ok"]
            assert "赵志敬" in winner.act("recite")["message"]
            assert winner.act("trail")["ok"]
            assert winner.act("tomb")["scene"] == "tomb"
            assert winner.act("tomb_room")["scene"] == "tomb_room"
            assert winner.act("rest")["hp"] == 2
            assert winner.act("tomb")["ok"]
            assert winner.act("trail")["ok"] and winner.act("courtyard")["ok"]
            assert winner.act("learn")["sword"]
            assert winner.act("trail")["ok"] and winner.act("risk")["hp"] == 1
            reborn = winner.act("risk")
            assert reborn["life"] == 2 and reborn["family"] == 2 and reborn["scene"] == "home_room_2"
            assert not winner.act("learn")["ok"]
            winner.life = 2
            assert not winner.act("home_yard_1")["ok"]
            assert not winner.act("courtyard")["ok"]
            assert winner.act("home_yard_2")["ok"] and winner.act("village_lane")["ok"]
            assert winner.act("market")["ok"] and winner.act("trail")["ok"] and winner.act("courtyard")["ok"]
            assert winner.act("watch")["memory"]
            assert not winner.act("watch")["memory"]
            token = winner.token
            reply = winner.send("life_chat", message="你还记得我吗？", life=2)
            assert reply["ok"] and reply["degraded"]
            env = os.environ | {"PYTHONPATH":str(binary.parent / "rpc-python"),"PYTHONDONTWRITEBYTECODE":"1"}
            mock = stack.enter_context(running([sys.executable,"-B",ROOT/"agent/rpc_server.py",
                                               "--port",str(agent_port),"--delay-ms","350"],env=env))
            assert int(mock.stdout.readline()) == agent_port
            time.sleep(1.2)
            observed = winner.send("life_chat",message="记得我吗？",life=2)
            assert observed["ok"] and not observed["degraded"] and "孩童" in observed["message"], observed
            write_frame(winner.socket,{"id":"delayed","op":"life_chat","message":"还记得吗？","life":2})
            time.sleep(0.1)
            write_frame(winner.socket,{"id":"move","op":"life","verb":"trail","life":2})
            answers = [read_frame(winner.socket),read_frame(winner.socket)]
            assert next(r for r in answers if r["id"]=="delayed").get("error")=="stale_life", answers
            assert friend.act("right")["ok"]
            friend_token = friend.token
            friend.close()
            time.sleep(0.15)
            winner.act("look")
            with closing(sqlite3.connect(db)) as conn:
                age_before = conn.execute("SELECT age_ms FROM life_actor WHERE player=(SELECT id FROM quest_players WHERE session_token=?)",(friend_token,)).fetchone()
            time.sleep(1.1)
            winner.act("look")
            returned = Player(port, friend_token)
            stack.callback(returned.close)
            assert returned.act("look")["life"] == 1
            with closing(sqlite3.connect(db)) as conn:
                assert age_before == conn.execute("SELECT age_ms FROM life_actor WHERE player=(SELECT id FROM quest_players WHERE session_token=?)",(friend_token,)).fetchone()
            with ExitStack() as crowd:
                people = [Player(port) for _ in range(15)]
                for resident in people:
                    crowd.callback(resident.close)
                    assert resident.act("trail")["ok"]
                observer = people[-1]
                assert len(observer.act("look")["peers"]) == 12
                for _ in range(4):
                    assert observer.act("right")["ok"]
                assert observer.act("look")["peers"] == []
            if godot:
                with closing(sqlite3.connect(db)) as conn:
                    conn.execute("UPDATE life_world SET ripe=0")
                    conn.commit()
                clients = []
                env = os.environ | {"APPDATA":tmp,"LOCALAPPDATA":tmp,"TEMP":tmp,"TMP":tmp}
                for number in range(2):
                    log = folder / f"client-{number}.log"
                    command = [godot,"--headless","--max-fps","60","--verbose","--path",ROOT / "client","--log-file",log,
                               "res://two_lives.tscn","--",f"--port={port}",
                               "--profile=" + str(folder / f"guest-{number}"),"--verify-peer"]
                    stream = stack.enter_context((folder / f"console-{number}.txt").open("w",encoding="utf-8"))
                    if number == 0:
                        command.append("--first")
                    process = subprocess.Popen(command, env=env, stdout=stream, stderr=stream)
                    stack.callback(process.wait)
                    stack.callback(process.terminate)
                    clients.append((process,log))
                harvests = []
                for number, (process, log) in enumerate(clients):
                    try:
                        assert process.wait(timeout=90) == 0
                    except subprocess.TimeoutExpired:
                        process.kill()
                        raise RuntimeError(log.read_text(encoding="utf-8") if log.exists() else "No client log") from None
                    output = log.read_text(encoding="utf-8")
                    assert "PASS: peer" in output and "SCRIPT ERROR" not in output, output
                    if number == 0:
                        assert "PASS: four journey routes and resident actors" in output, output
                        assert "PASS: readable dialogue overlay and market-to-home keyboard route" in output, output
                    harvests.append(next(line.split("herbs=")[1] for line in output.splitlines() if line.startswith("PASS: peer")))
                assert sorted(harvests) == ["0", "1"], harvests
            assert winner.act("market")["ok"] and winner.act("village_lane")["ok"]
            assert winner.act("home_yard_2")["ok"] and winner.act("home_room_2")["ok"]
            assert returned.act("market")["ok"] and returned.act("village_lane")["ok"]
            assert returned.act("home_yard_1")["ok"] and returned.act("home_room_1")["ok"]
            assert not returned.act("look")["peers"]
            assert returned.act("home_yard_1")["ok"] and returned.act("village_lane")["ok"]
            assert returned.act("home_yard_2")["ok"] and returned.act("home_room_2")["ok"]
            assert len(returned.act("look")["peers"]) == 1
        with running([binary,str(port),str(agent_port),db]) as service:
            wait_for_game(service,port)
            returned = Player(port,token)
            try:
                snapshot = returned.act("look")
                assert snapshot["life"] == 2 and snapshot["age"] == 7 and snapshot["scene"] == "home_room_2"
                returned.life = 2
                assert returned.act("home_yard_2")["ok"] and returned.act("village_lane")["ok"]
                assert returned.act("market")["ok"] and returned.act("trail")["ok"]
                assert returned.act("courtyard")["ok"]
                assert not returned.act("watch")["memory"]
            finally:
                returned.close()
    print("PASS: concurrent harvest, replay, trade, two lives, fragment, offline age, RPC fallback and restart")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("server", type=Path)
    parser.add_argument("--godot", type=Path)
    args = parser.parse_args()
    run(args.server.resolve(), args.godot.resolve() if args.godot else None)
