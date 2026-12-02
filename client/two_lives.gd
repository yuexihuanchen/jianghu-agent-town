extends Node2D

const Connection = preload("res://game_connection.gd")
const PLACES := {"courtyard":"全真教 · 晨课庭院", "trail":"终南山 · 山路药圃", "market":"山下市集 · 百草铺","tomb":"终南山 · 活死人墓","tomb_room":"活死人墓 · 石室"}
const FAMILIES := ["杨过","林家孩子","陈家孩子","沈家孩子","陆家孩子"]
var wire := Connection.new()
var state := {}
var drawn_tiles := {}
var target_tiles := {}
var profile := ""
var busy := false
var status := Label.new()
var story := Label.new()
const Actor = preload("res://courtyard_actor.gd")
const MAPS := {
	"courtyard": preload("res://art/quanzhen-courtyard.png"),
	"trail": preload("res://art/zhongnan-trail.png"),
	"market": preload("res://art/zhongnan-market.png"),
	"tomb": preload("res://art/zhongnan-tomb.png"),
	"tomb_room": preload("res://art/tomb-chamber.png"),
}
const ROUTES := {
	"courtyard": [Vector2(438,410),Vector2(540,438),Vector2(624,500),Vector2(735,525),Vector2(870,553),Vector2(770,650),Vector2(720,762)],
	"trail": [Vector2(248,615),Vector2(370,554),Vector2(465,590),Vector2(565,610),Vector2(700,590),Vector2(720,300),Vector2(1218,570)],
	"market": [Vector2(210,645),Vector2(375,600),Vector2(517,571),Vector2(675,537),Vector2(810,523),Vector2(951,568),Vector2(1130,645)],
	"tomb": [Vector2(425,704),Vector2(475,662),Vector2(530,624),Vector2(595,589),Vector2(672,560),Vector2(748,547),Vector2(815,525)],
	"tomb_room": [Vector2(450,704),Vector2(525,645),Vector2(650,602),Vector2(790,522),Vector2(880,510),Vector2(956,539),Vector2(1040,585)],
}
const INTERACTIONS := {
	"courtyard": {0:[["recite","背口诀"]],2:[["watch","观招"],["learn","向师兄学剑"]],
		4:[["talk","问候"],["spar","切磋"],["give","送药"]],6:[["trail","出山门"]]},
	"trail": {0:[["tomb","循林径去古墓"]],2:[["pick","采药"]],4:[["risk","探险坡"]],5:[["courtyard","回全真教"]],6:[["market","下山"]]},
	"market": {0:[["trail","回山路"]],3:[["sell","售药"],["talk","问候"]]},
	"tomb": {0:[["trail","回山路"]],6:[["tomb_room","进入石室"]]},
	"tomb_room": {0:[["tomb","离开石室"]],3:[["talk","问候小龙女"]],4:[["rest","寒玉床调息"]]},
}
var selection := 0
var actor_nodes := {}
var story_timer := Timer.new()
var chapter_title := Label.new()
var poll := Timer.new()
var alias := LineEdit.new()

func _ready() -> void:
	get_window().title = "终南山 · 两世人生"
	get_viewport().size_changed.connect(fit_stage)
	fit_stage()
	add_child(wire)
	if "--verify-peer" in OS.get_cmdline_user_args(): print("peer test ready")
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--port="): wire.port = int(arg.trim_prefix("--port="))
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
	story.position = Vector2(264,744)
	story.size.x = 912
	story.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	story.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	story.add_theme_font_size_override("font_size",24)
	add_child(story)
	add_child(story_timer)
	story_timer.one_shot = true
	story_timer.timeout.connect(func(): story.text = ""; queue_redraw())
	alias.position = Vector2(515,700)
	alias.size.x = 410
	alias.placeholder_text = "江湖化名（回车保存）"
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
				await get_tree().create_timer(1.0).timeout
				await verify_key(KEY_E)
				await act("look")
				if state.ripe:
					get_tree().quit(1)
					return
				print("PASS: peer ",other," on trail; herbs=",int(state.herbs))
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
		if verb == "talk":
			var dialogue := await wire.request("life_chat", {"message":"你还记得我吗？","life":int(state.get("life",1))},wire.new_id())
			var speaker := "掌柜" if state.scene == "market" else ("小龙女" if state.scene == "tomb_room" else "师兄")
			say("%s · %s" % [speaker,dialogue.get("message","对方正忙。")])
			busy = false
			return
		var reply := await wire.request("life", {"verb":verb,"life":int(state.get("life",1))},wire.new_id())
		if reply.get("ok"):
			if state.get("scene") != reply.scene or state.get("life") != reply.life:
				drawn_tiles.clear()
			target_tiles = {"self": float(reply.tile)}
			for peer in reply.peers:
				target_tiles["peer_%d" % int(peer.id)] = float(peer.tile)
			for id in drawn_tiles.keys():
				if not target_tiles.has(id): drawn_tiles.erase(id)
			for id in target_tiles:
				if not drawn_tiles.has(id): drawn_tiles[id] = target_tiles[id]
			if state.get("tile") != reply.tile or state.get("scene") != reply.scene:
				selection = 0
			state = reply
			if verb != "look" and not str(reply.message).is_empty(): say(str(reply.message))
			render_state()
		else:
			say("药草还没长好。" if verb == "pick" else "此时无法这样做。")
			if "--verify-peer" in OS.get_cmdline_user_args(): print("snapshot failure: ",reply.get("error"))
	else:
		status.text = "正在重新连接世界…"
		if "--verify-peer" in OS.get_cmdline_user_args(): print("connect failed on ",wire.port)
	busy = false

