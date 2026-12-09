extends Node2D

const Connection = preload("res://game_connection.gd")
const PLACES := {"courtyard":"全真教 · 晨课庭院", "trail":"终南山 · 山路药圃", "market":"山下市集 · 百草铺","tomb":"终南山 · 活死人墓","tomb_room":"活死人墓 · 石室"}
const HOUSEHOLDS := ["林家","陈家","沈家","陆家"]
var wire := Connection.new()
var state := {}
var drawn_tiles := {}
var target_tiles := {}
var crowd_offsets := {}
var drawn_offsets := {}
var profile := ""
var busy := false
var status := Label.new()
var story := Label.new()
const Actor = preload("res://courtyard_actor.gd")
const CharacterCard = preload("res://character_card.gd")
const TrailArt = preload("res://trail_art.gd")
const Journeys = preload("res://journeys.gd")
const Story = preload("res://story.gd")
const SHARED_RESIDENT_POINTS := {"hong":Vector2(445,389), "ouyang":Vector2(667,404),
	"valley_guest":Vector2(418,460), "guzhu":Vector2(512,335), "boatman":Vector2(433,425),
	"yaoshi":Vector2(704,405)}
const ExpansionArt = preload("res://expansion_art.gd")
const EXPANSION := {
	"heartbreak_cliff":"绝情谷 · 断肠崖", "cliff_pool":"断肠崖 · 深潭水洞", "hidden_vale":"绝情谷底 · 玉蜂石屋",
	"eagle_forest":"襄阳城外 · 深林", "sword_tomb":"山中绝壁 · 剑冢", "eagle_stream":"山中 · 练剑溪谷",
	"city_wall":"襄阳 · 城墙"
}
const MAPS := {
	"courtyard": preload("res://art/quanzhen-courtyard.png"),
	"trail": preload("res://art/zhongnan-trail.png"),
	"market": preload("res://art/zhongnan-market.png"),
	"tomb": preload("res://art/zhongnan-tomb.png"),
	"tomb_room": preload("res://art/tomb-chamber.png"),
	"village_lane": preload("res://art/village-lane.png"),
	"home_yard": preload("res://art/village-courtyard.png"),
	"home_room": preload("res://art/village-interior.png"),
}
const ROUTES := {
	"courtyard": [Vector2(438,410),Vector2(540,438),Vector2(624,500),Vector2(735,525),Vector2(870,553),Vector2(770,650),Vector2(720,762)],
	"trail": [Vector2(248,615),Vector2(370,554),Vector2(465,590),Vector2(565,610),Vector2(700,590),Vector2(720,300),Vector2(1218,570)],
	"market": [Vector2(180,720),Vector2(180,530),Vector2(595,579),Vector2(810,573),Vector2(420,468),Vector2(754,743),Vector2(1260,733)],
	"huashan": [Vector2(338,694),Vector2(470,607),Vector2(641,525),Vector2(784,546),Vector2(960,546),Vector2(1020,592),Vector2(1120,645)],
	"jueqing_valley": [Vector2(338,694),Vector2(495,650),Vector2(602,621),Vector2(747,500),Vector2(973,548),Vector2(1129,621),Vector2(1238,680)],
	"xiangyang": [Vector2(338,694),Vector2(493,652),Vector2(612,545),Vector2(793,663),Vector2(996,548),Vector2(1100,619),Vector2(1240,660)],
	"peach_island": [Vector2(338,694),Vector2(475,634),Vector2(623,574),Vector2(808,634),Vector2(1013,546),Vector2(1145,600),Vector2(1250,656)],
	"tomb": [Vector2(425,704),Vector2(475,662),Vector2(530,624),Vector2(595,589),Vector2(672,560),Vector2(748,547),Vector2(815,525)],
	"tomb_room": [Vector2(450,704),Vector2(525,645),Vector2(650,602),Vector2(790,522),Vector2(880,510),Vector2(956,539),Vector2(1040,585)],
	"village_lane": [Vector2(85,487),Vector2(354,520),Vector2(622,520),Vector2(754,551),Vector2(926,520),Vector2(1180,520),Vector2(1295,561)],
	"home_yard": [Vector2(215,700),Vector2(335,672),Vector2(428,640),Vector2(585,620),Vector2(705,595),Vector2(766,541),Vector2(809,480)],
	"home_room": [Vector2(125,753),Vector2(279,601),Vector2(343,475),Vector2(507,490),Vector2(675,517),Vector2(912,536),Vector2(1135,553)],
	"heartbreak_cliff": [Vector2(245,800),Vector2(432,762),Vector2(595,708),Vector2(739,654),Vector2(874,592),Vector2(798,505),Vector2(977,487)],
	"cliff_pool": [Vector2(199,787),Vector2(390,748),Vector2(595,713),Vector2(784,653),Vector2(990,561),Vector2(1167,585),Vector2(1280,539)],
	"hidden_vale": [Vector2(212,755),Vector2(416,728),Vector2(630,693),Vector2(829,660),Vector2(1064,570),Vector2(1119,608),Vector2(1173,621)],
	"eagle_forest": [Vector2(235,836),Vector2(400,795),Vector2(591,740),Vector2(759,695),Vector2(638,647),Vector2(941,561),Vector2(1163,480)],
	"sword_tomb": [Vector2(278,827),Vector2(452,782),Vector2(598,729),Vector2(748,656),Vector2(972,506),Vector2(1086,590),Vector2(1229,634)],
	"eagle_stream": [Vector2(242,831),Vector2(405,778),Vector2(575,722),Vector2(706,661),Vector2(825,737),Vector2(975,771),Vector2(1164,746)],
	"city_wall": [Vector2(237,757),Vector2(434,748),Vector2(619,707),Vector2(809,666),Vector2(1002,624),Vector2(1150,574),Vector2(1285,533)],
}
const INTERACTIONS := {
	"courtyard": {0:[["recite","背口诀"],["talk:instructor","和赵志敬交谈"]],
		2:[["watch","观招"],["learn","向师兄学剑"],["talk:senior","和清和师兄交谈"]],
		4:[["talk:disciple","和明远师兄交谈"],["spar","切磋"],["give","送药"]],6:[["trail","出山门"]]},
	"trail": {0:[["tomb","循林径去古墓"]],2:[["pick","采药"]],4:[["risk","探险坡"]],5:[["courtyard","回全真教"]],6:[["market","下山"]]},
	"market": {0:[["village_lane","进民居小巷"],["trail","回山路"]],1:[["huashan","驿站 · 华山"]],2:[["journey:take_errand","听脚夫说"],["talk:porter","问候脚夫"]],
		3:[["sell","售药"],["talk:merchant","问候行商"],["journey:find_manifest","找货单"],["journey:report_errand","交还货单"],["talk:tea_keeper","问候茶铺掌柜"],["talk:wheel_master","会见金轮法王"]],
		4:[["jueqing_valley","谷道 · 绝情谷"]],5:[["xiangyang","官道 · 襄阳"]],6:[["peach_island","渡口 · 桃花岛"]]},
	"huashan": {0:[["market","回市集"]],2:[["journey:watch_duel","观洪七公出招"],["talk:hong","问候洪七公"]],4:[["journey:show_form","代演一式"],["talk:ouyang","问候欧阳锋"]]},
	"jueqing_valley": {0:[["market","回市集"]],2:[["journey:help_traveler","扶起伤者"],["talk:valley_guest","问候伤者"]],
		3:[["journey:valley_gate","问庄门"],["talk:guzhu","问候公孙止"]],4:[["journey:ask_herbs","问情花药径"]],6:[["heartbreak_cliff","登断肠崖"]]},
	"xiangyang": {0:[["market","回市集"]],2:[["journey:take_medicine","领药箱"]],
		3:[["journey:inspect_medicine","医棚点验"]],4:[["journey:deliver_medicine","交付药箱"]],
		5:[["city_wall","登襄阳城墙"]],6:[["eagle_forest","出城往深林"]]},
	"peach_island": {0:[["market","回市集"]],2:[["journey:read_landmark","向艄公问路"],["talk:boatman","问候艄公"]],
		3:[["journey:read_stele","查看刻石"]],4:[["journey:explain_path","说出辨路法"],["talk:yaoshi","问候黄药师"]]},
	"tomb": {0:[["trail","回山路"]],4:[["find_sun","查看墓外动静"]],6:[["tomb_room","进入石室"]]},
	"tomb_room": {0:[["tomb","离开石室"]],4:[["rest","寒玉床调息"],["study_jade","读《玉女心经》"]]},
	"heartbreak_cliff": {0:[["jueqing_valley","沿石径回绝情谷"]],5:[["cliff_pool","跃入崖底深潭"]]},
	"cliff_pool": {0:[["heartbreak_cliff","沿岩缝攀回崖顶"]],4:[["hidden_vale","潜过水洞"]]},
	"hidden_vale": {0:[["cliff_pool","由水洞返回"]],4:[["study_jade","读石屋里的《玉女心经》"]]},
	"eagle_forest": {0:[["xiangyang","回襄阳"]],3:[["watch_eagle","察看雕踪"]],
		4:[["eagle_stream","循水声入溪谷"]],6:[["sword_tomb","登绝壁石台"]]},
	"sword_tomb": {0:[["eagle_forest","沿来路下山"]],4:[["read_grave","察看剑冢"]]},
	"eagle_stream": {0:[["eagle_forest","回深林"]],3:[["study_heavy","入溪练重剑"]]},
	"city_wall": {0:[["xiangyang","下城墙"]],2:[],3:[],4:[],5:[]},
	"village_lane": {0:[["market","回市集"]],1:[["home_yard_1","进林家院子"]],2:[["home_yard_2","进陈家院子"]],
		4:[["home_yard_3","进沈家院子"]],5:[["home_yard_4","进陆家院子"]]},
}
var selection := 0
var actor_nodes := {}
var story_timer := Timer.new()
var dialogue_root := Node2D.new()
var dialogue_panel := PanelContainer.new()
var dialogue_speaker := Label.new()
var dialogue_scroll := ScrollContainer.new()
var dialogue_hint := Label.new()
var dialogue_composer := HBoxContainer.new()
var dialogue_input := LineEdit.new()
var dialogue_send := Button.new()
var reading_dialogue := false
var speaking_with := ""
var speaker_role := ""
var waiting_for_reply := false
var submitting_dialogue := false
var conversation_id := 0
var retry_id := ""
var retry_text := ""
var reacting_actor := ""
var reaction_until := 0
var character_card := CharacterCard.new()
var chapter_title := Label.new()
var poll := Timer.new()
var alias := LineEdit.new()
var background: Texture2D = MAPS["courtyard"]
var background_scene := "courtyard"

