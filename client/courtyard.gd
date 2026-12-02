extends Control

signal nearby_changed(role: String)
signal interacted(role: String)
signal match_changed
signal meditation_interrupted

const Actor = preload("res://courtyard_actor.gd")
const Journeys = preload("res://journeys.gd")
const TrailArt = preload("res://trail_art.gd")
const Sparring = preload("res://sparring.gd")
const ART := "res://art/quanzhen-courtyard.png"
const WORLD_SIZE := Vector2i(1000, 667)
const ENTRY := Vector2(350, 518)
const TEACHER := Vector2(350, 383)
const STUDENT := Vector2(745, 368)
const DUEL_ENTRY := Vector2(641, 430)
const SENIOR := Vector2(522, 334)
const ROUTE_POINTS := {
	"courtyard": {"sword_rack": Vector2(612, 368), "gate_out": Vector2(500, 558)},
	"trail": {"gate_in": Vector2(500, 207), "tomb_path": Vector2(173, 452), "market_path": Vector2(847, 422)},
	"tomb_room": {"leave_chamber": Vector2(300, 520)},
	"tomb": {"enter_chamber": Vector2(565, 391), "return_path": Vector2(296, 521)},
	"market": {"return_path": Journeys.MARKET_RETURN}
}
const MARKET_EXIT_TITLES := {
	"return_path": "← 回终南山",
	"huashan": "↖ 华山驿道",
	"jueqing_valley": "↑ 绝情谷山路",
	"xiangyang": "↓ 襄阳官道",
	"peach_island": "↘ 桃花岛渡口",
}
const ROUTE_TITLES := {"sword_rack": "全真兵器架", "enter_chamber": "推开石门", "leave_chamber": "出石室", "gate_out": "出全真山门", "gate_in": "回全真教内院",
	"tomb_path": "← 古墓山径", "market_path": "下山市街 →", "return_path": "返回山门外"}
const STREET_WALKERS := [
	[Vector2(175, 409), Vector2(602, 449), 0.10],
	[Vector2(187, 501), Vector2(702, 493), 0.73],
	[Vector2(366, 381), Vector2(783, 457), 0.45],
	[Vector2(312, 538), Vector2(791, 537), 0.35],
	[Vector2(484, 412), Vector2(877, 475), 0.95]
]
const RADIUS := 92.0
const SPEED := 232.0

var duel := Sparring.new()
var player: CharacterBody2D
var instructor: CharacterBody2D
var disciple: CharacterBody2D
var senior: CharacterBody2D
var visitor: CharacterBody2D
var scene := "courtyard"
var meditating := false
var nearby := ""
var action_pending := ""
var action_flash := 0.0
var input_blocked := false
var event_text := ""
var event_time := 0.0
const KEY_BINDINGS := {"walk_left": [KEY_A, KEY_LEFT], "walk_right": [KEY_D, KEY_RIGHT],
	"walk_up": [KEY_W, KEY_UP], "walk_down": [KEY_S, KEY_DOWN], "yard_interact": [KEY_E],
	"yard_strike": [KEY_J], "yard_guard": [KEY_K], "yard_dodge": [KEY_SPACE], "yard_leave": [KEY_ESCAPE]}

var canvas: TextureRect
var actors: Node2D
var floor_art: Sprite2D
var trail_art: Sprite2D
var scene_walls := {}
var route_layers := {}
var street_walkers: Array[CharacterBody2D] = []
const WHEEL_ENTRY := Vector2(861, 398)
var wheel_master: CharacterBody2D
var rival: CharacterBody2D
var wheel_warning := 0.0
var market_roll := RandomNumberGenerator.new()
var huashan_visits := 0
var huashan_demo := 0.0
var journey_people := {}
var route_points := {}
var street_time := 0.0
var arena: Line2D
var cue: Label


