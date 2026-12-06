"""Offline integration checks for the TCP game server and its Agent sidecar."""

import argparse
from contextlib import ExitStack, closing, contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import selectors
import signal
import socket
import sqlite3
import struct
import threading
import sys
import tempfile
import time

from smoke import ROOT, choose_port, read_agent_port, read_frame, running, wait_for_game, write_frame


@contextmanager
def connect(port):
    with socket.create_connection(("127.0.0.1", port), timeout=5) as sock:
        yield sock


@contextmanager
def start_mock(python, delay_ms=0, probe_delay_ms=0, port=0, model_env=None):
    command = [str(python), "-B", str(ROOT / "agent" / "rpc_server.py"), "--port", str(port)]
    if delay_ms:
        command += ["--delay-ms", str(delay_ms)]
    if probe_delay_ms:
        command += ["--probe-delay-ms", str(probe_delay_ms)]
    if model_env is not None:
        command += ["--mode", "model"]
    with running(command, env=model_env) as process:
        yield process, read_agent_port(process)


@contextmanager
def start_game(server, agent_port, database):
    port = choose_port()
    command = [str(server), str(port), str(agent_port), str(database)]
    with running(command, console_group=True) as game:
        wait_for_game(game, port)
        yield game, port


def frame(request_id, op, **fields):
    payload = json.dumps({"id": request_id, "op": op, **fields}, ensure_ascii=False).encode()
    return struct.pack("!I", len(payload)) + payload


def call(sock, request_id, op, *, ok=True, **fields):
    write_frame(sock, {"id": request_id, "op": op, **fields})
    reply = read_frame(sock)
    if reply.get("id") != request_id or reply.get("ok") is not ok:
        raise AssertionError(f"{op} {request_id}: unexpected response {reply}")
    return reply


def stage(sock, expected, request_id="status"):
    actual = call(sock, request_id, "status").get("stage")
    if actual != expected:
        raise AssertionError(f"expected stage {expected}, got {actual}")


def expect_token(reply, field):
    token = reply.get(field)
    if not isinstance(token, str) or not token:
        raise AssertionError(f"missing {field} in response")
    return token


def authenticate(sock, token=None):
    fields = {} if token is None else {"token": token}
    result = expect_token(call(sock, "guest", "guest", **fields), "token")
    if token is not None and result != token:
        raise AssertionError("resumed guest did not return the original token")
    return result


def check_framing(port):
    with connect(port) as sock:
        request = frame("fragmented", "ping")
        for segment in (request[:2], request[2:7], request[7:]):
            sock.sendall(segment)
            time.sleep(0.015)
        reply = read_frame(sock)
        if reply != {
            "ok": True, "id": "fragmented",
            "agent": "山门通信正常。", "stored": True,
        }:
            raise AssertionError(f"old Godot ping response changed: {reply}")
        sock.sendall(frame("combined-a", "ping") + frame("combined-b", "ping"))
        replies = {reply.get("id"): reply.get("ok") for reply in (read_frame(sock), read_frame(sock))}
        if replies != {"combined-a": True, "combined-b": True}:
            raise AssertionError(f"coalesced frames were not both processed: {replies}")


def check_frame_limit(port):
    with connect(port) as sock:
        sock.sendall(struct.pack("!I", (64 * 1024) + 1))
        try:
            result = sock.recv(1)
        except ConnectionResetError:
            return
        if result:
            raise AssertionError("oversized frame did not close the socket")


def learn_and_practice(sock):
    call(sock, "learn", "learn")
    stage(sock, "taught")
    call(sock, "wrong-moves", "practice", ok=False, moves=["left", "left", "confirm"])
    stage(sock, "taught")
    call(sock, "practice", "practice", moves=["left", "right", "confirm"])
    stage(sock, "qualified")


def ask_permit(sock, request_id):
    return call(sock, request_id, "chat", npc="instructor", message="请给我试帖。")


def ask_tool(sock, request_id, intent, npc="instructor", *, ok=True):
    return call(sock, request_id, "chat", npc=npc, message="请指教。", intent=intent, ok=ok)