func scene_route(scene: String) -> Array:
	return ROUTES[visual_scene(scene)]

func _ready() -> void:
	get_window().title = "终南山 · 江湖轮回"
	get_viewport().size_changed.connect(fit_stage)
	fit_stage()
	add_child(wire)
	wire.event_received.connect(_on_wire_event)
	if "--verify-peer" in OS.get_cmdline_user_args(): print("peer test ready")
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--port="): wire.port = int(arg.trim_prefix("--port="))
		if arg.begins_with("--host="): wire.host = arg.trim_prefix("--host=")
		if arg.begins_with("--profile="): profile = arg.trim_prefix("--profile=")
	if FileAccess.file_exists(profile):
		wire.profile_token = FileAccess.get_file_as_string(profile).strip_edges()
	chapter_title.position = Vector2(28,20)
	chapter_title.add_theme_font_size_override("font_size",28)
	add_child(chapter_title)
	status.position = Vector2(880,24)
	status.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	status.size.x = 520
	status.add_theme_font_size_override("font_size",20)
	add_child(status)
	setup_dialogue()
	add_child(character_card)
	character_card.layout.scale = scale
	alias.position = Vector2(515,700)
	alias.size.x = 410
	alias.placeholder_text = "江湖化名（回车保存）"
	alias.z_index = 902
	add_child(alias)
	alias.hide()
	alias.text_submitted.connect(rename_actor)
	add_child(poll)
	poll.wait_time = 1
	poll.timeout.connect(refresh)
	if "--verify-peer" in OS.get_cmdline_user_args():
		await verify_coop()
	else:
		poll.start()
		refresh()

func verify_coop() -> void:
	await act("look")
	var first := "--first" in OS.get_cmdline_user_args()
	var other := "同游乙" if first else "同游甲"
	await rename_actor("同游甲" if first else "同游乙")
	if first:
		await verify_key(KEY_F3)
		if not reading_dialogue or not dialogue_speaker.text.contains("终南初醒"):
			get_tree().quit(1)
			return
		await verify_key(KEY_ESCAPE)
		await verify_walk_to(4)
		await verify_key(KEY_E)
		if not reading_dialogue or speaking_with != "disciple" or not story.text.contains("练武场"):
			push_error("Disciple dialogue did not open: "+story.text)
			get_tree().quit(1)
			return
		await verify_key(KEY_E)
		if not reading_dialogue:
			get_tree().quit(1)
			return
		await verify_key(KEY_ESCAPE)
		print("PASS: E opens disciple dialogue without closing it or exiting the game")
	for _step in range(6-int(state.get("tile",6))):
		await verify_key(KEY_RIGHT)
	await verify_key(KEY_E)
	if state.get("scene") != "trail":
		get_tree().quit(1)
		return
	var limit := Time.get_ticks_msec()+12000
	while Time.get_ticks_msec()<limit:
		await act("look")
		for peer in state.get("peers",[]):
			if peer.name==other and state.scene=="trail":
				var peer_key := "peer_%d" % int(peer.id)
				if crowd_offsets[peer_key] == crowd_offsets["self"]:
					get_tree().quit(1)
					return
				await get_tree().create_timer(1.0).timeout
				await verify_key(KEY_E)
				await act("look")
				if state.ripe:
					get_tree().quit(1)
					return
				print("PASS: peer ",other," on trail; herbs=",int(state.herbs))
				if first and not await verify_journeys():
					get_tree().quit(1)
					return
				if first and not await verify_expansion():
					get_tree().quit(1)
					return
				if first and not await verify_village():
					get_tree().quit(1)
					return
				get_tree().quit()
				return
		await get_tree().create_timer(0.1).timeout
	get_tree().quit(1)

