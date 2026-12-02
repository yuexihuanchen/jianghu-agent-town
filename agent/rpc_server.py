"""Local stateless Agent service with deterministic dialogue and typed tool proposals."""

import argparse
from concurrent import futures
import threading

import grpc

import agent_pb2 as messages
import agent_pb2_grpc as service
from model_adapter import ChatModel, InvalidModelOutput, ModelUnavailable


TOOL_NUMBERS = {
    "get_training_status": messages.GET_TRAINING_STATUS,
    "request_trial_token": messages.REQUEST_TRIAL_TOKEN,
}
JOURNEY_NPCS = {
    "hong": ("北丐洪七公，直率，爱美食，重悟性", "杨过，且看老叫花子再使一遍。"),
    "ouyang": ("西毒欧阳锋，视杨过为义子，执着武学", "孩儿，刚才那招，你能复演几分？"),
    "valley_guest": ("绝情谷情花径旁的伤者", "脚下小心，那些花上有刺。"),
    "gongsun": ("公孙绿萼，怜悯伤者，知道谷中药径", "陌生人要进谷，先从庄门问路。"),
    "guzhu": ("公孙止，待客讲礼，戒备陌生人", "庄中深处有私宅，请止步。"),
    "guo": ("郭靖，认得杨过，一心护城", "过儿，医棚还缺药，你可愿搭把手？"),
    "huang": ("黄蓉，认得杨过，负责药棚交接", "过儿，若带了药箱，请交到我手里。"),
    "boatman": ("桃花岛渡口艄公，只熟悉沿岸路标", "听潮找岸，见刻石再转向桃林。"),
    "yaoshi": ("黄药师，重见识，讨厌照本宣科", "你若记得怎么进来的，说给我听。"),
    "porter": ("山下市集脚夫，惦记遗失的货单", "少侠，摊后的行商正在找一张货单。"),
    "merchant": ("山下市集行商，需要找回货单", "货对不上账，得先找到那张单子。"),
    "wheel_master": ("蒙古国师金轮法王，惯使金轮，正在市集暂歇", "你也要过这条官道？"),
    "tea_keeper": ("山下市集的茶铺掌柜，熟悉市街和来往旅客", "赶路辛苦，檐下有个空位。"),
}
NPC_ROLES = {
    "instructor": "终南山练武坪的教习，知道玩家在江湖中的身份是杨过",
    "keeper": "古墓派小龙女，认得杨过，话少，只知道古墓中亲历或获报的事",
    **{name: profile[0] for name, profile in JOURNEY_NPCS.items()},
}


def byte_size(text):
    return len(text.encode("utf-8"))


def bounded(text, limit):
    return byte_size(text) <= limit and "\0" not in text


def decide(turn):
    if turn.npc == "probe":
        return {"reply": "山门通信正常。"}

    if turn.quest_state in ("少年杨过", "当地孩童"):
        witness = next((line.partition("：")[2] for line in reversed(turn.history)
                        if line.startswith("我亲历或获报的事：")), "")
        if "尚无交往记录" in witness and turn.npc in JOURNEY_NPCS:
            if turn.quest_state == "当地孩童" and turn.npc in {"hong", "ouyang", "guo", "huang"}:
                return {"reply": "小友，来这里可有同伴？"}
            return {"reply": JOURNEY_NPCS[turn.npc][1]}
        return {"reply": witness or "今日初见，愿闻其详。"}

    if turn.npc in JOURNEY_NPCS:
        event = next((line.partition("：")[2] for line in reversed(turn.history)
                      if line.startswith("我亲历或获报的事：")), "")
        previous = next((line for line in reversed(turn.history) if line.startswith("玩家：")), "")
        if previous and any(word in turn.message for word in ("记得", "刚才", "回忆")):
            return {"reply": "刚才你说：" + previous.partition("：")[2].encode("utf-8")[:960].decode("utf-8", errors="ignore")}
        return {"reply": event or JOURNEY_NPCS[turn.npc][1]}
    if turn.HasField("tool_result"):
        result = turn.tool_result
        if result.tool == messages.REQUEST_TRIAL_TOKEN:
            prefix = "试帖已备好。" if result.success else "这次未能发放试帖。"
        else:
            prefix = "这是你当前的试练进度。" if result.success else "暂时查不到试练进度。"
        return {"reply": prefix + (" " + result.detail if result.detail else "")}

    if any(term in turn.message for term in ("刚才", "之前", "记得")):
        if turn.history:
            last_player_message = next((text for text in reversed(turn.history) if text.startswith("玩家：")),
                                       turn.history[-1])
            recalled = last_player_message.encode("utf-8")[:960].decode("utf-8", errors="ignore")
            return {"reply": "刚才的谈话是：" + recalled}
        return {"reply": "这里还没有之前的谈话。"}
    if "试帖" in turn.message:
        return {"tool": messages.REQUEST_TRIAL_TOKEN}
    if any(term in turn.message for term in ("进度", "练得")):
        return {"tool": messages.GET_TRAINING_STATUS}
    if turn.npc == "keeper":
        if turn.quest_state == "tomb_verified":
            return {"reply": "试帖已经验过。你可在寒玉床上调息。"}
        return {"reply": "过儿，到我身旁来。你可在寒玉床调息，也可研习玉女心经。"}
    return {"reply": "欢迎来到终南山练武坪。请随我练习。"}