def check_explicit_chat(port):
    with connect(port) as player:
        token = authenticate(player)
        early = ask_tool(player, "last-mile-early", "request_trial_token")
        assert early["tool_result"]["error"] == "trial_not_qualified"
        assert early["degraded"] is False and "permit" not in early
        assert "请教重阳剑法" in early["tool_result"]["guidance"]
        assert ask_tool(player, "bad-intent", "", ok=False)["error"] == "invalid_request"
        assert ask_tool(player, "unknown-intent", "learn", ok=False)["error"] == "invalid_request"
        assert ask_tool(player, "wrong-intent-type", 1, ok=False)["error"] == "invalid_request"
        status = ask_tool(player, "beginner-guide", "get_training_status")
        assert status["tool_result"]["stage"] == "untrained"
        assert status["tool_result"]["guidance"] in status["reply"]
        learn_and_practice(player)
        qualified = ask_tool(player, "qualified-guide", "get_training_status")
        assert "请取试帖" in qualified["tool_result"]["guidance"]
        blocked = ask_tool(player, "keeper-tool", "request_trial_token", npc="keeper")
        assert blocked["tool_result"]["error"] == "tool_forbidden" and "permit" not in blocked
        stage(player, "qualified")
        issued = ask_tool(player, "explicit-tool", "request_trial_token")
        permit = expect_token(issued, "permit")
        assert issued["tool_result"]["ok"] is True and issued["degraded"] is False
        assert "试帖已发" in issued["reply"]
        assert ask_tool(player, "explicit-tool", "request_trial_token") == issued
        assert ask_tool(player, "explicit-tool", "get_training_status", ok=False)["error"] == "id_conflict"
        for npc in ("instructor", "keeper"):
            result = ask_tool(player, f"{npc}-read-only", "get_training_status", npc=npc)
            tool = result["tool_result"]
            assert tool["stage"] == "permit_issued" and tool["guidance"] in result["reply"]
            assert "山门" in tool["guidance"]
            assert all(secret not in json.dumps(result) for secret in (permit, token))
            assert "permit" not in result and "permit" not in tool


def check_quest(port):
    with connect(port) as player, connect(port) as other:
        call(player, "anonymous", "status", ok=False)
        call(player, "invalid-session", "guest", ok=False, token="invalid")
        token = authenticate(player)
        other_token = authenticate(other)
        call(player, "rebind", "guest", ok=False, token=other_token)
        if other_token == token:
            raise AssertionError("different guests received the same session token")
        stage(player, "untrained")
        call(player, "skip", "practice", ok=False, moves=["left", "right", "confirm"])
        early = call(player, "premature", "chat", npc="instructor", message="请给我试帖。")
        if early.get("tool_result", {}).get("error") != "trial_not_qualified":
            raise AssertionError("C++ did not deny the premature tool proposal")
        stage(player, "untrained")
        learn_and_practice(player)

        wrong_npc = call(player, "wrong-npc", "chat", npc="keeper", message="请给我试帖。")
        if wrong_npc.get("permit") or wrong_npc.get("tool_result", {}).get("error") != "tool_forbidden":
            raise AssertionError("keeper issued a permit reserved for the instructor")
        stage(player, "qualified")
        first = ask_permit(player, "issue")
        permit = expect_token(first, "permit")
        stage(player, "permit_issued")
        progress = call(player, "progress", "chat", npc="instructor", message="请告诉我进度。")
        summary = progress.get("tool_result", {})
        if summary.get("stage") != "permit_issued" or "permit" in summary or progress.get("permit"):
            raise AssertionError("progress tool omitted state or exposed the permit")
        if ask_permit(player, "issue") != first:
            raise AssertionError("replaying the same mutation did not return the same outcome")
        call(player, "issue", "chat", ok=False, npc="instructor", message="修改了请求内容")
        again = ask_permit(player, "issue-again")
        if again.get("permit") not in (None, permit):
            raise AssertionError("a second request created a second permit")

        call(other, "verify-other", "verify", ok=False, permit=permit)
        stage(other, "untrained")
        call(player, "bad-permit", "verify", ok=False, permit="invalid")
        stage(player, "permit_issued")
        verified = call(player, "verify", "verify", permit=permit)
        stage(player, "tomb_verified")
        return token, permit, verified