func verify_key(key: Key) -> void:
	var event := InputEventKey.new()
	event.keycode = key
	event.pressed = true
	_unhandled_key_input(event)
	while busy:
		await get_tree().process_frame

func verify_walk_to(tile: int) -> void:
	var steps := tile-int(state.tile)
	for _step in absi(steps):
		await verify_key(KEY_RIGHT if steps > 0 else KEY_LEFT)

func verify_dialogue_key(key: Key, unicode_value := 0) -> void:
	var event := InputEventKey.new()
	event.keycode = key
	event.physical_keycode = key
	event.unicode = unicode_value
	event.pressed = true
	Input.parse_input_event(event)
	await get_tree().process_frame
	while busy:
		await get_tree().process_frame

func verify_journeys() -> bool:
	await verify_walk_to(6)
	await verify_key(KEY_E)
	if state.scene != "market": return false
	var stops := {1:["huashan","hong"],4:["jueqing_valley","gongsun"],
		5:["xiangyang","guo"],6:["peach_island","yaoshi"]}
	for tile in stops:
		await verify_walk_to(tile)
		await verify_key(KEY_E)
		await get_tree().create_timer(0.1).timeout
		if state.scene != stops[tile][0] or not actor_nodes.has(stops[tile][1]): return false
		await verify_walk_to(0)
		await verify_key(KEY_E)
		if state.scene != "market": return false
	print("PASS: four journey routes and resident actors")
	return true

func verify_expansion() -> bool:
	var stops := [
		[4,"jueqing_valley"],[6,"heartbreak_cliff"],[5,"cliff_pool"],[4,"hidden_vale"],
		[0,"cliff_pool"],[0,"heartbreak_cliff"],[0,"jueqing_valley"],[0,"market"],
		[5,"xiangyang"],[6,"eagle_forest"],[6,"sword_tomb"]
	]
	for stop in stops:
		await verify_walk_to(stop[0])
		await verify_key(KEY_E)
		if state.scene != stop[1]:
			push_error("Expansion route did not arrive at "+str(stop[1]))
			return false
		if EXPANSION.has(state.scene) and (not background is AtlasTexture or
				background.atlas != ExpansionArt.TILES[state.scene][0]):
			push_error("Expansion artwork did not load for "+str(stop[1]))
			return false
	await verify_walk_to(4)
	await verify_key(KEY_DOWN)
	await verify_key(KEY_E)
	if not story.text.contains("拾起了玄铁重剑"): return false
	await verify_walk_to(0)
	await verify_key(KEY_E)
	if state.scene!="eagle_forest": return false
	await verify_walk_to(0)
	await verify_key(KEY_E)
	if state.scene!="xiangyang": return false
	await verify_walk_to(5)
	await verify_key(KEY_E)
	await get_tree().process_frame
	if state.scene!="city_wall" or not actor_nodes.has("yelv"): return false
	var defender = actor_nodes["yelv"]
	if not defender.portrait_contains(defender.position+Vector2(0,-45)): return false
	character_card.show_person("yelv",CharacterCard.PEOPLE["yelv"])
	if character_card.portrait.texture.atlas != Actor.EXPANSION_PORTRAITS: return false
	character_card.hide()
	if Actor.portrait_for("eagle").atlas != Actor.EXPANSION_PORTRAITS: return false
	await verify_walk_to(3)
	await verify_key(KEY_E)
	if int(state.siege.aid)!=1: return false
	await verify_walk_to(0)
	await verify_key(KEY_E)
	await verify_walk_to(0)
	await verify_key(KEY_E)
	if state.scene!="market": return false
	var live_state := state
	for rescue in ["wounded","saved","lost"]:
		state = {"scene":"tomb","tile":4,"rescue":rescue,"rescue_seconds":90,
			"weapons":[{"id":"heavy","name":"玄铁重剑","carried":false}]}
		if not local_actions().any(func(action: Array) -> bool: return action[0]=="weapon:take:heavy"):
			push_error("Weapon was hidden at the tomb rescue tile: "+rescue)
			state = live_state
			return false
	state = live_state
	print("PASS: cliff, water cave, sword tomb and Xiangyang actions through the client")
	return true

