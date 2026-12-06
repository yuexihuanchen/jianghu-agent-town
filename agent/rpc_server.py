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
    "hong": ("北丐洪七公，直率，爱美食，重悟性", "杨过，且看老叫花子再使一遍！凝神看准来去招势。"),
    "ouyang": ("西毒欧阳锋，视杨过为义子，执着武学", "孩儿，刚才那招，你能复演几分？"),
    "valley_guest": ("绝情谷情花径旁的伤者", "脚下小心，那些猩红花朵上有毒刺！"),
    "gongsun": ("公孙绿萼，怜悯伤者，知道谷中药径", "公子莫急，先照看情花径旁的伤者，我再告知避花药径。"),
    "guzhu": ("公孙止，待客讲礼，戒备陌生人", "庄中深处乃私宅重地，请留步。"),
    "guo": ("郭靖，认得杨过，一心护城", "过儿，你来得正好！城防医棚急缺伤药，可愿替郭伯伯走一趟？"),
    "huang": ("黄蓉，认得杨过，负责药棚交接", "过儿，若带了药箱且在医棚点验清楚，就交到我手里吧。"),
    "boatman": ("桃花岛渡口艄公，只熟悉沿岸路标", "听潮辨岸，记好水势，再到林口细看那方刻石。"),
    "yaoshi": ("黄药师，重见识，讨厌照本宣科", "你既上岛来，便说说你是怎么循着刻石穿出桃林的？"),
    "porter": ("山下市集脚夫，惦记遗失的货单", "少侠行行好！我把货单落在东边货架旁了，前面行商正急着对账。"),
    "merchant": ("山下市集行商，需要找回货单", "货对不上账，我还听说金轮法王最近在终南山下一带走动……"),
}
JOURNEY_DIALOGUE_RULES = {
    "hong": [
        (("剑", "掌", "武功", "招", "教"), "老叫花子这路掌劲讲求沉肩坠肘、蓄势而发。先看完我和老毒物过招，再去对演一式！"),
        (("欧阳", "老毒物", "义父"), "老毒物虽然疯疯癫癫，武功路子却刁钻得很。你若能从他手底悟出一式半招，也算机缘。"),
        (("吃", "酒", "鸡", "菜"), "哈哈，终南山下可有好酒？等下山讨一只叫花鸡来，老叫花子再多指点你几句！"),
    ],
    "ouyang": [
        (("义父", "父", "蛤蟆", "武功", "掌"), "乖孩儿！世上只你认得我这个义父。按着你方才观摩的气韵，上前代演一式给我瞧瞧！"),
        (("洪", "七公", "北丐"), "哼，老叫花子掌力刚猛，却少了三分奇诡。待你摸清运劲门道，自然胜过全真那些木剑把式。"),
    ],
    "valley_guest": [
        (("情花", "伤", "疼", "怎么"), "方才误触情花径，毒刺入肤甚疼……多谢少侠扶我离开这片花丛。"),
        (("绿萼", "药", "路", "谷"), "公孙姑娘心善，她常采药穿行谷侧，必定知道避开情花的小径。"),
    ],
    "gongsun": [
        (("药径", "路", "内院", "情花"), "谷前情花带刺，只有沿石灯旁那条采药小径才能安然绕入内院。"),
        (("公孙止", "爹", "庄主"), "爹爹素来严厉，外客未经通报切莫硬闯庄门。"),
    ],
    "guzhu": [
        (("内院", "药径", "进", "拜访"), "绝情谷不轻易留外客。若无要事，还请早些返回市街。"),
    ],
    "guo": [
        (("药", "医棚", "伤", "襄阳"), "前线将士守城不易，医棚正缺药箱。先领药箱去医棚点验，再送交你郭伯母。"),
        (("黄蓉", "郭伯母", "守城"), "蓉儿在城门东侧调度军需，她最重细心，点验清楚再交她便是。"),
    ],
    "huang": [
        (("药", "医棚", "郭伯伯"), "靖哥哥心系将士，这一箱伤药真是雪中送炭。核验无误便交给我安排。"),
        (("武功", "江湖", "金轮"), "近日听说金轮法王也在关中一带现身，过儿在外行走千万小心，切莫硬拼。"),
    ],
    "boatman": [
        (("刻石", "桃林", "迷", "路"), "外人进桃林必转晕头，记住潮起水声在东，林口石碑刻着进退步数。"),
        (("黄药师", "岛主", "回去"), "岛主就在前头林间，他最厌蠢笨之人，问清路数再去见他。"),
    ],
    "yaoshi": [
        (("阵", "路", "刻石", "桃林"), "桃花阵不过借五行生克与潮汐时辰变化。能自己看破门道，倒比死背口诀强得多。"),
        (("郭靖", "黄蓉", "傻小子"), "哼，蓉儿在襄阳操劳，倒难得你这少年肯去搭把手。"),
    ],
    "porter": [
        (("货单", "货架", "在哪"), "我记得方才在东边布摊货架前歇脚，单子多半夹在货箱缝里了！"),
        (("江湖", "华山", "襄阳", "消息"), "那位行商走南闯北，四处消息灵通得很，你帮他找回货单，他定会细说各地去处。"),
    ],
    "merchant": [
        (("江湖", "去哪", "华山", "绝情", "襄阳", "桃花", "消息"), "多谢少侠！如今四路可通：西北登华山、北入绝情谷、南赴襄阳、东南渡海往桃花岛。听说金轮法王不日也将路过市集，切记练足武艺再与他周旋。"),
    ],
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

    if turn.npc in JOURNEY_NPCS:
        event = next((line.partition("：")[2] for line in reversed(turn.history)
                      if line.startswith("我亲历或获报的事：")), "")
        previous = next((line for line in reversed(turn.history) if line.startswith("玩家：")), "")
        if previous and any(word in turn.message for word in ("记得", "刚才", "回忆")):
            return {"reply": "刚才你说：" + previous.partition("：")[2].encode("utf-8")[:960].decode("utf-8", errors="ignore")}
        for keywords, reply_text in JOURNEY_DIALOGUE_RULES.get(turn.npc, ()):
            if any(word in turn.message for word in keywords):
                if event and turn.npc == "gongsun" and "伤" in turn.message:
                    return {"reply": event}
                return {"reply": reply_text}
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
        if any(term in turn.message for term in ("心经", "玉女", "剑")):
            return {"reply": "玉女心经讲究身法轻灵、剑意绵密，你可在石室内研习后配木剑一试。"}
        if any(term in turn.message for term in ("下山", "市集", "去哪")):
            return {"reply": "既已习得剑式，出古墓沿山门外驿道右行，便可下山往市集历练。"}
        if turn.quest_state == "tomb_verified":
            return {"reply": "试帖已经验过。你可在寒玉床上调息，或研习玉女心经。"}
        return {"reply": "过儿，到我身旁来。你先出示试帖，再在寒玉床调息或研习玉女心经。"}
    if any(term in turn.message for term in ("剑", "练", "左", "右", "怎么")):
        return {"reply": "重阳剑法入门三式：先按「左」，再按「右」，最后「确认式」提交。"}
    if any(term in turn.message for term in ("古墓", "小龙女", "下山")):
        return {"reply": "待你练完三式请取试帖，便能出南门左行往古墓，或找明远师兄切磋。"}
    return {"reply": "欢迎来到终南山练武坪。先拜师学重阳剑法，再完成三式试练。"}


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
