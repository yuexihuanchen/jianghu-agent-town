extends RefCounted
## Five-chapter story progression, soft route locks, scene intros, quest beacons, portraits and quick dialogue choices.

const CHAPTER_META := {
	1: ["第一回 · 终南初醒", "全真学艺，初试重阳剑法", "你醒来时已成了全真教内院的少年杨过。先向全真教习拜师学重阳剑法，依左、右、确认式完成试练并请取古墓试帖；也可拾取木剑与明远师兄切磋。"],
	2: ["第二回 · 活死人墓", "林深古墓，初见白衣龙女", "试帖在手，可从内院南门出山，沿左侧松林山径前往活死人墓。推开石门向小龙女验帖，再研习《玉女心经》，方得玉女剑式防身。"],
	3: ["第三回 · 市集风波", "下山入市，寻单探听风声", "离墓沿驿道右行下山，繁华市街暗藏江湖动向。先帮西侧脚夫去货架寻回遗失货单并交还行商，打听四方侠客与金轮法王的行踪。"],
	4: ["第四回 · 江湖四炼", "分赴华山、绝情谷、襄阳、桃花岛", "四路已通！由市集边缘出发历练四地：华山观摩洪欧过招习掌式、绝情谷助旅人问药径、襄阳护送伤药、桃花岛辨刻石破阵。"],
	5: ["第五回 · 决战金轮", "返市集东口，迎战金轮法王", "四地历练功成！金轮法王已现身山下市集东侧。佩木剑可用玉女剑式，卸剑可用华山掌式，回市集击败金轮法王，扬名终南！"],
	6: ["全篇终 · 江湖逍遥", "击退金轮法王，天下任君行", "你力克金轮法王，终南山下威名远扬！全图所有驿道与人物已彻底敞开，可随时重访诸位前辈、打坐修习或畅所欲言。"],
}

const REGION_GOALS := [
	["huashan", "show_form", "西北「华山驿道」：观摩洪欧过招习掌式", "华山之巅 · 观招习华山掌式"],
	["jueqing_valley", "ask_herbs", "北侧「绝情谷山路」：扶伤者问药径", "绝情谷 · 救伤者问得药径"],
	["xiangyang", "deliver_medicine", "南侧「襄阳官道」：领药箱赴医棚", "襄阳城 · 护送药箱至医棚"],
	["peach_island", "explain_path", "东南「桃花岛渡口」：辨刻石见东邪", "桃花岛 · 辨刻石见黄药师"],
]

const NPC_GREETINGS := {
	"instructor": "初来终南山？走到我身边按 E 拜师，我先教你重阳剑法三式。",
	"senior": "看清招式再出剑。左起、右收、确认式，再练一遍，外功便多一分。",
	"disciple": "来练武坪切磋一番。等我收招时靠近，以 J 出招、K 格挡。",
	"keeper": "石室清静。先出示试帖，再研习《玉女心经》或上寒玉床调息。",
	"longnu": "石室清静。先出示试帖，再研习《玉女心经》或上寒玉床调息。",
	"vendor": "刚下山？喝碗热茶。西侧脚夫似乎丢了货单，不妨去问问。",
	"trail": "下了山门石阶，左往活死人墓，右往山下市街。",
	"wheel_master": "五轮相鸣！备好玉女剑式或华山掌式迎战吧。",
	"hong": "杨过，且看老叫花子与老毒物再过几招！凝神看清来去招势。",
	"ouyang": "孩儿，方才观摩了多少分气韵？上前来代演一式给义父瞧瞧。",
	"valley_guest": "少侠小心脚下，这情花径旁的花朵带刺剧毒，能扶我出去么？",
	"gongsun": "公子莫急，先照看情花径旁的伤者，我再细说绕开毒花的药径。",
	"guzhu": "庄中深处乃绝情谷私宅，外客未经通报请止步。",
	"guo": "过儿来得正好！城防医棚急缺伤药，先领了药箱送去点验吧。",
	"huang": "过儿，医棚点验清楚后，就把药箱交到我手里调度伤兵。",
	"boatman": "听潮辨岸，先记清潮声与方位，再到林口细看那方刻石。",
	"yaoshi": "你既上桃花岛来，便说说你是怎么循着刻石穿出桃林的？",
	"porter": "少侠行行好！我把货单落在东边货架旁了，前面行商正急着对账。",
	"merchant": "货单对不上账，正发愁呢。若帮我找回，我便细说江湖四路近况。",
}
const PORTRAIT_SHEETS := {
	"zhongnan": "res://art/portraits-zhongnan.png",
	"masters": "res://art/portraits-masters.png",
	"jianghu": "res://art/portraits-jianghu.png",
	"town": "res://art/portraits-town.png",
}

