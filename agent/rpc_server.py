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
    "yelv": ("耶律齐，沉稳有礼，在襄阳城墙接应守军", "城头风大，站到内侧说话。"),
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
    "senior": "全真教清和，教晚辈拆招，愿意答谢送药的人",
    "disciple": "全真教明远，负责演武场切磋，点到即止",
    "sun": "孙婆婆，守着活死人墓，关心上山的孩子",
    **{name: profile[0] for name, profile in JOURNEY_NPCS.items()},
}
WORLD_TOPICS = {
    "instructor": (("剑", "练", "口诀"), "口诀记得再熟，站不稳也没用。先在廊下看看师兄怎么起势。"),
    "senior": (("剑", "练", "教"), "先学退半步。剑要收得住，才谈得上回锋。你来我身旁看一遍。"),
    "disciple": (("剑", "练", "切磋"), "我先试一记横扫。看剑尖再动，急着出手容易露空。"),
    "keeper": (("寒玉", "调息", "剑"), "寒玉床就在旁边。坐不住就下来，别逞强。"),
    "sun": (("药", "伤", "好些"), "歇过这阵就好多了。劳你惦记，天黑前记得下山。"),
    "merchant": (("药", "买", "卖"), "我收从山上采来的草药。要卖就让我看看成色，别把湿叶混进去。"),
    "porter": (("货", "帮忙", "委托"), "我把货单落在摊边了。找着就交给行商，他认得那上头的印记。"),
    "tea_keeper": (("茶", "歇", "市集"), "茶刚沏好，檐下可坐。要问去处，也等脚夫歇口气再问。"),
    "wheel_master": (("轮", "武功", "切磋"), "手上使几具轮并不难，难的是手停了，力还收得住。"),
    "hong": (("掌", "武功", "切磋"), "这一掌讲究留力。你若有心学，先看老叫花子怎样收掌。"),
    "ouyang": (("武功", "招", "练"), "把方才那式演来看看。我只问气从何处起，别背给我听。"),
    "valley_guest": (("花", "伤", "帮"), "刺扎在衣袖上了。要扶我，先往石径那边绕一步。"),
    "guzhu": (("谷", "门", "药"), "庄门有人接引。里头有伤人的花，未经主人应允别过去。"),
    "gongsun": (("花", "药", "路"), "沿着没有花的石径走。我可以告诉你在哪一处折回。"),
    "guo": (("药", "帮", "城"), "医棚正缺人送药。若你愿意搭把手，带药箱去找蓉儿。"),
    "huang": (("药", "帮", "城"), "先在医棚点过药箱，再交到我手里。少一包也得查清。"),
    "boatman": (("路", "船", "岛"), "听见潮声便知道岸往哪边。看见刻石再转，桃林里别跟着花瓣走。"),
    "yaoshi": (("路", "岛", "阵"), "只说你自己见过的。你过刻石之前，潮声是在左边还是右边？"),
    "yelv": (("城", "守军", "换防"), "我待会儿要接应下一队守军。你若愿帮忙，就选一段城墙协守。"),
}
WORLD_EVENTS = {
    "watch_duel": "你在雪脊旁看了半晌。看出刚才那掌为何只用七分力了吗？",
    "show_form": "刚才那一式有些意思，再想想气是从哪里起的。",
    "help_traveler": "那位受伤的旅人已经离开情花径。多亏你伸了手。",
    "valley_gate": "方才见你到了内院门外。有事就在庄门说。",
    "take_medicine": "我把药箱交给你了，路上小心些。",
    "deliver_medicine": "你交来的药箱已经进了医棚，我才得空喘口气。",
    "read_landmark": "你来问过辨路。记得刻石，也得听着潮声。",
    "explain_path": "方才那条辨路的法子是你自己想出来的？倒有点意思。",
    "take_errand": "我托你找那张货单，交给前面的行商便好。",
    "report_errand": "那张货单多亏你找回来，我才能对上这笔账。",
}


def byte_size(text):
    return len(text.encode("utf-8"))


def bounded(text, limit):
    return byte_size(text) <= limit and "\0" not in text


def world_dialogue(turn):
    def latest(prefix):
        return next((line[len(prefix):] for line in reversed(turn.history) if line.startswith(prefix)), "")

    fact = latest("我亲历或获报的事：") or WORLD_EVENTS.get(latest("亲历事件："), "")
    message = turn.message.strip()
    words, topic = WORLD_TOPICS[turn.npc]
    if any(word in message for word in ("说错", "打错", "更正", "重说")):
        return topic if any(word in message for word in words) else "好，你重新说一遍，我听着。"
    recall = any(word in message for word in ("记得", "刚才", "上次", "还认得"))
    if recall:
        previous = next((line[len("玩家："):] for line in reversed(turn.history)
                         if line.startswith("玩家：") and line[len("玩家："):] != "你好。" and
                         not any(word in line for word in ("记得", "刚才", "上次", "还认得"))), "")
        if previous:
            return "记得。你方才跟我说过：「" + previous + "」"
        if fact:
            return fact
        return "还是头一回见你。这位小友是山下的孩童？" if turn.quest_state == "当地孩童" else "咱们还没说过几句话。你是来做什么的？"
    if fact and any(word in message for word in ("卖过", "来过", "送过", "听说", "孙婆婆")):
        return fact
    if any(word in message for word in words):
        return topic
    if any(word in message for word in ("谢谢", "多谢", "告辞")):
        return "好，路上当心。" if turn.npc != "keeper" else "嗯。门外石板滑。"
    if message.rstrip("。！!？?") not in ("你好", "您好", "你们好"):
        if message.rstrip("。！!？?") in ("在吗", "听得见吗"):
            return "听得见。你接着说。"
        return "这句我没听明白。你想问" + "、".join(words[:2]) + "，还是另有事？"
    if turn.npc == "valley_guest" and "亲历事件：help_traveler" in turn.history:
        return "多亏你扶我离开情花径。"
    if fact:
        return fact
    if turn.npc in JOURNEY_NPCS:
        if turn.quest_state == "当地孩童" and turn.npc in {"hong", "ouyang", "guo", "huang"}:
            return "小友，来这里可有同伴？"
        return JOURNEY_NPCS[turn.npc][1]
    greetings = {
        "instructor": "过儿，今日晨课你有何疑问？",
        "senior": "你来得正好，我正练到起手那一剑。",
        "disciple": "练武场空着。你想观招，还是下场走两式？",
        "keeper": "过儿，过来坐。你有话要说？",
        "sun": "石阶还湿，慢些走。"
    }
    if turn.quest_state == "当地孩童" and turn.npc in {"keeper", "instructor"}:
        return "孩子，一个人上山来的？"
    return greetings[turn.npc]


def decide(turn):
    if turn.npc == "probe":
        return {"reply": "山门通信正常。"}

    if turn.quest_state in ("少年杨过", "当地孩童"):
        return {"reply": world_dialogue(turn)}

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

    with futures.ThreadPoolExecutor(max_workers=32) as workers:
        server = grpc.server(workers, maximum_concurrent_rpcs=64, options=(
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