def check_journey_events(port):
    with connect(port) as player, connect(port) as other:
        token = authenticate(player)
        authenticate(other)
        for request_id, name in (("control", "A\nB"), ("long", "侠" * 13)):
            assert call(player, request_id, "set_name", ok=False, name=name)["error"] == "invalid_name"
        for conn in (player, other):
            assert call(conn, "shared-name", "set_name", name="同名")["display_name"] == "同名"
            assert call(conn, "far-npc", "chat", ok=False, npc="hong", message="你好")["error"] == "npc_unavailable"
            call(conn, "to-trail", "travel", destination="trail")
            call(conn, "to-market", "travel", destination="market")
            call(conn, "to-valley", "travel", destination="jueqing_valley")
        call(other, "market-return", "travel", destination="market")
        assert call(other, "early-handover", "journey", ok=False,
                    event="report_errand")["error"] == "journey_prerequisite"
        call(other, "take-errand", "journey", event="take_errand")
        call(other, "to-trail-again", "travel", destination="trail")
        call(other, "market-again", "travel", destination="market")
        call(other, "find-manifest", "journey", event="find_manifest")
        assert call(other, "handover", "journey", event="report_errand")["growth"]["outer"] == 5
        call(other, "return-to-valley", "travel", destination="jueqing_valley")
        assert call(player, "wrong-event", "journey", ok=False,
                    event="take_medicine")["error"] == "journey_unavailable"
        assert call(player, "premature", "journey", ok=False,
                    event="ask_herbs")["error"] == "journey_prerequisite"
        assert not call(player, "barred", "journey", event="valley_gate")["follow_herb_path"]
        lord = call(player, "gate-witness", "chat", npc="guzhu", message="你见过我吗？")
        assert "内院门口" in lord["reply"]
        call(player, "help", "journey", event="help_traveler")
        witness = call(player, "green", "chat", npc="gongsun", message="你听说了吗？")
        stranger = call(player, "lord", "chat", npc="guzhu", message="你听说了吗？")
        unrelated = call(other, "green", "chat", npc="gongsun", message="你听说了吗？")
        assert "杨过救了他" in witness["reply"]
        assert "杨过救了他" not in stranger["reply"] and "杨过救了他" not in unrelated["reply"]
        assert call(player, "duel-wrong-scene", "journey", ok=False, event="courtyard_duel")["error"] == "journey_unavailable"
        for req in ("reward", "reward", "second-reward"):
            herbs = call(player, req, "journey", event="ask_herbs")["growth"]
            assert herbs["outer"] == 5 and "help_traveler" in herbs["events"] and "ask_herbs" in herbs["events"]
        assert call(player, "herb-path", "journey", event="valley_gate")["follow_herb_path"]
        call(other, "other-back-market", "travel", destination="market")
        wheel_first = call(other, "wheel-1", "journey", event="defeat_wheel_master")["growth"]
        wheel_second = call(other, "wheel-2", "journey", event="defeat_wheel_master")["growth"]
        assert wheel_first["outer"] == 15 and wheel_second["outer"] == 15
        assert "defeat_wheel_master" in wheel_second["events"]
        call(other, "other-back-trail", "travel", destination="trail")
        call(other, "other-back-courtyard", "travel", destination="courtyard")
        duel_first = call(other, "duel-1", "journey", event="courtyard_duel")["growth"]
        duel_second = call(other, "duel-2", "journey", event="courtyard_duel")["growth"]
        assert duel_first["outer"] == 20 and duel_second["outer"] == 20 and "courtyard_duel" in duel_second["events"]
    with connect(port) as resumed:
        authenticate(resumed, token)
        state = call(resumed, "resumed-journey", "growth")
        assert state["display_name"] == "同名" and state["growth"]["scene"] == "jueqing_valley"
        assert "ask_herbs" in state["growth"]["events"] and "help_traveler" in state["growth"]["events"]
    return token