const PORTRAIT_MAP := {
	"player": ["zhongnan", 0, 0, "少年剑客 · 杨过"],
	"trail": ["zhongnan", 0, 0, "山门驿道 · 行旅所见"],
	"instructor": ["zhongnan", 1, 0, "全真教习 · 传授入门剑法"],
	"keeper": ["zhongnan", 0, 1, "古墓派 · 小龙女"],
	"longnu": ["zhongnan", 0, 1, "古墓派 · 小龙女"],
	"wheel_master": ["zhongnan", 1, 1, "蒙古国师 · 金轮法王"],
	"hong": ["masters", 0, 0, "北丐 · 洪七公"],
	"ouyang": ["masters", 1, 0, "西毒 · 欧阳锋"],
	"guo": ["masters", 0, 1, "襄阳守将 · 郭靖"],
	"huang": ["masters", 1, 1, "智谋女侠 · 黄蓉"],
	"yaoshi": ["jianghu", 0, 0, "东邪 · 黄药师"],
	"gongsun": ["jianghu", 1, 0, "绝情谷 · 公孙绿萼"],
	"guzhu": ["jianghu", 0, 1, "绝情谷主 · 公孙止"],
	"senior": ["jianghu", 1, 1, "全真弟子 · 清和师兄"],
	"disciple": ["jianghu", 1, 1, "全真弟子 · 明远师兄"],
	"vendor": ["town", 0, 0, "山下市街 · 茶铺掌柜"],
	"porter": ["town", 1, 0, "山下市街 · 脚夫"],
	"valley_guest": ["town", 1, 0, "绝情谷 · 受伤旅人"],
	"merchant": ["town", 0, 1, "山下市街 · 行商"],
	"boatman": ["town", 1, 1, "桃花岛 · 渡口艄公"],
}


static func completed_regions(events: Array) -> int:
	var count := 0
	for region in REGION_GOALS:
		if events.has(region[1]):
			count += 1
	return count


static func current_chapter(stage: int, growth: Dictionary, events: Array) -> int:
	if events.has("defeat_wheel_master"):
		return 6
	if stage < 3:
		return 1
	if stage < 4 or not growth.get("knows_jade", false):
		return 2
	if not events.has("report_errand"):
		return 3
	if completed_regions(events) < 4:
		return 4
	return 5


static func chapter_info(chapter: int) -> Dictionary:
	var data: Array = CHAPTER_META.get(chapter, CHAPTER_META[1])
	return {"chapter": chapter, "title": data[0], "subtitle": data[1], "summary": data[2]}


static func route_lock_reason(destination: String, stage: int, growth: Dictionary, events: Array) -> String:
	if destination == "trail" and stage < 3:
		return "第一回未完：先向全真教习请教、完成三式试练并请取试帖，再出山门。"
	if destination == "market" and (stage < 4 or not growth.get("knows_jade", false)):
		return "第二回未完：请先沿左侧松林入活死人墓，向小龙女验帖并研习《玉女心经》。"
	if destination in ["huashan", "jueqing_valley", "xiangyang", "peach_island"] and not events.has("report_errand"):
		return "第三回未完：请先在市集帮脚夫从货架寻回货单交还行商，打听四路风声。"
	return ""