class LocalAgent(service.AgentServiceServicer):
    def __init__(self, delay_ms, probe_delay_ms, model=None):
        self.model = model
        self.delay = delay_ms / 1000
        self.probe_delay = probe_delay_ms / 1000

    def DecideNextAction(self, request, context):
        if (not request.request_id or not bounded(request.request_id, 64)
                or (request.npc != "probe" and request.npc not in NPC_ROLES)
                or not bounded(request.quest_state, 64) or not bounded(request.message, 1024)
                or len(request.history) > 8
                or any(not bounded(text, 1036) for text in request.history)
                or sum(byte_size(text) for text in request.history) > 6300):
            context.abort(grpc.StatusCode.INVALID_ARGUMENT, "Agent turn exceeds field limits")
        if request.HasField("tool_result"):
            result = request.tool_result
            if (result.tool not in (messages.GET_TRAINING_STATUS, messages.REQUEST_TRIAL_TOKEN)
                    or not bounded(result.detail, 768)):
                context.abort(grpc.StatusCode.INVALID_ARGUMENT, "Invalid tool result")
        else:
            delay = self.probe_delay if request.npc == "probe" else self.delay
            if delay:
                cancelled = threading.Event()
                if not context.add_callback(cancelled.set) or cancelled.wait(delay):
                    context.abort(grpc.StatusCode.CANCELLED, "Agent turn cancelled")

        if self.model is None or request.npc == "probe":
            action = decide(request)
        else:
            feedback = None
            if request.HasField("tool_result"):
                result = request.tool_result
                tool_name = next(name for name, value in TOOL_NUMBERS.items() if value == result.tool)
                feedback = {"name": tool_name, "success": result.success}
            remaining = context.time_remaining()
            try:
                action = self.model.decide(request, NPC_ROLES[request.npc], feedback,
                                           remaining if remaining is not None else 8.0)
            except TimeoutError:
                context.abort(grpc.StatusCode.DEADLINE_EXCEEDED, "Model deadline expired")
            except ModelUnavailable:
                context.abort(grpc.StatusCode.UNAVAILABLE, "Model endpoint unavailable")
            except InvalidModelOutput:
                context.abort(grpc.StatusCode.INVALID_ARGUMENT, "Invalid model decision")
            if "tool" in action:
                action["tool"] = TOOL_NUMBERS[action["tool"]]

        return messages.AgentDecision(request_id=request.request_id, **action)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=("mock", "model"), default="mock")
    parser.add_argument("--port", type=int, default=17861)
    parser.add_argument("--delay-ms", type=int, default=0)
    parser.add_argument("--probe-delay-ms", type=int, default=0)
    options = parser.parse_args()
    if not 0 <= options.port <= 65535:
        parser.error("--port must be between 0 and 65535")
    if any(not 0 <= value <= 30000 for value in (options.delay_ms, options.probe_delay_ms)):
        parser.error("delay must be between 0 and 30000 ms")

    try:
        model = ChatModel.from_environment() if options.mode == "model" else None
    except ValueError:
        parser.error("Set ZHONGNAN_MODEL_BASE_URL, ZHONGNAN_MODEL_NAME and ZHONGNAN_MODEL_API_KEY")

    with futures.ThreadPoolExecutor(max_workers=4) as workers:
        server = grpc.server(workers, maximum_concurrent_rpcs=8, options=(
            ("grpc.so_reuseport", 0),
            ("grpc.max_receive_message_length", 10 * 1024),
            ("grpc.max_send_message_length", 4096),
        ))
        service.add_AgentServiceServicer_to_server(
            LocalAgent(options.delay_ms, options.probe_delay_ms, model), server,
        )
        port = server.add_insecure_port(f"127.0.0.1:{options.port}")
        if not port:
            parser.error("Could not bind the loopback Agent port")
        server.start()
        print(port, flush=True)
        try:
            server.wait_for_termination()
        finally:
            server.stop(grace=0).wait()


if __name__ == "__main__":
    main()