func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	var viewport := SubViewport.new()
	viewport.size = WORLD_SIZE
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	viewport.world_2d = World2D.new()
	add_child(viewport)
	canvas = TextureRect.new()
	canvas.texture = viewport.get_texture()
	canvas.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	canvas.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(canvas)
	var world := Node2D.new()
	viewport.add_child(world)
	floor_art = Sprite2D.new()
	floor_art.texture = load(ART)
	floor_art.centered = false
	floor_art.scale = Vector2(WORLD_SIZE) / floor_art.texture.get_size()
	world.add_child(floor_art)
	trail_art = TrailArt.new()
	world.add_child(trail_art)
	trail_art.hide()
	add_wall(world, Rect2(0, 0, 67, 667))
	add_wall(world, Rect2(932, 0, 68, 667))
	add_wall(world, Rect2(0, 0, 1000, 193))
	scene_walls["courtyard"] = [add_wall(world, Rect2(342, 192, 324, 47))]
	scene_walls["trail"] = [
		add_terrain(world, [Vector2(67, 191), Vector2(403, 191), Vector2(397, 280),
			Vector2(356, 302), Vector2(261, 380), Vector2(184, 387), Vector2(67, 419)]),
		add_terrain(world, [Vector2(590, 193), Vector2(840, 193), Vector2(856, 305),
			Vector2(826, 355), Vector2(763, 386), Vector2(668, 359), Vector2(593, 281)])
	]
	scene_walls["tomb"] = [
		add_terrain(world, [Vector2(67, 192), Vector2(932, 192), Vector2(932, 418),
			Vector2(750, 363), Vector2(651, 342), Vector2(625, 285), Vector2(377, 285),
			Vector2(349, 353), Vector2(141, 389), Vector2(67, 423)])
	]
	scene_walls["market"] = [
		add_terrain(world, [Vector2(67, 192), Vector2(932, 192), Vector2(932, 390),
			Vector2(646, 343), Vector2(475, 303), Vector2(295, 297), Vector2(154, 329), Vector2(67, 344)])
	]
	set_scene_collision()
	add_wall(world, Rect2(0, 586, 1000, 81))
	arena = Line2D.new()
	arena.width = 3
	arena.default_color = Color("#f4d496a8")
	arena.closed = true
	for i in 64:
		var direction := Vector2.from_angle(float(i) * TAU / 64)
		arena.add_point(Vector2(708, 381) + direction * Vector2(147, 116))
	arena.hide()
	world.add_child(arena)
	actors = Node2D.new()
	actors.y_sort_enabled = true
	world.add_child(actors)
	player = add_actor("player", ENTRY, "杨过")
	instructor = add_actor("instructor", TEACHER, "师父 · 全真教习")
	disciple = add_actor("disciple", STUDENT, "明远师兄 · 陪练")
	senior = add_actor("senior", SENIOR, "清和师兄 · 教剑")
	visitor = add_actor("visitor", Vector2(-100, -100), "")
	visitor.hide()
	for i in STREET_WALKERS.size():
		var walker := add_actor("merchant" if i % 2 == 0 else "traveller", Vector2.ZERO, "")
		walker.collision_layer = 0
		walker.collision_mask = 0
		walker.visual_scale = 0.78 + float(i % 3) * 0.07
		walker.hide()
		street_walkers.append(walker)
	wheel_master = add_actor("wheel_master", WHEEL_ENTRY, "金轮法王")
	set_actor_location(wheel_master, WHEEL_ENTRY, false)
	rival = disciple
	for npc in Journeys.PEOPLE:
		var person: Array = Journeys.PEOPLE[npc]
		var actor := add_actor(npc, person[2], person[0])
		set_actor_location(actor, person[2], false)
		actor.collision_layer = 0
		actor.collision_mask = 0
		journey_people[npc] = actor
	route_points = ROUTE_POINTS.duplicate(true)
	for place in Journeys.PLACES:
		route_points["market"][place] = Journeys.MARKET_ROUTES[place]
		route_points[place] = {"return_market": Journeys.RETURN_POINT}
	for event in Journeys.LANDMARKS:
		var landmark: Array = Journeys.LANDMARKS[event]
		route_points[landmark[0]][event] = landmark[1]
	for area in route_points:
		var layer := Node2D.new()
		world.add_child(layer)
		for role in route_points[area]:
			add_marker(layer, route_points[area][role], marker_title(area, role))
		if area == "courtyard":
			var rack: Vector2 = route_points[area]["sword_rack"]
			for offset in [-18, 0, 18]:
				var blade := Line2D.new()
				blade.width = 4
				blade.default_color = Color("#cfaa74")
				blade.points = PackedVector2Array([rack + Vector2(offset, -45), rack + Vector2(offset + 5, -10)])
				layer.add_child(blade)
				var hilt := Line2D.new()
				hilt.width = 3
				hilt.default_color = Color("#614333")
				hilt.points = PackedVector2Array([rack + Vector2(offset - 6, -37), rack + Vector2(offset + 7, -38)])
				layer.add_child(hilt)
		layer.visible = scene == area
		route_layers[area] = layer
	cue = Label.new()
	cue.add_theme_font_size_override("font_size", 19)
	cue.add_theme_color_override("font_color", Color("#fff2c8"))
	cue.add_theme_color_override("font_shadow_color", Color("#321710"))
	cue.add_theme_constant_override("shadow_offset_x", 2)
	cue.add_theme_constant_override("shadow_offset_y", 2)
	cue.hide()
	world.add_child(cue)
	register_actions()
	resized.connect(fit_world)
	fit_world()
	update_nearby()