static func scene_intro(scene: String, stage: int, growth: Dictionary, events: Array) -> Dictionary:
	var ch := current_chapter(stage, growth, events)
	match scene:
		"courtyard":
			return {"npc": "instructor", "text": "初来终南山？走到我身边按 E 拜师，我先教你重阳剑法三式。" if stage == 0 else "回到全真内院。可找清和师兄练剑、与明远师兄切磋，或由南门出山。"}
		"trail":
			return {"npc": "trail", "text": "下了山门石阶：左侧松林通往活死人墓，右侧驿道下山可达市街。"}
		"tomb":
			return {"npc": "keeper", "text": "松风微凉，青苔覆阶。走近厚重石门按 E 推门进入古墓内室。"}
		"tomb_room":
			return {"npc": "keeper", "text": "石室清静，寒玉床生寒。先向小龙女出示试帖，再研习《玉女心经》。" if stage < 4 else "石室清静。可在寒玉床五倍调息，或出石门下山往市街。"}
		"market":
			if ch == 5:
				return {"npc": "wheel_master", "text": "街市行人纷纷避让——金轮法王已现身市集东侧！备好剑式或掌法，迎战强敌！"}
			if ch == 3:
				return {"npc": "porter", "text": "市井喧哗。西侧脚夫正四处张望寻单，走近按 E 搭把手吧。"}
			return {"npc": "merchant", "text": "山下市街四通八达：西北华山、北绝情谷、南襄阳、东南桃花岛渡口。"}
		"huashan":
			return {"npc": "hong", "text": "雪岭云海之间，洪七公与欧阳锋正立于石台。先找洪七公观摩出招。"}
		"jueqing_valley":
			return {"npc": "gongsun", "text": "谷中溪桥映红花，情花带刺伤人。先扶路旁受伤的旅人离开花径。"}
		"xiangyang":
			return {"npc": "guo", "text": "襄阳城头战鼓隐隐。城门前郭靖与黄蓉正在筹备伤药，快上前领药箱。"}
		"peach_island":
			return {"npc": "boatman", "text": "落英缤纷，碧海潮生。先问渡口艄公潮声与刻石去向，再入桃林见黄药师。"}
	return {"npc": "trail", "text": "沿途风物历历在目。"}


