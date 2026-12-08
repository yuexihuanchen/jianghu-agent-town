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

from smoke import ROOT, choose_port, read_agent_port, read_frame, write_frame, running, wait_for_game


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
            original = winner.send("life_chat","practice-talk",message="我什么时候能练剑？",life=2)
            assert original["ok"] and "口诀" in original["message"], original
            assert winner.send("life_chat","practice-talk",message="我什么时候能练剑？",life=2) == original
            assert winner.send("life_chat","practice-talk",message="改口",life=2)["error"]=="id_conflict"
            assert "什么时候能练剑" in winner.send("life_chat",message="刚才问的什么？",life=2)["message"]
            assert "什么时候能练剑" not in winner.send("life_chat",message="刚才问的什么？",life=2,npc="senior")["message"]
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
                        exit_code = process.wait(timeout=90)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        raise RuntimeError(log.read_text(encoding="utf-8") if log.exists() else "No client log") from None
                    output = log.read_text(encoding="utf-8")
                    assert exit_code == 0, output
                    assert "PASS: peer" in output and "SCRIPT ERROR" not in output, output
                    if number == 0:
                        assert "PASS: E opens disciple dialogue without closing it or exiting the game" in output, output
                        assert "PASS: four journey routes and resident actors" in output, output
                        assert "PASS: cliff, water cave, sword tomb and Xiangyang actions through the client" in output, output
                        assert "PASS: NPC reaction, typed question and remembered follow-up" in output, output
                        assert "PASS: conversation action starts the porter errand" in output, output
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
        with ExitStack() as restart:
            restarted_mock = restart.enter_context(running([sys.executable,"-B",ROOT/"agent/rpc_server.py",
                "--port","0"],env=os.environ | {"PYTHONPATH":str(binary.parent / "rpc-python")}))
            service = restart.enter_context(running([binary,str(port),str(read_agent_port(restarted_mock)),db]))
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
                assert "什么时候能练剑" in returned.send("life_chat",message="还记得上次问了什么？",life=2)["message"]
            finally:
                returned.close()
    print("PASS: concurrent harvest, replay, trade, two lives, fragment, offline age, RPC fallback and restart")