def check_journey_restart(port, token):
    with connect(port) as player:
        authenticate(player, token)
        memory = call(player, "restart-witness", "chat", npc="gongsun", message="那位旅人呢？")
        assert "杨过救了他" in memory["reply"]
        assert call(player, "restart-reward", "journey", event="ask_herbs")["growth"]["outer"] == 5


def check_v3_migration(server, agent, database):
    token, permit = "a" * 32, "b" * 32
    with closing(sqlite3.connect(database)) as legacy, legacy:
        legacy.executescript("""
            CREATE TABLE quest_players (id INTEGER PRIMARY KEY, session_token TEXT,
                stage INTEGER, permit TEXT);
            CREATE TABLE quest_growth (player INTEGER PRIMARY KEY REFERENCES quest_players(id),
                inner_milli INTEGER, outer_skill INTEGER, elixirs INTEGER, scene TEXT,
                has_sword INTEGER, sword_equipped INTEGER, knows_jade INTEGER, in_chamber INTEGER);
            INSERT INTO quest_growth VALUES (1, 12000, 35, 0, 'tomb', 1, 1, 1, 1);
            PRAGMA user_version = 3;
        """)
        legacy.execute("INSERT INTO quest_players VALUES (1, ?, 3, ?)", (token, permit))
    with start_game(server, agent, database) as (game, port), connect(port) as player:
        authenticate(player, token)
        reply = call(player, "migrate", "growth")
        assert reply["permit"] == permit and reply["display_name"] == ""
        growth = reply["growth"]
        assert growth["scene"] == "tomb_room" and growth["outer"] == 35 and growth["inner"] >= 12
        assert growth["sword_equipped"] and growth["knows_jade"]
        assert call(player, "rename-old", "set_name", name="临风")["permit"] == permit
        check_shutdown(game)