func verify_village() -> bool:
	await verify_walk_to(3)
	await get_tree().process_frame
	var seller = actor_nodes.get("merchant")
	if seller == null: return false
	var click := InputEventMouseButton.new()
	click.button_index = MOUSE_BUTTON_LEFT
	click.pressed = true
	click.position = get_global_transform_with_canvas() * (seller.position + Vector2(0,-45))
	_unhandled_input(click)
	if not character_card.visible or character_card.card_name.text != "行商": return false
	if character_card.portrait.texture == null or character_card.strength.text != "平民": return false
	await verify_key(KEY_RIGHT)
	if int(state.tile) != 3: return false
	await verify_key(KEY_ESCAPE)
	if character_card.visible: return false
	await verify_key(KEY_DOWN)
	await verify_key(KEY_E)
	if not reading_dialogue or not dialogue_panel.visible or story.text.is_empty(): return false
	if not dialogue_root.get_parent() is CanvasLayer or not story_timer.is_stopped(): return false
	if speaking_with != "merchant" or actor_nodes["merchant"].action != "talk":
		await get_tree().process_frame
		if speaking_with != "merchant" or actor_nodes["merchant"].action != "talk": return false
	await verify_key(KEY_T)
	if not dialogue_input.has_focus() or not dialogue_input.is_editing(): return false
	await verify_dialogue_key(KEY_ENTER)
	if not dialogue_hint.text.contains("先写") or not dialogue_input.is_editing(): return false
	await verify_dialogue_key(KEY_A,0x836f)
	if dialogue_input.text!="药":
		push_error("The dialogue editor did not accept a typed character")
		return false
	dialogue_input.text = "问".repeat(81)
	await verify_dialogue_key(KEY_ENTER)
	if not dialogue_hint.text.contains("太长") or dialogue_input.text.length()!=81: return false
	dialogue_input.text = "你收什么药？"
	await verify_dialogue_key(KEY_ENTER)
	if not story.text.contains("你收什么药？") or not story.text.contains("成色"):
		push_error("Enter did not submit the question: "+story.text)
		return false
	if not dialogue_input.is_editing() or not dialogue_input.text.is_empty(): return false
	dialogue_input.text = "你记得我刚才问什么吗？"
	await verify_dialogue_key(KEY_ENTER)
	if not story.text.contains("你收什么药？"): return false
	dialogue_input.text = "abc123"
	await verify_dialogue_key(KEY_KP_ENTER)
	if not story.text.contains("没听明白"): return false
	dialogue_input.text = "刚才说错了，我是想问卖药。"
	dialogue_send.pressed.emit()
	while busy:
		await get_tree().process_frame
	if not story.text.contains("成色"): return false
	var listener := TCPServer.new()
	if listener.listen(0,"127.0.0.1") != OK: return false
	var game_port := wire.port
	wire.port = listener.get_local_port()
	listener.stop()
	wire.close()
	dialogue_input.text = "能看一下草药吗？"
	await verify_dialogue_key(KEY_ENTER)
	if not dialogue_hint.text.contains("未收到") or dialogue_input.text!="能看一下草药吗？": return false
	wire.port = game_port
	await verify_dialogue_key(KEY_ENTER)
	if not story.text.contains("成色") or not dialogue_input.text.is_empty(): return false
	dialogue_input.text = "还没送出的草稿"
	await verify_dialogue_key(KEY_ESCAPE)
	if not reading_dialogue or dialogue_composer.visible: return false
	await verify_key(KEY_T)
	if not dialogue_input.has_focus() or dialogue_input.text!="还没送出的草稿": return false
	await verify_dialogue_key(KEY_ESCAPE)
	print("PASS: NPC reaction, typed question and remembered follow-up")
	say("窗外茶烟飘过，且听我慢慢说。".repeat(80),"行商")
	await get_tree().create_timer(0.1).timeout
	if dialogue_panel.position.y+dialogue_panel.size.y > 855: return false
	await verify_key(KEY_DOWN)
	if dialogue_scroll.scroll_vertical <= 0: return false
	await verify_key(KEY_RIGHT)
	if int(state.tile) != 3: return false
	await verify_key(KEY_ESCAPE)
	if reading_dialogue or dialogue_panel.visible: return false
	await verify_walk_to(2)
	await verify_key(KEY_DOWN)
	await verify_key(KEY_E)
	if speaking_with != "porter" or not dialogue_hint.text.contains("1"): return false
	await verify_key(KEY_1)
	if reading_dialogue or not story.text.contains("货架边的单子"): return false
	print("PASS: conversation action starts the porter errand")
	await verify_walk_to(0)
	await verify_key(KEY_E)
	if state.scene != "village_lane": return false
	await verify_key(KEY_E)
	if state.scene != "home_yard_2": return false
	await verify_walk_to(6)
	await verify_key(KEY_E)
	if state.scene != "home_room_2": return false
	await verify_walk_to(0)
	await verify_key(KEY_E)
	if state.scene != "home_yard_2": return false
	print("PASS: readable dialogue overlay and market-to-home keyboard route")
	return true

func rename_actor(value: String) -> void:
	if busy or value.is_empty(): return
	busy = true
	var reply := await wire.request("set_name", {"name":value}, wire.new_id())
	if reply.get("ok"): alias.hide()
	say("化名已记下" if reply.get("ok") else "化名未保存")
	busy = false

func appearance_for(life_num: int, age_num: int) -> String:
	if life_num == 1: return "player"
	return "child" if age_num < 13 else "traveller"

func rebuild_peer_targets() -> void:
	if state.is_empty(): return
	target_tiles = {"self": float(state.tile)}
	for peer in state.get("peers", []):
		target_tiles["peer_%d" % int(peer.id)] = float(peer.tile)
	spread_crowd(int(state.get("self_id", 0)))
	for id in drawn_tiles.keys():
		if not target_tiles.has(id):
			drawn_tiles.erase(id)
	for id in drawn_offsets.keys():
		if not target_tiles.has(id):
			drawn_offsets.erase(id)
	for id in target_tiles:
		if not drawn_tiles.has(id):
			drawn_tiles[id] = target_tiles[id]

func _on_wire_event(event: Dictionary) -> void:
	if state.is_empty(): return
	var kind := str(event.get("event", ""))
	var ev_scene := str(event.get("scene", ""))
	if ev_scene != str(state.get("scene", "")):
		return
	if kind == "peer_siege":
		if not busy: refresh()
		return
	var actor_id := int(event.get("actor_id", 0))
	if actor_id <= 0 or actor_id == int(state.get("self_id", 0)):
		return
	var peers: Array = state.get("peers", []).duplicate()
	if kind == "peer_left":
		peers = peers.filter(func(p: Dictionary) -> bool: return int(p.id) != actor_id)
		state["peers"] = peers
		rebuild_peer_targets()
		queue_redraw()
		return
	if kind in ["peer_moved", "peer_entered", "peer_weapon"]:
		var peer_tile := int(event.get("tile", 2))
		var updated := {
			"id": actor_id,
			"name": str(event.get("name", "")),
			"tile": peer_tile,
			"weapon": str(event.get("weapon", "")),
			"life": int(event.get("life", 1)),
			"age": int(event.get("age", 15)),
		}
		var replaced := false
		for i in peers.size():
			if int(peers[i].id) == actor_id:
				peers[i] = updated
				replaced = true
				break
		if not replaced and absi(peer_tile - int(state.tile)) <= 2:
			peers.append(updated)
		state["peers"] = peers
		rebuild_peer_targets()
		queue_redraw()

func refresh() -> void:
	await act("look")

func read_chapter() -> void:
	busy = true
	var answer := await wire.request("life_guide",{},wire.new_id())
	if answer.get("ok",false):
		var entry := Story.shared_chapter_info(int(answer.chapter),int(answer.trials))
		say(entry[1],"行旅手札 · "+str(entry[0]))
	else:
		say("暂时无法查看行旅进度。")
	busy = false