def check_daily_world(binary, expire):
    (ROOT / "build/life").mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / "build/life") as tmp, ExitStack() as stack:
        db = Path(tmp) / "world.sqlite3"
        port = choose_port()
        env = os.environ | {"PYTHONPATH":str(binary.parent / "rpc-python"),"ZHONGNAN_AGENT_TIMEOUT_MS":"1000"}
        mock = stack.enter_context(running([sys.executable,"-B",ROOT/"agent/rpc_server.py",
                                           "--port","0","--delay-ms","350"],env=env))
        agent_port = read_agent_port(mock)
        service = stack.enter_context(running([binary,str(port),str(agent_port),db,"42"],env=env))
        wait_for_game(service,port)
        player, peer = Player(port), Player(port)
        stack.callback(player.close)
        stack.callback(peer.close)
        assert player.send("life_chat",life=1,npc="instructor",message="你好。")["error"] == "move_closer"
        greeting = player.send("life_chat",life=1,npc="senior",message="你好。")
        assert greeting["ok"] and "起手" in greeting["message"], greeting
        shared = player.send("life_chat",life=1,npc="senior",message="我在山下见过一个蓝布包。")
        assert shared["ok"] and not shared["degraded"], shared
        private = peer.send("life_chat",life=1,npc="senior",message="还记得刚才说什么？")
        assert private["ok"] and "蓝布包" not in private["message"], private
        assert player.act("right")["ok"] and player.act("right")["ok"]
        untrained = player.send("life_chat",life=1,npc="disciple",message="你好。")
        assert untrained["ok"] and "练武场" in untrained["message"] and "已学会" not in untrained["message"], untrained
        assert player.act("left")["ok"] and player.act("left")["ok"]

        def advance(milliseconds):
            with closing(sqlite3.connect(db, timeout=3)) as connection:
                connection.execute("UPDATE life_world SET elapsed=elapsed+?",(milliseconds,))
                connection.commit()

        assert player.act("trail")["ok"] and player.act("pick")["ok"]
        with closing(sqlite3.connect(db, timeout=3)) as connection:
            connection.execute("INSERT INTO life_journey SELECT id,'herbs_sold',1 FROM quest_players WHERE session_token=?",
                               (player.token,))
            connection.commit()
        assert player.act("market")["ok"] and player.act("sell")["coins"] == 3
        assert player.act("buyer")["error"] == "appointment_pending"
        assert player.act("buy_herb")["herbs"] == 1
        assert player.act("trail")["ok"] and player.act("courtyard")["ok"]
        assert player.act("give")["ok"]
        assert player.act("mentor")["error"] == "appointment_pending"
        assert player.act("look")["journal"]["event"] == "buyer"
        advance(61000)
        assert player.act("mentor")["sword"]
        assert player.act("right")["ok"] and player.act("right")["ok"]
        trained = player.send("life_chat",life=1,npc="disciple",message="你好。")
        assert trained["ok"] and "已学会一式重阳剑法" in trained["message"], trained
        assert player.act("spar")["ok"]
        assert player.act("counter")["won"]
        assert player.act("spar")["ok"]
        advance(13000)
        assert "晚" in player.act("counter")["message"]
        assert player.act("trail")["ok"] and player.act("pick")["ok"] and player.act("market")["ok"]
        assert player.act("buyer")["coins"] == 5
        assert player.act("buy_herb")["herbs"] == 1
        assert peer.act("trail")["ok"]
        advance(31000)
        assert peer.act("pick")["ok"]
        assert peer.act("market")["ok"]
        assert peer.act("report_sun")["error"] == "witness_required"
        assert peer.act("trail")["ok"] and peer.act("tomb")["ok"]
        assert player.act("trail")["ok"] and player.act("tomb")["ok"]
        for resident in (player,peer):
            assert resident.act("right")["ok"] and resident.act("right")["ok"]
        assert player.act("find_sun")["rescue"] == "wounded"
        if expire:
            advance(120000)
            assert peer.act("look")["rescue"] == "lost"
            assert player.act("rescue_sun")["error"] == "rescue_closed"
            assert player.act("look")["herbs"] == 1
            return
        finder = Player(port)
        stack.callback(finder.close)
        assert finder.act("trail")["ok"] and finder.act("tomb")["ok"]
        assert finder.act("right")["ok"] and finder.act("right")["ok"]
        assert finder.act("find_sun")["rescue"] == "wounded"
        assert finder.act("trail")["ok"] and finder.act("market")["ok"]
        near, far = Player(port), Player(port)
        for resident in (near,far):
            stack.callback(resident.close)
            assert resident.act("trail")["ok"] and resident.act("tomb")["ok"]
        assert far.act("left")["ok"]
        speaker = Player(port)
        stack.callback(speaker.close)
        with ThreadPoolExecutor(3) as pool:
            dialogue = pool.submit(speaker.send,"life_chat",message="今日怎么练剑？",life=1)
            results = list(pool.map(lambda resident: resident.act("rescue_sun"),(player,peer)))
            assert not dialogue.result()["degraded"]
        assert sum(result["ok"] for result in results) == 1
        rescuer = player if results[0]["ok"] else peer
        witness = peer if rescuer is player else player
        assert witness.act("look")["herbs"] == 1
        assert witness.act("look")["rescue"] == "saved"
        assert finder.act("look")["sun_knowledge"] == "injury"
        assert finder.act("report_sun")["error"] == "witness_required"
        assert near.act("look")["sun_knowledge"] == "outcome"
        assert far.act("look")["sun_knowledge"] == "none"
        sun = rescuer.send("life_chat",message="婆婆的伤好些了吗？",life=1,npc="sun")
        assert sun["ok"] and "劳你惦记" in sun["message"], sun
        assert witness.act("trail")["ok"] and witness.act("market")["ok"]
        assert witness.act("report_sun")["ok"] and "获救" in witness.act("look")["sun_report"]
        assert rescuer.act("trail")["ok"] and rescuer.act("market")["ok"]
        assert "已听说" in rescuer.act("report_sun")["message"]
        combined = player.send("life_chat",message="我卖过药吗？",life=1,npc="merchant")
        assert "售药" in combined["message"] and "获救" in combined["message"]
        assert rescuer.act("trail")["ok"] and rescuer.act("risk")["ok"]
        born = rescuer.act("risk")
        rescuer.life = born["life"]
        assert rescuer.act(born["scene"].replace("room","yard"))["ok"]
        for scene in ("village_lane","market","trail","tomb"):
            assert rescuer.act(scene)["ok"]
        assert rescuer.act("right")["ok"] and rescuer.act("right")["ok"]
        assert "初见" in rescuer.act("greet_sun")["message"]
        later = rescuer.send("life_chat",message="还记得上次问了什么？",life=rescuer.life,npc="sun")
        assert "初见" in later["message"] and "伤好些" not in later["message"], later
        token = rescuer.token
        for resident in (player,peer,speaker):
            resident.close()
        service.terminate()
        service.wait(timeout=5)
        next_port = choose_port()
        restarted = stack.enter_context(running([binary,str(next_port),str(agent_port),db,"42"],env=env))
        wait_for_game(restarted,next_port)
        returned = Player(next_port,token)
        stack.callback(returned.close)
        snapshot = returned.act("look")
        assert snapshot["life"] == born["life"] and snapshot["rescue"] == "saved"


