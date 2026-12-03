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
}
const INTERACTIONS := {
	"courtyard": {0:[["recite","背口诀"]],2:[["watch","观招"],["learn","向师兄学剑"]],
		4:[["talk","问候"],["spar","切磋"],["give","送药"]],6:[["trail","出山门"]]},
	"trail": {0:[["tomb","循林径去古墓"]],2:[["pick","采药"]],4:[["risk","探险坡"]],5:[["courtyard","回全真教"]],6:[["market","下山"]]},
	"market": {0:[["village_lane","进民居小巷"],["trail","回山路"]],1:[["huashan","驿站 · 华山"]],2:[["journey:take_errand","听脚夫说"],["talk:porter","问候脚夫"]],
		3:[["sell","售药"],["talk:merchant","问候行商"],["journey:find_manifest","找货单"],["journey:report_errand","交还货单"],["talk:tea_keeper","问候茶铺掌柜"],["talk:wheel_master","会见金轮法王"]],
		4:[["jueqing_valley","谷道 · 绝情谷"]],5:[["xiangyang","官道 · 襄阳"]],6:[["peach_island","渡口 · 桃花岛"]]},
	"huashan": {0:[["market","回市集"]],2:[["journey:watch_duel","观洪七公出招"],["talk:hong","问候洪七公"]],4:[["journey:show_form","代演一式"],["talk:ouyang","问候欧阳锋"]]},
	"jueqing_valley": {0:[["market","回市集"]],2:[["journey:help_traveler","扶起伤者"],["talk:valley_guest","问候伤者"]],
		3:[["journey:valley_gate","问庄门"],["talk:guzhu","问候公孙止"]],4:[["journey:ask_herbs","问情花药径"],["talk:gongsun","问候公孙绿萼"]]},
	"xiangyang": {0:[["market","回市集"]],2:[["journey:take_medicine","领药箱"],["talk:guo","问候郭靖"]],
		3:[["journey:inspect_medicine","医棚点验"]],4:[["journey:deliver_medicine","交付药箱"],["talk:huang","问候黄蓉"]]},
	"peach_island": {0:[["market","回市集"]],2:[["journey:read_landmark","向艄公问路"],["talk:boatman","问候艄公"]],
		3:[["journey:read_stele","查看刻石"]],4:[["journey:explain_path","说出辨路法"],["talk:yaoshi","问候黄药师"]]},
	"tomb": {0:[["trail","回山路"]],4:[["find_sun","查看墓外动静"]],6:[["tomb_room","进入石室"]]},
	"tomb_room": {0:[["tomb","离开石室"]],3:[["talk","问候小龙女"]],4:[["rest","寒玉床调息"]]},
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
var reading_dialogue := false
var character_card := CharacterCard.new()
var chapter_title := Label.new()
var poll := Timer.new()
var alias := LineEdit.new()
var background: Texture2D = MAPS["courtyard"]
var background_scene := "courtyard"

func _ready() -> void:
	get_window().title = "终南山 · 江湖轮回"
	get_viewport().size_changed.connect(fit_stage)
	fit_stage()
	add_child(wire)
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
	status.position = Vector2(1000,24)
	status.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	status.size.x = 400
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
	say("窗外茶烟飘过，且听我慢慢说。".repeat(80),"行商")
	await get_tree().create_timer(0.1).timeout
	if dialogue_panel.position.y+dialogue_panel.size.y > 855: return false
	await verify_key(KEY_DOWN)
	if dialogue_scroll.scroll_vertical <= 0: return false
	await verify_key(KEY_RIGHT)
	if int(state.tile) != 3: return false
	await verify_key(KEY_ESCAPE)
	if reading_dialogue or dialogue_panel.visible: return false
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

func refresh() -> void:
	await act("look")

func act(verb: String) -> void:
	if busy: return
	busy = true
	var bound := await wire.bind_profile()
	if bound.get("ok") and not profile.is_empty() and not FileAccess.file_exists(profile):
		var file := FileAccess.open(profile, FileAccess.WRITE)
		if file: file.store_string(wire.profile_token)
	if bound.get("ok"):
		if verb == "talk" or verb.begins_with("talk:"):
			var fields := {"message":"你还记得我吗？","life":int(state.get("life",1))}
			var speaker := "小龙女" if state.scene == "tomb_room" else "师兄"
			if verb.begins_with("talk:"):
				var npc := verb.trim_prefix("talk:")
				fields["npc"] = npc
				speaker = Journeys.PEOPLE[npc][0] if Journeys.PEOPLE.has(npc) else ("茶铺掌柜" if npc == "tea_keeper" else "金轮法王")
			var dialogue := await wire.request("life_chat", fields,wire.new_id())
			say(str(dialogue.get("message","对方正忙。")),speaker)
			busy = false
			return
		var reply := await wire.request("life", {"verb":verb,"life":int(state.get("life",1))},wire.new_id())
		if reply.get("ok"):
			if state.get("scene") != reply.scene or state.get("life") != reply.life:
				drawn_tiles.clear()
			target_tiles = {"self": float(reply.tile)}
			for peer in reply.peers:
				target_tiles["peer_%d" % int(peer.id)] = float(peer.tile)
			spread_crowd(int(reply.get("self_id",0)))
			for id in drawn_tiles.keys():
				if not target_tiles.has(id):
					drawn_tiles.erase(id)
			for id in drawn_offsets.keys():
				if not target_tiles.has(id): drawn_offsets.erase(id)
			for id in target_tiles:
				if not drawn_tiles.has(id): drawn_tiles[id] = target_tiles[id]
			if state.get("tile") != reply.tile or state.get("scene") != reply.scene:
				selection = 0
			state = reply
			if verb != "look" and not str(reply.message).is_empty():
				say(str(reply.message),"孙婆婆" if verb=="greet_sun" and state.get("rescue")=="saved" else "")
			render_state()
		else:
			var prompts := {"herb_required":"行囊里需要一株草药。","coins_required":"需要三文铜钱。",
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
	dialogue_panel.position = Vector2(208,641)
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
	story.text = line
	dialogue_panel.show()
	dialogue_scroll.set_deferred("scroll_vertical",0)
	if reading_dialogue:
		story_timer.stop()
	else:
		story_timer.start(4.0)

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
		return moves
	if scene=="tomb" and tile==4:
		match str(state.get("rescue","unseen")):
			"wounded": return [["rescue_sun","交药救治 · 余 %d 秒" % int(state.get("rescue_seconds",0))]]
			"saved": return [["greet_sun","问候孙婆婆"]]
			"lost": return [["greet_sun","看看墓前的灯"]]
	var actions: Array = interactions_for(scene).get(tile,[]).duplicate()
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
		chapter_title.text = Journeys.PLACES[scene][0] if Journeys.PLACES.has(scene) else PLACES.get(scene,"山下 · 民居小巷")
	if scene != background_scene:
		background = TrailArt.texture_for(scene) if Journeys.PLACES.has(scene) else MAPS[kind]
		background_scene = scene
	status.text = "%s    ❧ %d    ◉ %d" % ["♥".repeat(int(state.hp)),int(state.herbs),int(state.coins)]
	queue_redraw()

func _unhandled_key_input(event: InputEvent) -> void:
	if not event is InputEventKey or not event.pressed: return
	if character_card.visible:
		if event.keycode == KEY_ESCAPE: character_card.hide()
		get_viewport().set_input_as_handled()
		return
	if reading_dialogue:
		if (event.keycode in [KEY_E,KEY_ENTER,KEY_ESCAPE,KEY_SPACE]) and not event.echo:
			reading_dialogue = false
			dialogue_panel.hide()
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
		for peer in state.peers:
			if picked == "peer_%d" % int(peer.id) and not str(peer.name).is_empty():
				name = str(peer.name)
				break
		profile = [name,"在线玩家","与你同游终南山。","未公开","未公开","未公开"]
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
	if state.is_empty(): return
	var scene := str(state.scene)
	var route: Array = ROUTES[visual_scene(scene)]
	var present := target_tiles.duplicate()
	for id in target_tiles:
		var moving: bool = drawn_tiles[id] != target_tiles[id]
		drawn_tiles[id] = move_toward(float(drawn_tiles[id]),float(target_tiles[id]),7.0*delta)
		var offset: Vector2 = drawn_offsets.get(id,crowd_offsets[id])
		drawn_offsets[id] = offset.move_toward(crowd_offsets[id],160.0*delta)
		var controlled: bool = id == "self"
		var appearance := "visitor"
		if controlled:
			appearance = "player" if int(state.life)==1 else ("child" if int(state.age)<13 else "traveller")
		show_actor(id,appearance,route_position(route,drawn_tiles[id])+drawn_offsets[id],moving,controlled)
	var locals := {
		"courtyard":[["instructor",route[0]],["senior",route[2]],["disciple",route[4]]],
		"market":[["merchant",route[3]],["porter",route[2]],["tea_keeper",route[3]+Vector2(-60,-42)],["wheel_master",route[3]+Vector2(100,-25)]],
		"tomb_room":[["longnu",route[3]]],
	}
	if scene=="tomb" and state.get("rescue","unseen") in ["wounded","saved"]:
		locals["tomb"] = [["sun",route[4]]]
	for entry in locals.get(scene,[]):
		present[entry[0]] = true
		show_actor(entry[0],entry[0],entry[1]+Vector2(22,-30),false,false)
	if Journeys.PLACES.has(scene):
		for id in Journeys.PEOPLE:
			var person: Array = Journeys.PEOPLE[id]
			if person[1] != scene: continue
			present[id] = true
			show_actor(id,id,person[2]*Vector2(1.44,1.35)+Vector2(22,-22),false,false)
	for id in actor_nodes.keys():
		if not present.has(id):
			actor_nodes[id].queue_free()
			actor_nodes.erase(id)
	queue_redraw()

func _draw() -> void:
	var scene := str(state.get("scene","courtyard"))
	draw_texture_rect(background,Rect2(0,0,1440,900),false)
	draw_rect(Rect2(0,0,1440,66),Color("#152124cf"))
	draw_rect(Rect2(0,855,1440,45),Color("#152124dd"))
	var font := ThemeDB.fallback_font
	draw_string(font,Vector2(26,882),"← →  行走     E  互动     ↑ ↓  切换     J  手札     F2  化名",HORIZONTAL_ALIGNMENT_LEFT,-1,17,Color("#e9d9b9"))
	var route: Array = ROUTES[visual_scene(scene)]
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
	if not state.is_empty() and not actions.is_empty():
		var point: Vector2 = route[int(state.tile)]
		var caption := "E  "+str(actions[selection % actions.size()][1])
		if actions.size()>1: caption += "  ↕"
		var width := font.get_string_size(caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19).x
		var origin := point+Vector2(-width/2,-112)
		draw_rect(Rect2(origin+Vector2(-12,-24),Vector2(width+24,33)),Color("#172426ee"))
		draw_string(font,origin,caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19,Color("#f5ddb1"))