def check_training(port):
    with connect(port) as player:
        token = authenticate(player)
        def growth(request_id, op="growth", **fields):
            return call(player, request_id, op, **fields)["growth"]

        assert call(player, "bad-alias", "set_name", ok=False, name="   ")["error"] == "invalid_name"
        assert call(player, "alias", "set_name", name="临风")["display_name"] == "临风"
        assert call(player, "alias", "set_name", name="临风")["display_name"] == "临风"
        assert call(player, "name-check", "status")["display_name"] == "临风"
        initial = growth("initial")
        assert initial["scene"] == "courtyard" and initial["elixirs"] == 1
        assert initial["inner"] == initial["outer"] == initial["power"] == 0
        assert growth("depart", "travel", destination="trail")["scene"] == "trail"
        assert call(player, "skip-market", "travel", ok=False, destination="huashan")["error"] == "use_mountain_trail"
        growth("market-journey", "travel", destination="market")
        for remote in ("huashan", "jueqing_valley", "xiangyang", "peach_island"):
            assert growth("to-" + remote, "travel", destination=remote)["scene"] == remote
            assert call(player, "skip-back-" + remote, "travel", ok=False,
                        destination="trail")["error"] == "use_mountain_trail"
            assert growth("back-" + remote, "travel", destination="market")["scene"] == "market"
        growth("market-back", "travel", destination="trail")
        assert growth("visit", "travel", destination="tomb")["scene"] == "tomb"
        assert call(player, "outside-study", "study_manual", ok=False)["error"] == "tomb_required"
        assert growth("step-inside", "travel", destination="tomb_room")["scene"] == "tomb_room"
        assert growth("study", "study_manual")["knows_jade"]
        assert growth("study", "study_manual")["outer"] == 5
        assert growth("sit-bed", "meditate", enabled=True)["meditating"]
        growth("step-outside", "travel", destination="tomb")
        assert growth("return", "travel", destination="trail")["scene"] == "trail"
        growth("home", "travel", destination="courtyard")
        assert not growth("bag")["has_sword"]
        assert call(player, "empty", "equip_sword", ok=False)["error"] == "weapon_missing"
        assert growth("take", "pickup_sword")["has_sword"]
        assert growth("wear", "equip_sword")["sword_equipped"]
        assert not growth("remove", "unequip_sword")["sword_equipped"]
        learn_and_practice(player)
        assert growth("after-quest")["outer"] == 15
        order = ["left", "right", "confirm"]
        assert growth("second-form", "practice", moves=order)["outer"] == 25
        assert growth("second-form", "practice", moves=order)["outer"] == 25
        permit = expect_token(ask_permit(player, "training-permit"), "permit")
        assert growth("sit", "meditate", enabled=True)["meditating"]
        time.sleep(2.1)
        cultivated = growth("while-sitting")
        assert cultivated["inner"] >= 6 and cultivated["power"] == cultivated["inner"] + 25
        used = growth("medicine", "elixir")
        assert used["inner"] >= cultivated["inner"] + 12 and used["elixirs"] == 0
        assert growth("medicine", "elixir") == used
        assert call(player, "medicine-again", "elixir", ok=False)["error"] == "no_elixir"
    time.sleep(2.1)
    with connect(port) as player:
        authenticate(player, token)
        replayed_sit = growth("sit", "meditate", enabled=True)
        assert replayed_sit["inner"] == used["inner"] and not replayed_sit["meditating"]
        restored = growth("reconnected")
        assert restored["inner"] == used["inner"] and not restored["meditating"]
        time.sleep(1.1)
        assert growth("walking")["inner"] >= restored["inner"] + 1
        # Complete the requirement using actual service-side online time.
        growth("sit-again", "meditate", enabled=True)
        time.sleep(4.1)
        assert growth("ready")["can_travel"]
        ready_advice = ask_tool(player, "ready-guide", "get_training_status")
        assert "南侧的山门" in ready_advice["tool_result"]["guidance"]
        for destination in ("tomb", "market"):
            assert call(player, "skip-trail-" + destination, "travel", ok=False,
                        destination=destination)["error"] == "use_mountain_trail"
        assert growth("leave-gate", "travel", destination="trail")["scene"] == "trail"
        for destination in ("tomb", "market"):
            assert growth("enter-" + destination, "travel", destination=destination)["scene"] == destination
            assert call(player, "remote-form-" + destination, "practice", ok=False,
                        moves=order)["error"] == "courtyard_required"
            if destination == "tomb":
                call(player, "tomb-verify", "verify", permit=permit)
                reply = call(player, "keeper-hello", "chat", npc="keeper", message="你好")
                assert "已经验过" in reply["reply"]
            assert call(player, "skip-return-" + destination, "travel", ok=False,
                        destination="courtyard")["error"] == "use_mountain_trail"
            other_branch = "market" if destination == "tomb" else "tomb"
            assert call(player, "skip-branch-" + destination, "travel", ok=False,
                        destination=other_branch)["error"] == "use_mountain_trail"
            assert growth("return-" + destination, "travel", destination="trail")["scene"] == "trail"
        assert growth("enter-gate", "travel", destination="courtyard")["scene"] == "courtyard"
        # A delayed retry acknowledges the original action without reviving its old scene or stats.
        assert growth("enter-tomb", "travel", destination="tomb")["scene"] == "courtyard"
        assert growth("medicine", "elixir")["inner"] >= 30
        assert growth("second-form", "practice", moves=order)["inner"] >= 30
        with connect(port) as recent:
            authenticate(recent, token)
            current = call(recent, "recent-start", "growth")["growth"]
            time.sleep(1.1)
            assert growth("older-heartbeat")["inner"] == current["inner"]
            error = call(player, "older-sit", "meditate", ok=False, enabled=True)
            assert error["error"] == "training_in_other_window"
            assert call(recent, "recent-heartbeat", "growth")["growth"]["inner"] >= current["inner"] + 1
    return token