static func active_target(scene: String, stage: int, growth: Dictionary, events: Array) -> Dictionary:
	var ch := current_chapter(stage, growth, events)
	match scene:
		"courtyard":
			if stage == 0:
				return {"id": "instructor", "label": "走近「师父 · 全真教习」按 E 拜师学剑", "beacon": "！"}
			if stage == 1:
				return {"id": "instructor", "label": "在师父或清和师兄旁，按「左→右→确认式」完成试练", "beacon": "！"}
			if stage == 2:
				return {"id": "instructor", "label": "走近「师父 · 全真教习」按 E 请取古墓试帖", "beacon": "！"}
			if ch == 1 or ch == 2:
				if not growth.get("has_sword", false):
					return {"id": "sword_rack", "label": "先去兵器架取木剑，也可直接由南门出山前往古墓", "beacon": "◆"}
				if not events.has("courtyard_duel"):
					return {"id": "disciple", "label": "可找明远师兄切磋（外功+5），或从南门出山赴古墓", "beacon": "◆"}
				return {"id": "gate_out", "label": "走近南侧「出全真山门」按 E 出山，左行往古墓", "beacon": "！"}
			return {"id": "gate_out", "label": "出全真山门继续江湖行程", "beacon": "◆"}
		"trail":
			if stage < 4 or not growth.get("knows_jade", false):
				return {"id": "tomb_path", "label": "左行前往「← 古墓山径」拜访小龙女", "beacon": "！"}
			if ch <= 5:
				return {"id": "market_path", "label": "右行下山前往「下山市街 →」", "beacon": "！"}
			return {"id": "", "label": "自由往返全真内院、古墓或山下市街", "beacon": ""}
		"tomb":
			if stage < 4 or not growth.get("knows_jade", false):
				return {"id": "enter_chamber", "label": "走近「推开石门」按 E 进入古墓内室", "beacon": "！"}
			return {"id": "return_path", "label": "沿「返回山门外」下山前往市街", "beacon": "！"}
		"tomb_room":
			if stage < 4:
				return {"id": "visitor", "label": "走近「小龙女」按 E 出示试帖", "beacon": "！"}
			if not growth.get("knows_jade", false):
				return {"id": "visitor", "label": "在「小龙女」旁研习《玉女心经》解锁玉女剑式", "beacon": "！"}
			return {"id": "leave_chamber", "label": "由「出石室」原路离开古墓，右行下山入市集", "beacon": "！"}
		"market":
			if ch == 5:
				return {"id": "wheel_master", "label": "第五回决战：靠近或按 E 迎战东侧的金轮法王！", "beacon": "⚔"}
			if not events.has("take_errand"):
				return {"id": "porter", "label": "走近西侧「脚夫」按 E 接下寻货单委托", "beacon": "！"}
			if not events.has("find_manifest"):
				return {"id": "find_manifest", "label": "前往「翻查货架」按 E 找回货单", "beacon": "！"}
			if not events.has("report_errand"):
				return {"id": "merchant", "label": "走近「行商」按 E 交还货单，开启江湖四路", "beacon": "！"}
			if ch == 4:
				for region in REGION_GOALS:
					if not events.has(region[1]):
						return {"id": region[0], "label": "第四回未完 · 前往" + region[2], "beacon": "！"}
			return {"id": "", "label": "全篇主线已通，市街与四方胜地任君游历", "beacon": ""}
		"huashan":
			if not events.has("watch_duel"):
				return {"id": "hong", "label": "走近「洪七公」按 E 观摩前辈出招", "beacon": "！"}
			if not events.has("show_form"):
				return {"id": "ouyang", "label": "走近「欧阳锋」按 E 代演一式习得华山掌式", "beacon": "！"}
			return {"id": "return_market", "label": "华山历练已成！由「回市集」返程", "beacon": "！"}
		"jueqing_valley":
			if not events.has("help_traveler"):
				return {"id": "valley_guest", "label": "走近「受伤的旅人」按 E 扶他离开情花径", "beacon": "！"}
			if not events.has("ask_herbs"):
				return {"id": "gongsun", "label": "走近「公孙绿萼」按 E 询问避花药径", "beacon": "！"}
			if not events.has("valley_gate"):
				return {"id": "valley_gate", "label": "走近「内院外 · 药径」按 E 验证绕行", "beacon": "◆"}
			return {"id": "return_market", "label": "绝情谷历练已成！由「回市集」返程", "beacon": "！"}
		"xiangyang":
			if not events.has("take_medicine"):
				return {"id": "guo", "label": "走近「郭靖」按 E 领药箱", "beacon": "！"}
			if not events.has("inspect_medicine"):
				return {"id": "inspect_medicine", "label": "前往「医棚点验」按 E 核对伤药", "beacon": "！"}
			if not events.has("deliver_medicine"):
				return {"id": "huang", "label": "走近「黄蓉」按 E 交付药箱", "beacon": "！"}
			return {"id": "return_market", "label": "襄阳助阵已成！由「回市集」返程", "beacon": "！"}
		"peach_island":
			if not events.has("read_landmark"):
				return {"id": "boatman", "label": "走近「艄公」按 E 问路并记下地标", "beacon": "！"}
			if not events.has("read_stele"):
				return {"id": "read_stele", "label": "前往「查看刻石」按 E 辨认岔路", "beacon": "！"}
			if not events.has("explain_path"):
				return {"id": "yaoshi", "label": "走近「黄药师」按 E 说明穿林之法", "beacon": "！"}
			return {"id": "return_market", "label": "桃花岛历练已成！由「回市集」返程", "beacon": "！"}
	return {"id": "", "label": "自由探索终南江湖", "beacon": ""}