func fit_world() -> void:
	var ratio := minf(size.x / WORLD_SIZE.x, size.y / WORLD_SIZE.y)
	if ratio <= 0:
		return
	# Keep the view and physics in design pixels. The container scales together with them.
	canvas.size = Vector2(WORLD_SIZE)
	canvas.scale = Vector2.ONE * ratio
	canvas.position = (size - Vector2(WORLD_SIZE) * ratio) * 0.5


func register_actions() -> void:
	for action_name in KEY_BINDINGS:
		if InputMap.has_action(action_name):
			continue
		InputMap.add_action(action_name)
		for key_code in KEY_BINDINGS[action_name]:
			var binding := InputEventKey.new()
			binding.physical_keycode = key_code
			InputMap.action_add_event(action_name, binding)


func add_actor(role: String, at: Vector2, title: String) -> CharacterBody2D:
	var body := Actor.new()
	body.role = role
	body.position = at
	body.motion_mode = CharacterBody2D.MOTION_MODE_FLOATING
	body.collision_layer = 2
	body.collision_mask = 3
	var hitbox := CollisionShape2D.new()
	var shape := CircleShape2D.new()
	shape.radius = 18
	hitbox.shape = shape
	body.add_child(hitbox)
	actors.add_child(body)
	if title.is_empty() and role in ["merchant", "traveller"]:
		return body
	var tag := Label.new()
	tag.text = title
	tag.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	tag.position = Vector2(-65, 18)
	tag.size.x = 130
	tag.add_theme_font_override("font", get_theme_default_font())
	tag.add_theme_font_size_override("font_size", 18)
	tag.add_theme_color_override("font_color", Color("#fff3d8"))
	var background := StyleBoxFlat.new()
	background.bg_color = Color("#26332ae8") if role != "player" else Color("#73362de8")
	background.content_margin_top = 2
	background.content_margin_bottom = 2
	tag.add_theme_stylebox_override("normal", background)
	body.add_child(tag)
	tag.name = "Title"
	return body


func marker_title(area: String, role: String) -> String:
	if area == "market" and MARKET_EXIT_TITLES.has(role):
		return MARKET_EXIT_TITLES[role]
	if Journeys.LANDMARKS.has(role):
		return Journeys.LANDMARKS[role][2]
	if Journeys.PLACES.has(role):
		return Journeys.PLACES[role][1]
	return ROUTE_TITLES.get(role, "回市集")


func add_marker(parent: Node2D, at: Vector2, title: String) -> Label:
	var tag := Label.new()
	tag.text = title
	tag.position = at - Vector2(62, 12)
	tag.size.x = 124
	tag.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	tag.add_theme_font_override("font", get_theme_default_font())
	tag.add_theme_font_size_override("font_size", 18)
	tag.add_theme_color_override("font_color", Color("#f8df9c"))
	var board := StyleBoxFlat.new()
	board.bg_color = Color("#2c3027e8")
	board.set_border_width_all(1)
	board.border_color = Color("#ae935e")
	board.content_margin_top = 4
	board.content_margin_bottom = 4
	tag.add_theme_stylebox_override("normal", board)
	parent.add_child(tag)
	return tag


func add_wall(parent: Node2D, rect: Rect2) -> StaticBody2D:
	var wall := StaticBody2D.new()
	wall.position = rect.get_center()
	var box := RectangleShape2D.new()
	box.size = rect.size
	var collider := CollisionShape2D.new()
	collider.shape = box
	wall.add_child(collider)
	parent.add_child(wall)
	return wall


func add_terrain(parent: Node2D, points: Array) -> StaticBody2D:
	var terrain := StaticBody2D.new()
	var collider := CollisionPolygon2D.new()
	collider.polygon = PackedVector2Array(points)
	terrain.add_child(collider)
	parent.add_child(terrain)
	return terrain


func set_scene_collision() -> void:
	for area in scene_walls:
		for wall in scene_walls[area]:
			wall.set_deferred("collision_layer", 1 if area == scene else 0)