def check_memory_and_competing_permits(port):
    with connect(port) as player, connect(port) as other, connect(port) as same_player:
        token = authenticate(player)
        authenticate(other)
        authenticate(same_player, token)
        message = "第一次问候。" + "a" * (512 - len("第一次问候。".encode()))
        first = call(player, "greet", "chat", npc="instructor", message=message)
        recalled = call(same_player, "recall", "chat", npc="instructor", message="还记得刚才吗？")
        if not first.get("reply") or "第一次问候。" not in recalled.get("reply", ""):
            raise AssertionError("the same player could not recall their stored conversation")
        for sock, npc in ((other, "instructor"), (player, "keeper")):
            isolated = call(sock, "isolated", "chat", npc=npc, message="还记得刚才吗？")
            if isolated.get("reply") != "这里还没有之前的谈话。":
                raise AssertionError(f"memory was not isolated by player and NPC: {isolated}")

        learn_and_practice(player)
        for sock, request_id in ((player, "race-1"), (same_player, "race-2")):
            write_frame(sock, {
                "id": request_id, "op": "chat", "npc": "instructor", "message": "请给我试帖。",
            })
        resulting_permits = set()
        for sock, request_id in ((player, "race-1"), (same_player, "race-2")):
            reply = read_frame(sock)
            if reply.get("id") != request_id or reply.get("ok") is not True:
                raise AssertionError(f"concurrent request failed unexpectedly: {reply}")
            if reply.get("permit"):
                resulting_permits.add(reply["permit"])
        if len(resulting_permits) != 1:
            raise AssertionError("concurrent requests did not produce exactly one unique permit")
        for sock in (player, same_player):
            snapshot = call(sock, "race-status", "status")
            if snapshot.get("stage") != "permit_issued" or snapshot.get("permit") not in resulting_permits:
                raise AssertionError("status did not return the concurrently issued permit")


def check_queue_pressure(port):
    with ExitStack() as stack, selectors.DefaultSelector() as ready:
        for index in range(7):
            sock = stack.enter_context(connect(port))
            ready.register(sock, selectors.EVENT_READ)
            sock.sendall(b"".join(frame(f"pressure-{index}-{item}", "ping") for item in range(15)))
        end = time.monotonic() + 2
        while time.monotonic() < end:
            for key, _ in ready.select(timeout=0.10):
                reply = read_frame(key.fileobj)
                if reply.get("error") == "busy":
                    return
        raise AssertionError("server did not reject work when the bounded RPC queue filled")


def check_restart(port, token, permit, verified):
    with connect(port) as player:
        authenticate(player, token)
        stage(player, "tomb_verified")
        if call(player, "verify", "verify", permit=permit) != verified:
            raise AssertionError("replayed verification changed after process restart")


def request_shutdown(game):
    game.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGTERM)


def check_shutdown(game):
    request_shutdown(game)
    if game.wait(timeout=5) != 0:
        raise AssertionError("server did not exit cleanly after the shutdown signal")


def check_shutdown_drains(server, python, database):
    with start_mock(python, probe_delay_ms=250) as (_, agent_port):
        with start_game(server, agent_port, database) as (game, port):
            with connect(port) as client:
                write_frame(client, {"id": "before-shutdown", "op": "ping"})
                # Allow the server to accept and start the delayed RPC before signaling.
                time.sleep(0.12)
                request_shutdown(game)
                reply = read_frame(client)
                if reply.get("id") != "before-shutdown" or reply.get("ok") is not True:
                    raise AssertionError("shutdown did not drain an accepted request")
                if game.wait(timeout=5) != 0:
                    raise AssertionError("server did not exit after draining its pending work")
            with socket.socket() as client:
                client.settimeout(0.5)
                if client.connect_ex(("127.0.0.1", port)) == 0:
                    raise AssertionError("server listener remained open after shutdown")