static func journal_tasks(scene: String, stage: int, growth: Dictionary, events: Array, duel_complete: bool) -> Array:
	var ch := current_chapter(stage, growth, events)
	if scene in ["huashan", "jueqing_valley", "xiangyang", "peach_island"]:
		match scene:
			"huashan":
				return [
					_step("向洪七公观摩出招", events.has("watch_duel"), not events.has("watch_duel")),
					_step("向欧阳锋代演习得华山掌式", events.has("show_form"), events.has("watch_duel") and not events.has("show_form")),
					_step("返回山下市街", false, events.has("show_form")),
				]
			"jueqing_valley":
				return [
					_step("扶受伤旅人离开情花径", events.has("help_traveler"), not events.has("help_traveler")),
					_step("向公孙绿萼询问避花药径", events.has("ask_herbs"), events.has("help_traveler") and not events.has("ask_herbs")),
					_step("循药径绕过内院外（可选）", events.has("valley_gate"), events.has("ask_herbs") and not events.has("valley_gate")),
				]
			"xiangyang":
				return [
					_step("向郭靖领取伤药箱", events.has("take_medicine"), not events.has("take_medicine")),
					_step("到医棚点验核对药箱", events.has("inspect_medicine"), events.has("take_medicine") and not events.has("inspect_medicine")),
					_step("将药箱交付黄蓉", events.has("deliver_medicine"), events.has("inspect_medicine") and not events.has("deliver_medicine")),
				]
			"peach_island":
				return [
					_step("向渡口艄公问潮声地标", events.has("read_landmark"), not events.has("read_landmark")),
					_step("查看林口刻石辨岔路", events.has("read_stele"), events.has("read_landmark") and not events.has("read_stele")),
					_step("向黄药师说明穿林之法", events.has("explain_path"), events.has("read_stele") and not events.has("explain_path")),
				]

	match ch:
		1:
			return [
				_step("拜师学重阳剑法", stage >= 1, stage == 0),
				_step("完成「左→右→确认式」试练", stage >= 2, stage == 1),
				_step("向师父请取古墓试帖", stage >= 3, stage == 2),
				_step("兵器架取木剑 / 与明远师兄切磋（可选）", duel_complete or events.has("courtyard_duel"), false),
			]
		2:
			return [
				_step("出全真南门，左行入活死人墓", stage >= 4 or scene in ["tomb", "tomb_room"], scene == "courtyard" or scene == "trail"),
				_step("推开石门，向小龙女验帖", stage >= 4, stage == 3 and scene in ["tomb", "tomb_room"]),
				_step("研习《玉女心经》解锁玉女剑式", growth.get("knows_jade", false), stage >= 4 and not growth.get("knows_jade", false)),
			]
		3:
			return [
				_step("出古墓沿驿道右行下山至市集", scene == "market" or events.has("take_errand"), scene != "market" and not events.has("take_errand")),
				_step("向脚夫接下寻找货单委托", events.has("take_errand"), scene == "market" and not events.has("take_errand")),
				_step("翻查货架找回遗失货单", events.has("find_manifest"), events.has("take_errand") and not events.has("find_manifest")),
				_step("交还行商打听四路风声", events.has("report_errand"), events.has("find_manifest") and not events.has("report_errand")),
			]
		4:
			var steps: Array = []
			var found_current := false
			for region in REGION_GOALS:
				var done := events.has(region[1])
				var current := not done and not found_current
				if current:
					found_current = true
				steps.append(_step(region[3], done, current))
			return steps
		5:
			return [
				_step("佩木剑用玉女剑式 / 空手用华山掌式", growth.get("knows_jade", false) or growth.get("knows_huashan", false), false),
				_step("返回山下市街，东侧迎战金轮法王", scene == "market", scene != "market"),
				_step("击败金轮法王，扬名终南山下", events.has("defeat_wheel_master"), scene == "market"),
			]
		_:
			return [
				_step("全真拜师请帖 · 已成", stage >= 3, false),
				_step("古墓玉女心经 · 已成", growth.get("knows_jade", false), false),
				_step("四方历练见闻 · 4/4 已成", completed_regions(events) >= 4, false),
				_step("金轮法王决战 · 大胜", events.has("defeat_wheel_master"), false),
			]