func act(verb: String) -> void:
	if busy: return
	if verb.begins_with("talk:"):
		await open_conversation(verb.trim_prefix("talk:"))
		return
	busy = true
	var bound := await wire.bind_profile()
	if bound.get("ok") and not profile.is_empty() and not FileAccess.file_exists(profile):
		var file := FileAccess.open(profile, FileAccess.WRITE)
		if file: file.store_string(wire.profile_token)
	if bound.get("ok"):
		var reply := await wire.request("life", {"verb":verb,"life":int(state.get("life",1))},wire.new_id())
		if reply.get("ok"):
			var reactions := {"recite":"instructor","learn":"senior","give":"senior","mentor":"senior",
				"spar":"disciple","sell":"merchant","buyer":"merchant","report_sun":"merchant","rescue_sun":"sun",
				"journey:take_errand":"porter","journey:take_medicine":"guo","journey:deliver_medicine":"huang"}
			if reactions.has(verb) and not str(reply.get("message","")).is_empty():
				reacting_actor = reactions[verb]
				reaction_until = Time.get_ticks_msec()+1100
			if state.get("scene") != reply.scene or state.get("life") != reply.life:
				drawn_tiles.clear()
			if state.get("tile") != reply.tile or state.get("scene") != reply.scene:
				selection = 0
			state = reply
			rebuild_peer_targets()
			if verb != "look" and not str(reply.message).is_empty():
				say(str(reply.message),"孙婆婆" if verb=="greet_sun" and state.get("rescue")=="saved" else "")
			render_state()
		else:
			var prompts := {"herb_required":"行囊里需要一株草药。","coins_required":"需要三文铜钱。",
				"weapon_missing":"这项练习需要先取得相应兵器。","weapon_unavailable":"这件兵器已不在原处。",
				"already_learned":"这一式你已经学过了。","already_helped":"你已经帮这里处理过了。",
				"siege_closed":"这一轮守城战已经结束。","move_closer":"请走到标记旁再试。",
				"npc_unavailable":"对方已离开这里，请到他当前的地方交接。",
				"appointment_pending":"还没到约定时间。","rescue_closed":"救援已有结果。",
				"witness_required":"你没有亲眼见到这件事的结果。","spar_required":"先等对方出招。"}
			say(str(prompts.get(str(reply.get("error","")),"药草还没长好。" if verb == "pick" else "此时无法这样做。")))
			if "--verify-peer" in OS.get_cmdline_user_args(): print("snapshot failure: ",reply.get("error"))
	else:
		status.text = "正在重新连接世界…"
		if "--verify-peer" in OS.get_cmdline_user_args(): print("connect failed on ",wire.port)
	busy = false

func fit_stage() -> void:
	scale = get_viewport_rect().size / Vector2(1440,900)
	dialogue_root.scale = scale
	character_card.layout.scale = scale