def check_disconnect(server, python, database):
    with start_mock(python, delay_ms=350) as (_, agent_port):
        with start_game(server, agent_port, database) as (game, port):
            with connect(port) as abandoned:
                token = authenticate(abandoned)
                learn_and_practice(abandoned)
                write_frame(abandoned, {
                    "id": "abandoned", "op": "chat", "npc": "instructor", "message": "请给我试帖。",
                })
                time.sleep(0.12)
            with connect(port) as resumed:
                authenticate(resumed, token)
                time.sleep(0.40)
                stage(resumed, "qualified")
                expect_token(ask_permit(resumed, "abandoned"), "permit")
            check_shutdown(game)


def check_slow_agent(server, python, database):
    delay_ms = 1600
    with start_mock(python, delay_ms, probe_delay_ms=delay_ms) as (mock, agent_port):
        with start_game(server, agent_port, database) as (game, port):
            with connect(port) as waiting, connect(port) as healthy:
                authenticate(waiting)
                authenticate(healthy)
                write_frame(waiting, {"id": "slow", "op": "chat", "npc": "instructor", "message": "您好"})
                time.sleep(0.12)
                begun = time.monotonic()
                stage(healthy, "untrained", "while-agent-waits")
                elapsed = time.monotonic() - begun
                if elapsed >= 0.30:
                    raise AssertionError(f"independent status took {elapsed:.3f}s during {delay_ms}ms Mock wait")
                slow_reply = read_frame(waiting)
                if slow_reply.get("id") != "slow" or slow_reply.get("degraded") is not True:
                    raise AssertionError(f"slow Agent did not degrade at deadline: {slow_reply}")
                call(healthy, "deadline", "ping", ok=False)

                check_queue_pressure(port)
                mock.terminate()
                mock.wait(timeout=2)
                # Overload connections close asynchronously. Retry the same request
                # while cancellation frees the RPC worker queue.
                for _ in range(20):
                    write_frame(waiting, {"id": "agent-unavailable", "op": "chat",
                                          "npc": "instructor", "message": "还能回复吗？"})
                    fallback = read_frame(waiting)
                    if fallback.get("id") != "agent-unavailable":
                        raise AssertionError("response ID mismatch during Agent outage")
                    if fallback.get("error") != "busy":
                        break
                    time.sleep(0.05)
                if fallback.get("ok") is not True or fallback.get("permit") or fallback.get("degraded") is not True:
                    raise AssertionError(f"expected safe Agent fallback: {fallback}")
                stage(waiting, "untrained", "after-fallback")
                learn_and_practice(waiting)
                offline = ask_tool(waiting, "offline-permit", "request_trial_token")
                expect_token(offline, "permit")
                assert offline["degraded"] is False and "试帖已发" in offline["reply"]
                with start_mock(python, port=agent_port):
                    for retry in range(8):
                        request_id = f"agent-recovered-{retry}"
                        write_frame(waiting, {"id": request_id, "op": "ping"})
                        answer = read_frame(waiting)
                        if answer.get("id") != request_id:
                            raise AssertionError("response ID mismatch during Agent recovery")
                        if answer.get("ok") is True:
                            break
                        time.sleep(0.30)
                    else:
                        raise AssertionError("RPC channel did not recover after the Agent returned")
            check_shutdown(game)


