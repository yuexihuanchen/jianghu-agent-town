extends Node2D

const Connection = preload("res://game_connection.gd")
const PLACES := {"courtyard":"全真教 · 晨课庭院", "trail":"终南山 · 山路药圃", "market":"山下市集 · 百草铺"}
const FAMILIES := ["杨过","林家孩子","陈家孩子","沈家孩子","陆家孩子"]
var wire := Connection.new()
var state := {}
var drawn_tiles := {}
var target_tiles := {}
var profile := ""
var busy := false
var status := Label.new()
var story := Label.new()
var choices := HFlowContainer.new()
var poll := Timer.new()
var alias := LineEdit.new()

func _ready() -> void:
	add_child(wire)
	if "--verify-peer" in OS.get_cmdline_user_args(): print("peer test ready")
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--port="): wire.port = int(arg.trim_prefix("--port="))
		if arg.begins_with("--profile="): profile = arg.trim_prefix("--profile=")
	if FileAccess.file_exists(profile):
		wire.profile_token = FileAccess.get_file_as_string(profile).strip_edges()
	var panel := VBoxContainer.new()
	add_child(panel)
	panel.position = Vector2(30, 475)
	panel.size.x = 820
	panel.add_child(status)
	story.text = "方向键左右走动，靠近场景中央互动。"
	panel.add_child(story)
	panel.add_child(choices)
	alias.placeholder_text = "江湖化名（回车保存）"
	panel.add_child(alias)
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
	await act("trail")
	var limit := Time.get_ticks_msec()+12000
	while Time.get_ticks_msec()<limit:
		await act("look")
		for peer in state.get("peers",[]):
			if peer.name==other and state.scene=="trail":
				await get_tree().create_timer(1.0).timeout
				await act("pick")
				await act("look")
				if state.ripe:
					get_tree().quit(1)
					return
				print("PASS: peer ",other," on trail; herbs=",int(state.herbs))
				get_tree().quit()
				return
		await get_tree().create_timer(0.1).timeout
	get_tree().quit(1)

func rename_actor(value: String) -> void:
	if busy or value.is_empty(): return
	busy = true
	var reply := await wire.request("set_name", {"name":value}, wire.new_id())
	story.text = "化名已记下" if reply.get("ok") else "化名未保存"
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
			var npc_age := (42 if state.scene == "market" else 28) + int(state.year)
			story.text = "%s（%d 岁）：%s" % ["掌柜" if state.scene == "market" else "师兄",npc_age,dialogue.get("message","对方正忙。")]
			busy = false
			return
		var reply := await wire.request("life", {"verb":verb,"life":int(state.get("life",1))},wire.new_id())
		if reply.get("ok"):
			if state.get("scene") != reply.scene or state.get("life") != reply.life:
				drawn_tiles.clear()
			target_tiles = {"self": float(reply.tile)}
			for peer in reply.peers:
				target_tiles[int(peer.id)] = float(peer.tile)
			for id in drawn_tiles.keys():
				if not target_tiles.has(id): drawn_tiles.erase(id)
			for id in target_tiles:
				if not drawn_tiles.has(id): drawn_tiles[id] = target_tiles[id]
			state = reply
			if verb != "look": story.text = str(reply.message)
			render_state()
		else:
			story.text = "靠近中央的药圃或人物再试。" if reply.get("error") == "move_closer" else "眼下无法这样做，请查看地点、药圃和行囊。"
			if "--verify-peer" in OS.get_cmdline_user_args(): print("snapshot failure: ",reply.get("error"))
	else:
		status.text = "正在重新连接世界…"
		if "--verify-peer" in OS.get_cmdline_user_args(): print("connect failed on ",wire.port)
	busy = false

func render_state() -> void:

	var place := str(state.scene)
	status.text = "%s    江湖第 %d 年    第 %d 世 · %s · %d 岁    体力 %d    草药 %d    铜钱 %d" % [PLACES[place],int(state.year)+1,int(state.life),FAMILIES[int(state.family)],int(state.age),int(state.hp),int(state.herbs),int(state.coins)]
	for child in choices.get_children():
		choices.remove_child(child)
		child.queue_free()
	var options: Dictionary
	match place:
		"trail": options = {"courtyard":"回全真教","market":"下山市集","pick":"采药" if state.ripe else "等待药草再生","risk":"探险坡（损失体力）"}
		"market": options = {"trail":"回山路","sell":"出售草药","talk":"问候掌柜"}
		_: options = {"trail":"出山门","learn":"学剑","watch":"观师兄演剑","give":"给师兄送药","talk":"问候师兄"}
	if place == "courtyard":
		if str(state.get("stance","")).is_empty():
			options["spar"] = "邀师兄切磋"
		else:
			options["duck"] = "俯身避剑"
			options["parry"] = "格开剑尖"
	for key in options:
		var btn := Button.new()
		btn.text = options[key]
		btn.disabled = key == "pick" and not state.ripe
		btn.pressed.connect(act.bind(key))
		choices.add_child(btn)
	queue_redraw()

func _unhandled_key_input(event: InputEvent) -> void:
	if alias.has_focus() or not event.is_pressed() or busy: return
	if event.is_action("ui_left"): act("left")
	elif event.is_action("ui_right"): act("right")

func block(x:int,y:int,w:int,h:int,c:String) -> void:
	draw_rect(Rect2(x,y,w,h),Color(c))

func person(x:int,y:int,coat:String) -> void:
	block(x+4,y,16,8,"302c2b")
	block(x+4,y+8,16,12,"e2b894")
	block(x,y+20,24,20,coat)
	block(x+4,y+40,6,8,"39352e")
	block(x+14,y+40,6,8,"39352e")

func _process(delta: float) -> void:
	for id in target_tiles:
		if drawn_tiles[id] != target_tiles[id]:
			drawn_tiles[id] = move_toward(float(drawn_tiles[id]), float(target_tiles[id]), 7.0*delta)
			queue_redraw()

func _draw() -> void:
	block(0,0,1440,900,"233531")
	block(20,16,840,430,"9ab9a0")
	for i in range(35):
		var height := int(48 + 38*sin(i*0.36))
		block(20+i*24,220-height,24,height,"52766b")
	block(20,220,840,226,"76895c")
	block(20,340,840,66,"c3a77b")
	var place := str(state.get("scene","courtyard"))
	if place=="trail":
		for i in range(9):
			block(110+i*58,280,42,25,"72563b")
			if state.get("ripe",false):
				block(127+i*58,268,8,20,"395a38")
				block(120+i*58,266,12,7,"ded298")
	else:
		for i in range(3):
			var x := 58+i*254
			block(x,200,180,118,"b88b60")
			block(x-15,184,210,20,"4b5452")
			block(x+5,168,170,16,"566464")
			block(x+68,239,45,79,"4b4038")
			if place=="market": block(x-8,230,196,16,"a65c45")
	person(115 + roundi(100*float(drawn_tiles.get("self",2))),307,"527589")
	person(490,300,"8b6548")
	var peers: Array = state.get("peers",[])
	for i in range(mini(peers.size(),5)):
		var x := 115 + roundi(100*float(drawn_tiles[int(peers[i].id)]))
		person(x,343,"956970")
		var title := str(peers[i].name)
		draw_string(ThemeDB.fallback_font,Vector2(x-8,341),title if not title.is_empty() else "同游者")