def check_expansion(binary):
    with tempfile.TemporaryDirectory(dir=ROOT / "build/life") as tmp, ExitStack() as stack:
        db = Path(tmp) / "world.sqlite3"
        port = choose_port()
        env = os.environ | {"PYTHONPATH": str(binary.parent / "rpc-python")}
        mock = stack.enter_context(running([sys.executable, "-B", ROOT / "agent/rpc_server.py", "--port", "0"], env=env))
        game = stack.enter_context(running([binary, str(port), str(read_agent_port(mock)), db, "42"], env=env))
        wait_for_game(game, port)
        first, second = Player(port), Player(port)
        for player in (first, second):
            stack.callback(player.close)
            assert player.act("look")["ok"]
            assert player.send("life_guide")["chapter"] == 1
        assert first.act("learn")["ok"]
        assert first.send("life_guide")["chapter"] == 2

        def walk(player, target):
            tile = player.act("look")["tile"]
            for _ in range(abs(target - tile)):
                assert player.act("right" if tile < target else "left")["ok"]

        def route(player, steps):
            for destination, tile in steps:
                if tile is not None:
                    walk(player, tile)
                answer = player.act(destination)
                assert answer.get("scene") == destination, answer

        route(first, [("trail", None), ("market", None), ("jueqing_valley", None)])
        assert not first.act("sword_tomb")["ok"]
        assert first.act("heartbreak_cliff")["error"] == "move_closer"
        route(first, [("heartbreak_cliff", 6), ("cliff_pool", 5), ("hidden_vale", 4)])
        with closing(sqlite3.connect(db)) as conn:
            conn.execute("UPDATE life_world SET elapsed=245000")
            conn.commit()
        assert "keeper" in {npc["id"] for npc in first.act("look")["residents"]}
        walk(first, 4)
        assert first.act("study_jade")["ok"]
        assert first.send("life_guide")["chapter"] == 3
        route(first, [("cliff_pool", 0), ("heartbreak_cliff", 0), ("jueqing_valley", 0), ("market", None)])
        route(second, [("trail", None), ("market", None)])
        for player in (first, second):
            route(player, [("xiangyang", None), ("eagle_forest", 6), ("sword_tomb", 6)])
            walk(player, 4)
        with ThreadPoolExecutor(2) as pool:
            answers = list(pool.map(lambda player: player.act("weapon:take:heavy"), (first, second)))
        assert sum(answer["ok"] for answer in answers) == 1, answers
        winner = first if answers[0]["ok"] else second
        loser = second if winner is first else first
        assert winner.act("weapon:use:heavy")["ok"]
        assert loser.act("look")["peers"][0]["weapon"] == "heavy"
        assert winner.act("weapon:drop:heavy")["ok"]
        assert not loser.act("look")["peers"][0].get("weapon")
        assert loser.act("weapon:take:heavy")["ok"]
        route(loser, [("eagle_forest", 0), ("eagle_stream", 4)])
        walk(loser, 3)
        assert loser.act("study_heavy")["ok"]
        route(winner, [("eagle_forest", 0), ("xiangyang", 0), ("city_wall", 5)])
        guards = {npc["id"]: npc for npc in winner.act("look")["residents"]}
        assert {"guo", "huang", "yelv"} <= guards.keys()
        assert guards["yelv"]["weapon"] == "wall_spear"
        route(winner, [("xiangyang", 0)])
        walk(winner, 2)
        assert winner.act("journey:take_medicine")["error"] == "npc_unavailable"
        route(winner, [("city_wall", 5)])
        walk(winner, 3)
        assert winner.act("journey:take_medicine")["ok"]
        assert winner.act("siege:aid")["ok"]
        assert not winner.act("siege:aid")["ok"]
        route(loser, [("eagle_forest", 0), ("xiangyang", 0), ("city_wall", 5)])
        assert loser.act("look")["siege"]["aid"] == 1
        walk(loser, 2)
        assert loser.act("siege:guard")["ok"]
        walk(loser, 5)
        assert loser.act("siege:guard")["ok"]
        walk(loser, 4)
        assert loser.act("siege:supply")["siege"]["phase"] == "held"
        assert winner.act("look")["siege"]["phase"] == "held"
        walk(loser, 2)
        assert loser.act("weapon:take:wall_spear")["ok"]
    print("PASS: expansion routes, shared weapon ownership, training and siege")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("server", type=Path)
    parser.add_argument("--godot", type=Path)
    parser.add_argument("--expansion-only", action="store_true")
    args = parser.parse_args()
    if args.expansion_only:
        check_expansion(args.server.resolve())
        sys.exit()
    run(args.server.resolve(), args.godot.resolve() if args.godot else None)
    for expire in (False,True):
        check_daily_world(args.server.resolve(),expire)
    print("PASS: practice, two follow-ups, shared rescue, expiry, witness report and rebirth")