func show_scene(destination: String) -> void:
	if destination == scene:
		return
	var origin := scene
	discard_duel_visuals()
	rival = disciple
	route_layers[origin].hide()
	scene = destination
	var home := scene == "courtyard"
	duel.leave()
	discard_duel_visuals()
	floor_art.visible = home
	trail_art.visible = not home
	if not home:
		trail_art.show_scene(scene)
	set_scene_collision()
	set_actor_location(instructor, TEACHER, home)
	set_actor_location(disciple, STUDENT, home)
	set_actor_location(senior, SENIOR, home)
	set_actor_location(visitor, Vector2(585, 386) if scene == "tomb_room" else Vector2(737, 392),
		scene in ["tomb_room", "market"])
	visitor.role = "longnu" if scene == "tomb_room" else "tea_keeper"
	visitor.get_node("Title").text = "小龙女" if scene == "tomb_room" else "茶铺掌柜"
	huashan_demo = 0.0
	var summit_encounter := 0
	if scene == "huashan":
		huashan_visits += 1
		if huashan_visits > 1:
			summit_encounter = market_roll.randi_range(0, 2)
	for npc in journey_people:
		var person: Array = Journeys.PEOPLE[npc]
		var visible_here: bool = scene == person[1]
		if scene == "huashan":
			visible_here = visible_here and not (npc == "ouyang" and summit_encounter == 1) \
				and not (npc == "hong" and summit_encounter == 2)
		set_actor_location(journey_people[npc], person[2], visible_here)
		journey_people[npc].action = "idle"
	set_actor_location(wheel_master, WHEEL_ENTRY, scene == "market" and market_roll.randi_range(1, 12) == 1)
	wheel_warning = 0
	for walker in street_walkers:
		walker.visible = scene == "market"
		if scene == "market":
			walker.role = ["visitor", "senior", "disciple"][market_roll.randi_range(0, 2)]
	route_layers[scene].show()
	player.position = spawn_at(origin)
	player.facing = Vector2.UP if scene != "trail" or origin != "courtyard" else Vector2.DOWN
	player.velocity = Vector2.ZERO
	player.reset_physics_interpolation()
	update_nearby()
	match_changed.emit()


func spawn_at(origin: String) -> Vector2:
	match scene:
		"courtyard":
			return Vector2(500, 514)
		"trail":
			match origin:
				"tomb": return Vector2(291, 456)
				"market": return Vector2(757, 456)
				_: return Vector2(500, 286)
		"market":
			return Journeys.MARKET_ARRIVALS.get(origin, Vector2(209, 518))
		_:
			return Vector2(305, 528) if Journeys.PLACES.has(scene) else Vector2(446, 511)


func update_street(delta: float) -> void:
	street_time += delta
	for i in street_walkers.size():
		var lane: Array = STREET_WALKERS[i]
		var walker := street_walkers[i]
		var progress := float(lane[2]) + street_time / (18.0 + i)
		var stride := pingpong(progress, 1.0)
		var from: Vector2 = lane[0]
		var to: Vector2 = lane[1]
		walker.position = from.lerp(to, stride)
		walker.facing = from.direction_to(to) * (1.0 if fposmod(progress, 2.0) < 1.0 else -1.0)
		walker.moving = true


func set_actor_location(actor: CharacterBody2D, at: Vector2, present: bool) -> void:
	actor.visible = present
	actor.position = at if present else Vector2(-100, -100)
	actor.reset_physics_interpolation()


func _input(event: InputEvent) -> void:
	if input_blocked:
		return
	if event.is_action_pressed("yard_interact") and not event.is_echo():
		if duel.state != "active" and not nearby.is_empty():
			interacted.emit(nearby)
			get_viewport().set_input_as_handled()
	if duel.state != "active":
		return
	if event.is_action_pressed("yard_leave"):
		leave_duel()
		get_viewport().set_input_as_handled()
		return
	for button_name in ["strike", "guard", "dodge"]:
		if event.is_action_pressed("yard_" + button_name) and not event.is_echo():
			action_pending = button_name
			get_viewport().set_input_as_handled()
			return


func show_huashan_demo() -> void:
	if scene == "huashan":
		huashan_demo = 3.0