func setup_dialogue() -> void:
	var overlay := CanvasLayer.new()
	overlay.layer = 10
	add_child(overlay)
	overlay.add_child(dialogue_root)
	var panel_style := StyleBoxFlat.new()
	panel_style.bg_color = Color("#182320")
	panel_style.border_color = Color("#bb9d69")
	panel_style.set_border_width_all(2)
	panel_style.set_corner_radius_all(8)
	panel_style.content_margin_left = 24
	panel_style.content_margin_right = 24
	panel_style.content_margin_top = 14
	panel_style.content_margin_bottom = 14
	dialogue_panel.position = Vector2(208,623)
	dialogue_panel.size = Vector2(1024,196)
	dialogue_panel.add_theme_stylebox_override("panel",panel_style)
	dialogue_root.add_child(dialogue_panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation",8)
	dialogue_panel.add_child(column)
	dialogue_speaker.add_theme_font_size_override("font_size",22)
	dialogue_speaker.add_theme_color_override("font_color",Color("#e5c793"))
	column.add_child(dialogue_speaker)
	dialogue_scroll.custom_minimum_size.y = 106
	dialogue_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	dialogue_scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	column.add_child(dialogue_scroll)
	story.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	story.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	story.add_theme_font_size_override("font_size",24)
	dialogue_scroll.add_child(story)
	dialogue_hint.text = "↑ ↓  阅读     E / Esc  继续"
	dialogue_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	dialogue_hint.add_theme_color_override("font_color",Color("#c0b99f"))
	column.add_child(dialogue_hint)
	dialogue_composer.add_theme_constant_override("separation",10)
	column.add_child(dialogue_composer)
	dialogue_input.placeholder_text = "说些什么？"
	dialogue_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	dialogue_input.keep_editing_on_text_submit = true
	dialogue_input.clear_button_enabled = true
	dialogue_input.add_theme_font_size_override("font_size",22)
	dialogue_composer.add_child(dialogue_input)
	dialogue_send.text = "发送 ↵"
	dialogue_send.focus_mode = Control.FOCUS_NONE
	dialogue_composer.add_child(dialogue_send)
	dialogue_composer.hide()
	dialogue_input.text_submitted.connect(submit_conversation)
	dialogue_input.gui_input.connect(conversation_input_event)
	dialogue_send.pressed.connect(func() -> void: submit_conversation(dialogue_input.text))
	add_child(story_timer)
	story_timer.one_shot = true
	story_timer.timeout.connect(dialogue_panel.hide)
	dialogue_panel.hide()

func say(line: String, speaker: String = "") -> void:
	if reading_dialogue and speaker.is_empty(): return
	reading_dialogue = not speaker.is_empty()
	dialogue_speaker.text = speaker
	dialogue_speaker.visible = reading_dialogue
	dialogue_hint.visible = reading_dialogue
	if speaking_with.is_empty():
		dialogue_hint.text = "↑ ↓  阅读     E / Esc  继续"
	story.text = line
	dialogue_panel.show()
	dialogue_scroll.set_deferred("scroll_vertical",0)
	if reading_dialogue:
		story_timer.stop()
	else:
		story_timer.start(4.0)

func open_conversation(npc: String) -> void:
	speaking_with = npc
	speaker_role = "longnu" if npc == "keeper" else npc
	conversation_id += 1
	await ask_npc("你好。",wire.new_id(),true)

func ask_npc(line: String, request_id: String, greeting := false) -> void:
	var turn := conversation_id
	var speaker: String = CharacterCard.PEOPLE[speaker_role][0]
	busy = true
	waiting_for_reply = true
	dialogue_input.editable = false
	dialogue_send.disabled = true
	dialogue_hint.text = "等候回话…"
	var lead := "" if greeting else "你：%s\n%s：" % [line,speaker]
	say(lead+"……",speaker)
	var fields := {"npc":speaking_with,"message":line,"life":int(state.life)}
	var answer := await wire.bind_profile()
	if answer.get("ok",false) and turn == conversation_id:
		answer = await wire.request("life_chat",fields,request_id)
	busy = false
	waiting_for_reply = false
	dialogue_input.editable = true
	dialogue_send.disabled = false
	if turn != conversation_id: return
	if not answer.get("ok",false):
		var fault := str(answer.get("error",""))
		if fault in ["connection_lost","request_timeout","busy"]:
			dialogue_hint.text = "暂时未收到回话。可以再按 Enter 试一次。"
		elif fault == "npc_unavailable" or fault == "life_action_unavailable":
			dialogue_hint.text = "对方已离开这里。按 Esc 后沿路找找。"
		elif fault == "move_closer":
			dialogue_hint.text = "离得太远。按 Esc 后走近一些。"
		else:
			dialogue_hint.text = "这句话没能送达。可以改写，或退出后重新交谈。"
		if greeting:
			say("对方还没开口。按 T 开始说话，或按 Esc 离开。",speaker)
		else:
			focus_dialogue_input()
		return
	retry_id = ""
	retry_text = ""
	if not greeting: dialogue_input.clear()
	var response := str(answer.get("message","对方沉默了一会儿。"))
	restore_dialogue_hint()
	say(lead+response,speaker)
	if dialogue_composer.visible: focus_dialogue_input()

func restore_dialogue_hint() -> void:
	if dialogue_composer.visible:
		dialogue_hint.text = "Enter  发送     Esc  收起输入"
		return
	dialogue_hint.text = "T  说话     ↑ ↓  阅读     Esc  离开"
	var action := conversation_action()
	if not action.is_empty():
		dialogue_hint.text += "     1  " + str(action[1])

func focus_dialogue_input() -> void:
	dialogue_composer.show()
	dialogue_input.grab_focus()
	dialogue_input.edit()

func submit_conversation(value: String) -> void:
	var line := value.strip_edges()
	if submitting_dialogue or waiting_for_reply or speaking_with.is_empty() or not dialogue_composer.visible: return
	if dialogue_input.has_ime_text():
		dialogue_hint.text = "先确认输入法候选字，再发送。"
		return
	if line.is_empty():
		dialogue_hint.text = "先写一句话再发送。"
		return
	if line.to_utf8_buffer().size()>240:
		dialogue_hint.text = "这句话太长了，删短一些再发。"
		return
	var turn := conversation_id
	submitting_dialogue = true
	while busy and turn==conversation_id:
		await get_tree().process_frame
	if turn != conversation_id or not dialogue_composer.visible or dialogue_input.text.strip_edges()!=line:
		submitting_dialogue = false
		return
	if retry_id.is_empty() or retry_text != line:
		retry_id = wire.new_id()
		retry_text = line
	await ask_npc(line,retry_id)
	submitting_dialogue = false

func conversation_input_event(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE:
		if dialogue_input.has_ime_text(): return
		dialogue_input.unedit()
		dialogue_input.release_focus()
		dialogue_composer.hide()
		restore_dialogue_hint()
		dialogue_input.accept_event()

func close_dialogue() -> void:
	conversation_id += 1
	speaking_with = ""
	speaker_role = ""
	reading_dialogue = false
	retry_id = ""
	retry_text = ""
	dialogue_input.unedit()
	dialogue_input.clear()
	dialogue_input.release_focus()
	dialogue_composer.hide()
	dialogue_panel.hide()

func conversation_action() -> Array:
	var actions := {
		"senior":[["learn","向师兄学剑"]],
		"disciple":[["spar","邀对方切磋"]],
		"merchant":[["sell","拿出草药"]],
		"porter":[["journey:take_errand","问货单的事"]],
		"guo":[["journey:take_medicine","帮忙送药"]],
		"huang":[["journey:deliver_medicine","交付药箱"]]
	}
	for action in actions.get(speaking_with,[]):
		for available in local_actions():
			if action[0] == available[0]: return action
	return []

func visual_scene(scene: String) -> String:
	if scene.begins_with("home_yard_"): return "home_yard"
	if scene.begins_with("home_room_"): return "home_room"
	return scene

func interactions_for(scene: String) -> Dictionary:
	var kind := visual_scene(scene)
	var household := scene.get_slice("_",2)
	if kind == "home_yard":
		return {0:[["village_lane","出院门"]],6:[["home_room_"+household,"进屋"]]}
	if kind == "home_room":
		return {0:[["home_yard_"+household,"回院子"]]}
	return INTERACTIONS[scene]

func local_actions() -> Array:
	var scene := str(state.get("scene","courtyard"))
	var tile := int(state.get("tile",2))
	if scene == "courtyard" and not str(state.get("stance","")).is_empty() and tile >= 2 and tile <= 4:
		var moves := [["duck","俯身"],["parry","格挡"]]
		if bool(state.get("sword",false)): moves.append(["counter","回锋反击"])
		if bool(state.get("jade_step",false)): moves.append(["jade_step","古墓行步"])
		return moves
	var actions: Array = interactions_for(scene).get(tile,[]).duplicate()
	if scene=="tomb" and tile==4:
		match str(state.get("rescue","unseen")):
			"wounded": actions = [["rescue_sun","交药救治 · 余 %d 秒" % int(state.get("rescue_seconds",0))]]
			"saved": actions = [["talk:sun","和孙婆婆交谈"]]
			"lost": actions = [["greet_sun","看看墓前的灯"]]
	for resident in state.get("residents",[]):
		var id := str(resident.id)
		if int(resident.tile)==tile and id!="eagle":
			var role := "longnu" if id=="keeper" else id
			actions.append(["talk:"+id,"和"+str(CharacterCard.PEOPLE[role][0])+"交谈"])
	for weapon in state.get("weapons",[]):
		if bool(weapon.carried):
			actions.append(["weapon:use:"+weapon.id,("试用 " if weapon.equipped else "装备 ")+weapon.name])
			actions.append(["weapon:drop:"+weapon.id,"放下 "+weapon.name])
		else:
			actions.append(["weapon:take:"+weapon.id,"拾取 "+weapon.name])
	var under_attack: bool = state.get("siege",{}).get("phase")=="attack"
	if scene=="xiangyang" and under_attack:
		actions = actions.filter(func(action: Array) -> bool:
			return action[0] not in ["journey:take_medicine","journey:deliver_medicine"])
	if scene=="city_wall" and under_attack:
		var duties := {2:["siege:guard","协守西段"],3:["siege:aid","接应受伤守军"],
			4:["siege:supply","向黄蓉交付物资"],5:["siege:guard","协守东段"]}
		if duties.has(tile): actions.push_front(duties[tile])
		if tile==3: actions.append(["journey:take_medicine","向郭靖领药箱"])
		if tile==4: actions.append(["journey:deliver_medicine","向黄蓉交药箱"])
	if scene=="courtyard" and tile==4 and state.has("appointment"):
		actions.append(["mentor","赴师兄之约"] if state.appointment==0 else ["mentor","晨课之约 · 余 %d 秒" % int(state.appointment)])
	if scene=="market" and tile==3:
		actions.append(["buy_herb","买一株草药 · 三文"])
		actions.append(["report_sun","告知掌柜墓前见闻"])
		if state.has("appointment"):
			actions.append(["buyer","按约补货"] if state.appointment==0 else ["buyer","补货之约 · 余 %d 秒" % int(state.appointment)])
	return actions

func render_state() -> void:
	var scene := str(state.scene)
	var kind := visual_scene(scene)
	if kind != scene:
		var household := int(scene.get_slice("_",2))-1
		chapter_title.text = HOUSEHOLDS[household] + (" · 院子" if kind=="home_yard" else " · 屋内")
	else:
		chapter_title.text = Journeys.PLACES[scene][0] if Journeys.PLACES.has(scene) else EXPANSION.get(scene,PLACES.get(scene,"山下 · 民居小巷"))
	if scene != background_scene:
		if EXPANSION.has(scene):
			background = ExpansionArt.texture_for(scene)
		else:
			background = TrailArt.texture_for(scene) if Journeys.PLACES.has(scene) else MAPS[kind]
		background_scene = scene
	var online := maxi(1, int(state.get("online_count", 1 + state.get("peers", []).size())))
	status.text = "在线 %d 人    %s    ❧ %d    ◉ %d" % [online, "♥".repeat(int(state.hp)), int(state.herbs), int(state.coins)]
	if scene=="city_wall":
		var siege: Dictionary = state.siege
		match str(siege.phase):
			"attack": status.text = "守城 %d 秒    城段 %d/2    支援 %d/2" % [int(siege.seconds),int(siege.guard),int(siege.aid)+int(siege.supply)]
			"held": status.text = "这一轮攻势已经击退"
			"retreat": status.text = "守军撤向内城"
	queue_redraw()

func _unhandled_key_input(event: InputEvent) -> void:
	if not event is InputEventKey or not event.pressed: return
	if character_card.visible:
		if event.keycode == KEY_ESCAPE: character_card.hide()
		get_viewport().set_input_as_handled()
		return
	if reading_dialogue:
		if not event.echo and (event.keycode == KEY_ESCAPE or
				(speaking_with.is_empty() and event.keycode in [KEY_E,KEY_ENTER,KEY_SPACE])):
			close_dialogue()
		elif event.keycode == KEY_T and not event.echo and not speaking_with.is_empty() and not waiting_for_reply:
			focus_dialogue_input()
			restore_dialogue_hint()
		elif event.keycode == KEY_1 and not event.echo and not busy:
			var action := conversation_action()
			if not action.is_empty():
				close_dialogue()
				act(action[0])
		elif event.is_action("ui_up"):
			dialogue_scroll.scroll_vertical -= 60
		elif event.is_action("ui_down"):
			dialogue_scroll.scroll_vertical += 60
		return
	if event.keycode == KEY_F2:
		alias.show()
		alias.grab_focus()
		return
	if alias.has_focus() or busy or state.is_empty(): return
	if event.keycode == KEY_F3 and not event.echo:
		read_chapter()
		return
	if event.keycode == KEY_J and not event.echo:
		var entry: Dictionary = state.get("journal",{})
		var clue := "尚无待赴的约定。"
		if not entry.is_empty():
			clue = "去全真教练武场找清和师兄。" if entry.event=="mentor" else "带一株草药到市集找行商。"
			if int(entry.seconds)>0: clue += " 约在 %d 秒后。" % int(entry.seconds)
		say(clue,"手札")
		return
	var actions := local_actions()
	if event.is_action("ui_left") or event.keycode == KEY_A: act("left")
	elif event.is_action("ui_right") or event.keycode == KEY_D: act("right")
	elif not actions.is_empty() and (event.is_action("ui_up") or event.is_action("ui_down")):
		selection = posmod(selection + (1 if event.is_action("ui_down") else -1),actions.size())
		queue_redraw()
	elif not actions.is_empty() and (event.keycode == KEY_E or event.keycode == KEY_ENTER) and not event.echo:
		act(actions[selection % actions.size()][0])

func _unhandled_input(event: InputEvent) -> void:
	if not event is InputEventMouseButton or not event.pressed or event.button_index != MOUSE_BUTTON_LEFT:
		return
	if character_card.visible or reading_dialogue or alias.has_focus() or busy or state.is_empty(): return
	var point: Vector2 = get_global_transform_with_canvas().affine_inverse() * event.position
	var picked = null
	for id in actor_nodes:
		var actor = actor_nodes[id]
		if actor.portrait_contains(point) and (picked == null or actor.z_index > actor_nodes[picked].z_index):
			picked = id
	if picked == null: return
	var appearance: String = actor_nodes[picked].role
	var profile = CharacterCard.PEOPLE.get(appearance,[])
	if picked == "self":
		var practiced := bool(state.get("sword",false))
		var name := "少年杨过" if int(state.life)==1 else str(HOUSEHOLDS[int(state.family)-1])+"子弟"
		var details := "你的第 %d 世，今年 %d 岁。可以在终南山寻找师承，也可以下山谋生。" % [int(state.life),int(state.age)]
		profile = [name,"玩家 · 此世身份",details,"重阳剑法（一式）" if practiced else "尚未习武","",
			"%s · 体力 %d/2" % ["初学" if practiced else "未入门",int(state.hp)]]
	elif str(picked).begins_with("peer_"):
		var name := "同游者"
		var p_life := 1
		var p_age := 15
		for peer in state.peers:
			if picked == "peer_%d" % int(peer.id):
				if not str(peer.name).is_empty():
					name = str(peer.name)
				p_life = int(peer.get("life", 1))
				p_age = int(peer.get("age", 15))
				break
		profile = [name,"在线玩家","第 %d 世 · %d 岁，与你同游终南山。" % [p_life, p_age],"未公开","未公开","未公开"]
	if not profile.is_empty():
		character_card.show_person(appearance,profile)
		get_viewport().set_input_as_handled()

func route_position(route: Array, tile: float) -> Vector2:
	var from := floori(tile)
	return route[from].lerp(route[mini(from+1,route.size()-1)],tile-from)

func show_actor(id: Variant, role: String, point: Vector2, walking: bool, controlled: bool) -> void:
	if not actor_nodes.has(id):
		var actor = Actor.new()
		actor.z_index = 1
		add_child(actor)
		actor_nodes[id] = actor
	var actor = actor_nodes[id]
	if walking:
		actor.facing = (point - actor.position).normalized()
	actor.position = point.round()
	actor.z_index = clampi(roundi(point.y),1,899)
	actor.visual_scale = 1.35
	actor.role = role
	actor.moving = walking
	actor.highlighted = controlled

func spread_crowd(self_id: int) -> void:
	crowd_offsets.clear()
	var groups := {}
	for id in target_tiles:
		var tile := int(target_tiles[id])
		if not groups.has(tile): groups[tile] = []
		groups[tile].append(id)
	for group in groups.values():
		group.sort_custom(func(a: String,b: String) -> bool:
			var first := self_id if a=="self" else int(a.trim_prefix("peer_"))
			var second := self_id if b=="self" else int(b.trim_prefix("peer_"))
			return first < second)
		var columns := mini(group.size(),5)
		var rows := ceili(group.size()/5.0)
		for index in group.size():
			var row := floori(index/5.0)
			var row_count := mini(columns,group.size()-row*5)
			crowd_offsets[group[index]] = Vector2((index%5-(row_count-1)/2.0)*36,(row-(rows-1)/2.0)*30)

func _process(delta: float) -> void:
	wire.poll_events()
	if state.is_empty(): return
	var scene := str(state.scene)
	var route := scene_route(scene)
	var present := target_tiles.duplicate()
	var peer_by_key := {}
	for peer in state.get("peers", []):
		peer_by_key["peer_%d" % int(peer.id)] = peer
	for id in target_tiles:
		var moving: bool = drawn_tiles[id] != target_tiles[id]
		drawn_tiles[id] = move_toward(float(drawn_tiles[id]),float(target_tiles[id]),7.0*delta)
		var offset: Vector2 = drawn_offsets.get(id,crowd_offsets[id])
		drawn_offsets[id] = offset.move_toward(crowd_offsets[id],160.0*delta)
		var controlled: bool = id == "self"
		var appearance := "visitor"
		if controlled:
			appearance = appearance_for(int(state.life), int(state.age))
		elif peer_by_key.has(id):
			var peer_info: Dictionary = peer_by_key[id]
			if peer_info.has("life") or peer_info.has("age"):
				appearance = appearance_for(int(peer_info.get("life", 1)), int(peer_info.get("age", 15)))
		show_actor(id,appearance,route_position(route,drawn_tiles[id])+drawn_offsets[id],moving,controlled)
		if actor_nodes.has(id):
			actor_nodes[id].peer_ring = not controlled
			actor_nodes[id].name_tag = "" if controlled else str(peer_by_key.get(id, {}).get("name", ""))
	var locals := {
		"courtyard":[["instructor",route[0]],["senior",route[2]],["disciple",route[4]]],
		"market":[["merchant",route[3]],["porter",route[2]],["tea_keeper",route[3]+Vector2(-60,-42)],["wheel_master",route[3]+Vector2(100,-25)]],
	}
	if scene=="tomb" and state.get("rescue","unseen") in ["wounded","saved"]:
		locals["tomb"] = [["sun",route[4]]]
	for entry in locals.get(scene,[]):
		present[entry[0]] = true
		show_actor(entry[0],entry[0],entry[1]+Vector2(22,-30),false,false)
	if Journeys.PLACES.has(scene):
		for id in Journeys.PEOPLE:
			if id in ["guo","huang","gongsun"]: continue
			var person: Array = Journeys.PEOPLE[id]
			if person[1] != scene: continue
			present[id] = true
			var marker: Vector2 = SHARED_RESIDENT_POINTS.get(id,person[2])
			show_actor(id,id,marker*Vector2(1.44,1.35)+Vector2(22,-22),false,false)
	for resident in state.get("residents",[]):
		var id := str(resident.id)
		var role := "longnu" if id=="keeper" else id
		present[role] = true
		var point: Vector2 = route[int(resident.tile)]+Vector2(35,-34)
		var moving: bool = actor_nodes.has(role) and actor_nodes[role].position.distance_to(point)>1.0
		if moving: point = actor_nodes[role].position.move_toward(point,390.0*delta)
		show_actor(role,role,point,moving,false)
	for id in actor_nodes.keys():
		if not present.has(id):
			actor_nodes[id].queue_free()
			actor_nodes.erase(id)
	if actor_nodes.has("self"):
		actor_nodes["self"].action = "idle"
		actor_nodes["self"].held_weapon = ""
		for weapon in state.get("weapons",[]):
			if weapon.equipped: actor_nodes["self"].held_weapon = weapon.id
	for peer in state.peers:
		var id := "peer_%d" % int(peer.id)
		if actor_nodes.has(id):
			actor_nodes[id].held_weapon = peer.get("weapon","")
	for id in locals.get(scene,[]):
		actor_nodes[id[0]].action = "idle"
	if Journeys.PLACES.has(scene):
		for id in Journeys.PEOPLE:
			if actor_nodes.has(id): actor_nodes[id].action = "idle"
	for resident in state.get("residents",[]):
		var role := "longnu" if resident.id=="keeper" else str(resident.id)
		actor_nodes[role].action = {"defend":"guard","tend":"acknowledge","direct":"practice"}.get(resident.activity,resident.activity)
		actor_nodes[role].held_weapon = resident.get("weapon","")
	if actor_nodes.has(reacting_actor) and Time.get_ticks_msec()<reaction_until:
		actor_nodes[reacting_actor].action = "acknowledge"
	if scene=="courtyard" and speaker_role!="senior" and actor_nodes["senior"].action=="idle":
		actor_nodes["senior"].action = "practice"
	if not speaker_role.is_empty() and actor_nodes.has(speaker_role) and actor_nodes.has("self"):
		var speaker = actor_nodes[speaker_role]
		var listener = actor_nodes["self"]
		var direction: Vector2 = (speaker.position-listener.position).normalized()
		listener.facing = direction
		speaker.facing = -direction
		speaker.action = "listen" if waiting_for_reply else "talk"
	queue_redraw()

func _draw() -> void:
	var scene := str(state.get("scene","courtyard"))
	draw_texture_rect(background,Rect2(0,0,1440,900),false)
	if scene=="city_wall" and state.get("siege",{}).get("phase")=="attack":
		ExpansionArt.draw_siege(self)
	draw_rect(Rect2(0,0,1440,66),Color("#152124cf"))
	draw_rect(Rect2(0,855,1440,45),Color("#152124dd"))
	var font := ThemeDB.fallback_font
	draw_string(font,Vector2(26,882),"← →  行走     E  互动     ↑ ↓  切换     J  约定     F2  化名     F3  行旅手札",HORIZONTAL_ALIGNMENT_LEFT,-1,17,Color("#e9d9b9"))
	var route := scene_route(scene)
	for tile in interactions_for(scene):
		var point: Vector2 = route[tile]
		var empty: bool = scene=="trail" and tile==2 and not state.get("ripe",false)
		draw_arc(point,13,0,TAU,20,Color("#f5d49270") if not empty else Color("#c1c2be55"),2,true)
		if scene == "trail" and tile == 2 and not empty:
			for stem in [-10,0,10]:
				var base := point+Vector2(stem,-9)
				draw_line(base,base+Vector2(0,-16),Color("#4b6640"),3)
				draw_rect(Rect2(base+Vector2(-5,-18),Vector2(9,6)),Color("#c6cd82"))
		if scene=="tomb" and tile==4 and state.get("rescue","unseen") in ["saved","lost"]:
			draw_circle(point+Vector2(-25,-12),10,Color("#f3ab5d65"))
			draw_rect(Rect2(point+Vector2(-29,-16),Vector2(8,10)),Color("#d99855"))
	var actions := local_actions()
	if not state.is_empty() and not actions.is_empty() and not reading_dialogue:
		var point: Vector2 = route[int(state.tile)]
		var caption := "E  "+str(actions[selection % actions.size()][1])
		if actions.size()>1: caption += "  ↕"
		var width := font.get_string_size(caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19).x
		var origin := point+Vector2(-width/2,-112)
		draw_rect(Rect2(origin+Vector2(-12,-24),Vector2(width+24,33)),Color("#172426ee"))
		draw_string(font,origin,caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19,Color("#f5ddb1"))