def check_model_mode(server, python, database):
    exchanges = []

    class Provider(BaseHTTPRequestHandler):
        def log_message(self, *_args):
            pass

        def do_POST(self):
            payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            inputs = json.loads(payload["messages"][-1]["content"])
            exchanges.append(inputs)
            if inputs.get("tool_result"):
                action = {"reply": "请等候，我还要确认你的身份。"}
            elif inputs["player_message"] == "请给我试帖。":
                action = {"tool": "request_trial_token"}
            else:
                action = {"reply": "远来辛苦，先歇一歇。"}
            response = {"choices": [{"message": {"content": json.dumps(action, ensure_ascii=False)}}]}
            data = json.dumps(response).encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    with ThreadingHTTPServer(("127.0.0.1", 0), Provider) as provider:
        serving = threading.Thread(target=provider.serve_forever, daemon=True)
        serving.start()
        try:
            provider_env = dict(os.environ, ZHONGNAN_MODEL_NAME="local-fixture",
                                ZHONGNAN_MODEL_API_KEY="test-fixture",
                                ZHONGNAN_MODEL_BASE_URL=f"http://127.0.0.1:{provider.server_port}/v1")
            with start_mock(python, model_env=provider_env) as (_, agent_port):
                with start_game(server, agent_port, database) as (game, port):
                    with connect(port) as sock:
                        token = authenticate(sock)
                        learn_and_practice(sock)
                        answer = ask_permit(sock, "model-issue")
                        permit = expect_token(answer, "permit")
                        if "试帖已发" not in answer.get("reply", "") or answer.get("degraded") is not False:
                            raise AssertionError("NPC did not report the committed permit fact")
                        guidance = answer["tool_result"]["guidance"]
                        assert guidance in answer["reply"], "Committed tool reply left out its guidance"
                        greet = call(sock, "greet-after-tool", "chat", npc="instructor", message="你好。")
                        assert greet["reply"] == "远来辛苦，先歇一歇。" and greet["degraded"] is False
                        call(sock, "model-verify", "verify", permit=permit)
                    with connect(port) as sock:
                        authenticate(sock)
                        learn_and_practice(sock)
                        typed = ask_tool(sock, "typed-in-model-mode", "request_trial_token")
                        expect_token(typed, "permit")
                        assert typed["tool_result"]["ok"] is True and typed["degraded"] is False
                    check_shutdown(game)
        finally:
            provider.shutdown()
            serving.join(timeout=3)

    if [exchange.get("player_message") for exchange in exchanges] != ["请给我试帖。", "你好。"]:
        raise AssertionError("A resolved tool or explicit action made an unnecessary model call")
    assert exchanges[0]["quest_state"] == "qualified" and exchanges[1]["quest_state"] == "permit_issued"
    assert any(answer["reply"] in line for line in exchanges[1]["history"]), "Model history differs from the committed tool reply"
    wire = json.dumps(exchanges)
    if permit in wire or token in wire:
        raise AssertionError("The model fixture received game credentials")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=lambda value: Path(value).resolve())
    parser.add_argument("--agent-python", type=Path, default=Path(sys.executable))
    options = parser.parse_args()
    output = ROOT / "build" / "smoke"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temporary:
        database = Path(temporary) / "game.sqlite3"
        with start_mock(options.agent_python) as (_, agent_port):
            with start_game(options.server, agent_port, database) as (game, port):
                check_frame_limit(port)
                check_framing(port)
                check_explicit_chat(port)
                token, permit, verified = check_quest(port)
                training_token = check_training(port)
                journey_token = check_journey_events(port)
                check_memory_and_competing_permits(port)
                check_shutdown(game)
            with start_game(options.server, agent_port, database) as (game, port):
                check_restart(port, token, permit, verified)
                check_journey_restart(port, journey_token)
                with connect(port) as player:
                    authenticate(player, training_token)
                    growth = call(player, "restart-growth", "growth")["growth"]
                    assert growth["can_travel"] and growth["scene"] == "courtyard"
                    assert growth["outer"] == 25 and growth["has_sword"] and growth["knows_jade"] and growth["elixirs"] == 0
                check_shutdown(game)
            check_v3_migration(options.server, agent_port, Path(temporary) / "v3.sqlite3")
        check_slow_agent(options.server, options.agent_python, Path(temporary) / "slow.sqlite3")
        check_disconnect(options.server, options.agent_python, Path(temporary) / "disconnect.sqlite3")
        check_shutdown_drains(options.server, options.agent_python, Path(temporary) / "drain.sqlite3")
        check_model_mode(options.server, options.agent_python, Path(temporary) / "model-fixture.sqlite3")
    print("PASS: framing, explicit NPC actions, quest lifecycle, cultivation, travel, idempotency, restart, memory isolation, RPC recovery, backpressure, cancellation, model dialogue and factual tool results, and graceful shutdown")


if __name__ == "__main__":
    main()