func _physics_process(delta: float) -> void:
	if player == null:
		return
	if scene == "market":
		update_street(delta)
		if wheel_master.visible and duel.state == "idle":
			if player.position.distance_to(wheel_master.position) < 118:
				if wheel_warning == 0:
					wheel_warning = 1.25
					cue.position = wheel_master.position + Vector2(-62, -91)
					cue.text = "五轮相鸣 · 速避"
					cue.show()
				wheel_warning -= delta
				if wheel_warning <= 0:
					cue.hide()
					rival = wheel_master
					duel.start(175.0, 32.0)
					match_changed.emit()
			else:
				wheel_warning = 0
				cue.hide()
	if huashan_demo > 0:
		huashan_demo = maxf(0, huashan_demo - delta)
		for npc in ["hong", "ouyang"]:
			var actor: CharacterBody2D = journey_people[npc]
			actor.facing = Vector2.RIGHT if npc == "hong" else Vector2.LEFT
			var step := int(huashan_demo * 4) % 4
			actor.action = "strike" if step == (1 if npc == "hong" else 3) else "idle"
	var direction := Vector2.ZERO
	if not input_blocked:
		direction = Input.get_vector("walk_left", "walk_right", "walk_up", "walk_down")
	if not direction.is_zero_approx() and duel.state in ["won", "lost"]:
		leave_duel()
	if meditating:
		if not direction.is_zero_approx():
			meditation_interrupted.emit()
		direction = Vector2.ZERO
	if duel.state == "active":
		step_duel(delta, direction)
	else:
		move_actor(player, direction * SPEED)
		player.action = "meditate" if meditating else "idle"
	update_nearby()


func move_actor(body: CharacterBody2D, speed: Vector2) -> void:
	body.velocity = speed
	body.move_and_slide()
	body.moving = body.get_real_velocity().length_squared() > 4.0
	if speed.length_squared() > 1.0:
		body.facing = speed.normalized()


func update_nearby() -> void:
	var role := ""
	if duel.state != "active":
		var spots: Dictionary = route_points[scene].duplicate()
		if scene == "courtyard":
			spots.merge({"instructor": instructor.position, "disciple": disciple.position, "senior": senior.position})
		elif visitor.visible:
			spots["visitor"] = visitor.position
		for npc in journey_people:
			if journey_people[npc].visible:
				spots[npc] = journey_people[npc].position
		var distance := RADIUS
		for at in spots:
			var gap: float = player.position.distance_to(spots[at])
			if gap <= distance:
				distance = gap
				role = at
	instructor.highlighted = role == "instructor"
	disciple.highlighted = role == "disciple"
	senior.highlighted = role == "senior"
	visitor.highlighted = role == "visitor"
	if nearby != role:
		nearby = role
		nearby_changed.emit(role)


func start_duel() -> void:
	rival = disciple
	player.position = DUEL_ENTRY
	disciple.position = STUDENT
	duel.start()
	event_text = ""
	event_time = 0.0
	action_pending = ""
	arena.show()
	match_changed.emit()


func leave_duel() -> void:
	duel.leave()
	discard_duel_visuals()
	if rival == wheel_master:
		set_actor_location(wheel_master, WHEEL_ENTRY, false)
		rival = disciple
	else:
		disciple.position = STUDENT
	update_nearby()
	match_changed.emit()


func discard_duel_visuals() -> void:
	player.action = "idle"
	rival.action = "idle"
	rival.moving = false
	cue.hide()
	arena.hide()
	action_pending = ""


func step_duel(delta: float, direction: Vector2) -> void:
	var action := action_pending
	action_pending = ""
	var update: Dictionary = duel.step(delta, player.position, rival.position, action)
	var event: String = update.get("event", "")
	if event in ["hit", "jade_hit", "huashan_hit", "miss", "guard", "dodge"] and duel.state == "active":
		action_flash = 0.17
		player.action = {"jade_hit": "jade_strike", "huashan_hit": "huashan_strike"}.get(event, action)
	action_flash = maxf(0.0, action_flash - delta)
	if action_flash == 0:
		player.action = "idle"
	var dash := direction if direction != Vector2.ZERO else Vector2(player.facing)
	if duel.dodge_time > 0:
		move_actor(player, dash * SPEED * 1.65)
	else:
		move_actor(player, direction * SPEED * (0.62 if duel.guard_time > 0 else 1.0))
	move_actor(rival, update.get("opponent_velocity", Vector2.ZERO))
	rival.facing = rival.position.direction_to(player.position)
	rival.action = "strike" if duel.opponent_phase == "windup" else "idle"
	cue.visible = duel.opponent_phase == "windup"
	cue.position = rival.position + Vector2(-36, -91)
	cue.text = "龙象般若功" if rival == wheel_master else "对手蓄势"
	event_time = maxf(0.0, event_time - delta)
	if event_time <= 0:
		event_text = ""
	if not event.is_empty() and event != "windup":
		event_text = event
		event_time = 0.65
	if duel.state != "active":
		discard_duel_visuals()
		update_nearby()
	match_changed.emit()