func fit_stage() -> void:
	scale = get_viewport_rect().size / Vector2(1440,900)

func say(line: String) -> void:
	story.text = line
	story_timer.start(7.0)
	queue_redraw()

func local_actions() -> Array:
	var scene := str(state.get("scene","courtyard"))
	var tile := int(state.get("tile",2))
	if scene == "courtyard" and not str(state.get("stance","")).is_empty() and tile >= 2 and tile <= 4:
		return [["duck","俯身"],["parry","格挡"]]
	return INTERACTIONS[scene].get(tile,[])

func render_state() -> void:
	var scene := str(state.scene)
	chapter_title.text = PLACES.get(scene,"")
	status.text = "%s    ❧ %d    ◉ %d" % ["♥".repeat(int(state.hp)),int(state.herbs),int(state.coins)]
	queue_redraw()

func _unhandled_key_input(event: InputEvent) -> void:
	if not event is InputEventKey or not event.pressed: return
	if event.keycode == KEY_F2:
		alias.show()
		alias.grab_focus()
		return
	if alias.has_focus() or busy or state.is_empty(): return
	var actions := local_actions()
	if event.is_action("ui_left") or event.keycode == KEY_A: act("left")
	elif event.is_action("ui_right") or event.keycode == KEY_D: act("right")
	elif not actions.is_empty() and (event.is_action("ui_up") or event.is_action("ui_down")):
		selection = posmod(selection + (1 if event.is_action("ui_down") else -1),actions.size())
		queue_redraw()
	elif not actions.is_empty() and (event.keycode == KEY_E or event.keycode == KEY_ENTER) and not event.echo:
		act(actions[selection % actions.size()][0])

func route_position(route: Array, tile: float) -> Vector2:
	var from := floori(tile)
	return route[from].lerp(route[mini(from+1,route.size()-1)],tile-from)

func show_actor(id: Variant, role: String, point: Vector2, walking: bool, small: bool) -> void:
	if not actor_nodes.has(id):
		var actor = Actor.new()
		actor.z_index = 1
		add_child(actor)
		actor_nodes[id] = actor
	var actor = actor_nodes[id]
	if walking:
		actor.facing = (point - actor.position).normalized()
	actor.position = point.round()
	actor.visual_scale = 1.0 if small else 1.45
	actor.role = role
	actor.moving = walking

func _process(delta: float) -> void:
	if state.is_empty(): return
	var scene := str(state.scene)
	var route: Array = ROUTES[scene]
	var present := target_tiles.duplicate()
	for id in target_tiles:
		var moving: bool = drawn_tiles[id] != target_tiles[id]
		drawn_tiles[id] = move_toward(float(drawn_tiles[id]),float(target_tiles[id]),7.0*delta)
		var offset := Vector2.ZERO if id == "self" else Vector2(20,14)
		show_actor(id,"player" if id=="self" else "visitor",route_position(route,drawn_tiles[id])+offset,moving,id=="self" and int(state.age)<13)
	var locals := {
		"courtyard":[["instructor",route[0]],["senior",route[2]],["disciple",route[4]]],
		"market":[["merchant",route[3]]],
		"tomb_room":[["longnu",route[3]]],
	}
	for entry in locals.get(scene,[]):
		present[entry[0]] = true
		show_actor(entry[0],entry[0],entry[1]+Vector2(22,-30),false,false)
	for id in actor_nodes.keys():
		if not present.has(id):
			actor_nodes[id].queue_free()
			actor_nodes.erase(id)
	queue_redraw()

func _draw() -> void:
	var scene := str(state.get("scene","courtyard"))
	draw_texture_rect(MAPS[scene],Rect2(0,0,1440,900),false)
	draw_rect(Rect2(0,0,1440,66),Color("#152124cf"))
	draw_rect(Rect2(0,855,1440,45),Color("#152124dd"))
	var font := ThemeDB.fallback_font
	draw_string(font,Vector2(26,882),"← →  行走     E  互动     ↑ ↓  切换     F2  化名",HORIZONTAL_ALIGNMENT_LEFT,-1,17,Color("#e9d9b9"))
	var route: Array = ROUTES[scene]
	for tile in INTERACTIONS[scene]:
		var point: Vector2 = route[tile]
		var empty: bool = scene=="trail" and tile==2 and not state.get("ripe",false)
		draw_arc(point,13,0,TAU,20,Color("#f5d49270") if not empty else Color("#c1c2be55"),2,true)
		if scene == "trail" and tile == 2 and not empty:
			for stem in [-10,0,10]:
				var base := point+Vector2(stem,-9)
				draw_line(base,base+Vector2(0,-16),Color("#4b6640"),3)
				draw_rect(Rect2(base+Vector2(-5,-18),Vector2(9,6)),Color("#c6cd82"))
	var actions := local_actions()
	if not state.is_empty() and not actions.is_empty():
		var point: Vector2 = route[int(state.tile)]
		var caption := "E  "+str(actions[selection % actions.size()][1])
		if actions.size()>1: caption += "  ↕"
		var width := font.get_string_size(caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19).x
		var origin := point+Vector2(-width/2,-112)
		draw_rect(Rect2(origin+Vector2(-12,-24),Vector2(width+24,33)),Color("#172426ee"))
		draw_string(font,origin,caption,HORIZONTAL_ALIGNMENT_LEFT,-1,19,Color("#f5ddb1"))
	if not story.text.is_empty():
		draw_rect(Rect2(240,727,960,112),Color("#172426ef"))