static func _step(label_text: String, done: bool, current: bool) -> Dictionary:
	return {"text": label_text, "state": "done" if done else ("current" if current else "pending")}


static func choices_for(npc: String, scene: String, stage: int, growth: Dictionary, events: Array) -> Array:
	var list: Array = []
	match npc:
		"instructor":
			if stage == 0:
				list.append({"label": "拜师学重阳剑法", "kind": "action", "op": "learn", "args": {}, "primary": true})
			elif stage == 2:
				list.append({"label": "向师父请取试帖", "kind": "tool", "op": "request_trial_token", "args": {"text": "请给我试帖。"}, "primary": true})
			list.append({"label": "询问剑法要诀", "kind": "chat", "text": "师父，重阳剑法怎么练？", "primary": false})
			list.append({"label": "打听古墓与下山", "kind": "chat", "text": "师父，什么时候可以去古墓和下山？", "primary": false})
		"senior":
			list.append({"label": "重温三式剑诀", "kind": "local_tip", "text": "重阳剑法次序为：先「左」，再「右」，最后「确认式」提交。", "primary": false})
		"disciple":
			list.append({"label": "与明远师兄切磋", "kind": "duel", "op": "courtyard_duel", "args": {}, "primary": true})
		"keeper", "longnu":
			if stage == 3 and scene == "tomb_room":
				list.append({"label": "出示试帖", "kind": "action", "op": "verify_permit", "args": {}, "primary": true})
			elif not growth.get("knows_jade", false) and scene == "tomb_room":
				list.append({"label": "研习《玉女心经》", "kind": "action", "op": "study_manual", "args": {}, "primary": true})
			if scene == "tomb_room":
				list.append({"label": "寒玉床调息" if not growth.get("meditating", false) else "起身停息", "kind": "action", "op": "meditate_toggle", "args": {}, "primary": false})
			list.append({"label": "请教玉女心经", "kind": "chat", "text": "姑姑，这玉女心经有何奥妙？", "primary": false})
		"porter":
			if not events.has("take_errand"):
				list.append({"label": "接下寻货单委托", "kind": "action", "op": "journey", "args": {"event": "take_errand"}, "primary": true})
			list.append({"label": "货单落在哪里了？", "kind": "chat", "text": "脚夫大哥，货单大概落在哪里？", "primary": false})
		"merchant":
			if events.has("find_manifest") and not events.has("report_errand"):
				list.append({"label": "交还货单并探听消息", "kind": "action", "op": "journey", "args": {"event": "report_errand"}, "primary": true})
			list.append({"label": "打听四方江湖去向", "kind": "chat", "text": "掌柜走南闯北，这四周有哪些去处？", "primary": false})
		"hong":
			if not events.has("watch_duel"):
				list.append({"label": "观摩前辈出招", "kind": "action", "op": "journey", "args": {"event": "watch_duel"}, "primary": true})
			list.append({"label": "请教降龙掌劲", "kind": "chat", "text": "前辈，您这路掌法有何诀窍？", "primary": false})
		"ouyang":
			if events.has("watch_duel") and not events.has("show_form"):
				list.append({"label": "代演方才看到的一式", "kind": "action", "op": "journey", "args": {"event": "show_form"}, "primary": true})
			list.append({"label": "唤一声义父请教武功", "kind": "chat", "text": "义父，孩儿刚才那一式运劲对吗？", "primary": false})
		"valley_guest":
			if not events.has("help_traveler"):
				list.append({"label": "扶旅人离开情花径", "kind": "action", "op": "journey", "args": {"event": "help_traveler"}, "primary": true})
			list.append({"label": "询问情花伤势", "kind": "chat", "text": "老丈，这情花怎么这么毒？", "primary": false})
		"gongsun":
			if events.has("help_traveler") and not events.has("ask_herbs"):
				list.append({"label": "询问绕开情花的药径", "kind": "action", "op": "journey", "args": {"event": "ask_herbs"}, "primary": true})
			list.append({"label": "打听谷中药径与庄主", "kind": "chat", "text": "绿萼姑娘，这药径往哪里走？", "primary": false})
		"guzhu":
			list.append({"label": "询问内院规矩", "kind": "chat", "text": "公孙庄主，在下拜访绝情谷，可有讲究？", "primary": false})
		"guo":
			if not events.has("take_medicine"):
				list.append({"label": "领取伤药箱", "kind": "action", "op": "journey", "args": {"event": "take_medicine"}, "primary": true})
			list.append({"label": "询问襄阳防务", "kind": "chat", "text": "郭伯伯，襄阳医棚还缺什么？", "primary": false})
		"huang":
			if events.has("inspect_medicine") and not events.has("deliver_medicine"):
				list.append({"label": "将药箱交付黄蓉", "kind": "action", "op": "journey", "args": {"event": "deliver_medicine"}, "primary": true})
			list.append({"label": "打听金轮法王动向", "kind": "chat", "text": "郭伯母，最近江湖可听见金轮法王的消息？", "primary": false})
		"boatman":
			if not events.has("read_landmark"):
				list.append({"label": "问路并记下潮声地标", "kind": "action", "op": "journey", "args": {"event": "read_landmark"}, "primary": true})
			list.append({"label": "询问桃林迷阵走法", "kind": "chat", "text": "老人家，桃林里头的刻石怎么看？", "primary": false})
		"yaoshi":
			if events.has("read_stele") and not events.has("explain_path"):
				list.append({"label": "说明循刻石穿林之法", "kind": "action", "op": "journey", "args": {"event": "explain_path"}, "primary": true})
			list.append({"label": "请教桃花阵理", "kind": "chat", "text": "黄岛主，这桃花阵真是暗合五行潮汐吗？", "primary": false})
		"wheel_master":
			list.append({"label": "迎战金轮法王", "kind": "duel", "op": "wheel_master", "args": {}, "primary": true})
		"vendor":
			list.append({"label": "在茶铺歇脚喝茶", "kind": "action", "op": "vendor_tea", "args": {}, "primary": false})
	return list


static func portrait_spec(npc: String) -> Dictionary:
	var raw: Array = PORTRAIT_MAP.get(npc, PORTRAIT_MAP["player"])
	return {"sheet": PORTRAIT_SHEETS[raw[0]], "col": int(raw[1]), "row": int(raw[2]), "title": raw[3]}
const SHARED_CHAPTERS := [
	["终南初醒", "在全真庭院找清和师兄学剑。也可以先出山，沿药圃小径探索。"],
	["活死人墓", "去古墓石室研读《玉女心经》，也可从断肠崖潜往谷底石屋。"],
	["市集风波", "帮脚夫找到夹在货箱边的货单，再到行商处交还。"],
	["江湖四炼", "四地历练已完成 %d/4。可以登华山、访绝情谷、送药至襄阳或渡海去桃花岛。"],
	["江湖逍遥", "四地历练已完成。可去襄阳协防，或者循雕踪寻找剑冢和练剑溪谷。"],
]

static func shared_chapter_info(chapter: int, trials: int) -> Array:
	var entry: Array = SHARED_CHAPTERS[chapter-1]
	return [entry[0], entry[1] % trials if chapter==4 else entry[1]]
