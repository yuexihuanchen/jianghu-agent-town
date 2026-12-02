extends CharacterBody2D
## Compact, original courtyard characters. The node origin is at the character's feet.

const INK := Color("#212928")
const SHOE := Color("#22282b")
const SHOE_LIGHT := Color("#586059")
const SKIN := Color("#e0ad7c")
const SKIN_SHADE := Color("#b67958")
const HAIR := Color("#241e1a")
const HAIR_LIGHT := Color("#4a3830")

const PALETTES := {
	"player": [Color("#355974"), Color("#253849"), Color("#7198a6"), Color("#eee3c6"), Color("#b6d6d4")],
	"instructor": [Color("#726b60"), Color("#303d42"), Color("#9b9689"), Color("#f0dcc3"), Color("#e5bc6d")],
	"disciple": [Color("#964b3d"), Color("#5d3433"), Color("#cb7f61"), Color("#ecd5a8"), Color("#efab7a")],
	"senior": [Color("#526846"), Color("#303e37"), Color("#8b9d73"), Color("#f0e4c6"), Color("#c1c88c")],
	"longnu": [Color("#f4f1e9"), Color("#c9cecf"), Color("#eef9f7"), Color("#fcf8ef"), Color("#cbd5da")],
	"wheel_master": [Color("#935735"), Color("#4a2828"), Color("#d4a659"), Color("#f1d8ae"), Color("#d9ab65")],
	"visitor": [Color("#74676e"), Color("#453945"), Color("#9f8897"), Color("#eee1c8"), Color("#c1afb9")],
	"merchant": [Color("#866b48"), Color("#53402d"), Color("#b39766"), Color("#f1e0c0"), Color("#bf8d57")],
	"traveller": [Color("#52615e"), Color("#343e40"), Color("#7f9286"), Color("#e8d9bc"), Color("#b0b9a5")],
	"hong": [Color("#806b4c"), Color("#493b2e"), Color("#a88d65"), Color("#e4d3af"), Color("#d3bd80")],
	"ouyang": [Color("#d0c9b7"), Color("#555565"), Color("#e2dbca"), Color("#eee3cd"), Color("#958b9d")],
	"gongsun": [Color("#628860"), Color("#344e40"), Color("#a3bc8c"), Color("#e9e7ca"), Color("#d0d99c")],
	"guzhu": [Color("#4a6c58"), Color("#253c34"), Color("#82a38b"), Color("#e6d7b9"), Color("#bdab74")],
	"valley_guest": [Color("#756459"), Color("#493b38"), Color("#a88a75"), Color("#d8ccb7"), Color("#aaa192")],
	"guo": [Color("#385d6d"), Color("#263c4a"), Color("#688f99"), Color("#e7d2a6"), Color("#c7a96b")],
	"huang": [Color("#b78a51"), Color("#674837"), Color("#deb477"), Color("#f5e6b2"), Color("#d7bc6d")],
	"boatman": [Color("#637674"), Color("#343f43"), Color("#8d9f98"), Color("#dad4b8"), Color("#c0ad75")],
	"yaoshi": [Color("#426f70"), Color("#2a454d"), Color("#6da0a1"), Color("#e5debf"), Color("#97c4b8")],
	"porter": [Color("#8b705e"), Color("#504136"), Color("#b2997a"), Color("#e2d5b6"), Color("#aeac83")],
}

var wooden_sword := false
var role := "player"
var facing := Vector2.DOWN
var moving := false
var action := "idle"
var visual_scale := 1.0
var highlighted := false

var walk_phase := 0.0
var pose_clock := 0.0
var previous_action := "idle"


func _process(delta: float) -> void:
	if action != previous_action:
		pose_clock = 0.0
		previous_action = action
	pose_clock += delta
	if moving:
		walk_phase = fmod(walk_phase + delta * 12.0, TAU)
	else:
		walk_phase = 0.0
	queue_redraw()


func _draw() -> void:
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE * visual_scale)
	var palette: Array = PALETTES.get(role, PALETTES["player"])
	var stride := sin(walk_phase) * (4.0 if moving else 0.0)
	var bob := -absf(stride) * 0.37
	var lean := clampf(facing.x, -1.0, 1.0)
	var back := facing.y < -0.45
	var body := Vector2(lean * 1.8, bob)

	if action == "dodge":
		body.x += lean * 5.5
		body.y += 2.0
	elif action == "guard":
		body.y += 1.5
	elif action == "hit":
		body.x -= lean * 3.0
	elif action == "meditate":
		body.y += 10.0

	if action == "huashan_strike":
		draw_arc(body + Vector2(0, -22), 31, -0.8, 1.4, 24, Color("#e8c684"), 3, true)
	if action == "jade_strike":
		draw_arc(body + Vector2(0, -24), 34, -2.8, 0.7, 24, Color("#99eee2"), 3, true)
	if role == "wheel_master":
		for i in 5:
			var center := body + Vector2(-15 + i * 7, -26 - absf(i - 2) * 2)
			draw_arc(center, 6.5, 0, TAU, 12, Color("#d8ab54").lerp(Color("#a6aaad"), i / 4.0), 2, true)
	ground(palette[4])
	if action == "meditate":
		draw_arc(Vector2(0, -8), 26, pose_clock, pose_clock + 4.6, 24, Color("#d6e7a9b0"), 2, true)
	boots(stride, lean)
	robe(body, palette, back)
	sleeves(body, palette, lean)
	face(body + Vector2(lean * 1.5, -53.5), lean, back, palette[4])
	draw_travel_detail(body)
	if action == "hit":
		draw_arc(body + Vector2(0.0, -28.0), 22.0, -2.2, 0.6, 12, Color("#ffdf9c"), 2.4, true)


func draw_travel_detail(body: Vector2) -> void:
	match role:
		"hong":
			draw_line(body+Vector2(18,-43),body+Vector2(24,-4),Color("#526845"),4,true)
			draw_circle(body+Vector2(-17,-32),6,Color("#9c763e"))
		"ouyang":
			draw_line(body+Vector2(19,-51),body+Vector2(22,-4),Color("#5b493e"),4,true)
			draw_arc(body+Vector2(17,-50),5,-2.6,1.0,12,Color("#8d795a"),2,true)
		"yaoshi":
			draw_line(body+Vector2(11,-31),body+Vector2(22,-45),Color("#87ad8e"),4,true)
		"boatman":
			shape(body,[Vector2(-18,-57),Vector2(0,-72),Vector2(18,-57)],Color("#bda46d"))
		"porter":
			draw_line(body+Vector2(-21,-46),body+Vector2(22,-40),Color("#9f8153"),3,true)
		"guo":
			draw_line(body+Vector2(-12,-45),body+Vector2(12,-33),Color("#9f8153"),3,true)
		"gongsun":
			draw_circle(body+Vector2(6,-65),5,HAIR)
			draw_line(body+Vector2(2,-64),body+Vector2(13,-61),Color("#c9d5a1"),2,true)
		"huang":
			draw_circle(body+Vector2(0,-65),6,HAIR)
			draw_line(body+Vector2(-9,-65),body+Vector2(9,-65),Color("#e3bf76"),2,true)


func ground(accent: Color) -> void:
	draw_set_transform(Vector2.ZERO, 0.0, Vector2(visual_scale, visual_scale * 0.40))
	draw_circle(Vector2(0.0, -0.6), 20.0, Color("#22282055"), true, -1.0, true)
	if highlighted or role == "player":
		var ink := Color(accent, 0.9 if highlighted else 0.67)
		draw_arc(Vector2.ZERO, 22.0, 0.0, TAU, 44, ink, 1.8, true)
	draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE * visual_scale)


func boots(stride: float, lean: float) -> void:
	for i in [-1, 1]:
		var foot := Vector2(i * 6.0 + lean * stride * i * 0.53, stride * i)
		draw_line(foot + Vector2(0, -13), foot + Vector2(0, -4), INK, 6.5, true)
		shape(foot, [Vector2(-4, -5), Vector2(3, -5), Vector2(5, -1), Vector2(4, 1), Vector2(-5, 1)], SHOE)
		draw_line(foot + Vector2(-2.5, -2.0), foot + Vector2(2.5, -2.0), SHOE_LIGHT, 1.0, true)


func robe(body: Vector2, palette: Array, back: bool) -> void:
	var fabric: Color = palette[0]
	var hem: Color = palette[1]
	var seam: Color = palette[2]
	var collar: Color = palette[3]
	var accent: Color = palette[4]
	var skirt_end: float = -8.0 if role == "player" else -6.0
	shape(body, [Vector2(-9, -32), Vector2(9, -32), Vector2(15, skirt_end - 1.0),
		Vector2(6, skirt_end + 0.5), Vector2(0, skirt_end - 1.5), Vector2(-9, skirt_end + 0.8),
		Vector2(-15, skirt_end - 0.3)], hem)
	shape(body, [Vector2(-8, -31), Vector2(5, -31), Vector2(3, skirt_end),
		Vector2(-10, skirt_end - 1.5), Vector2(-14, skirt_end - 1.3)], fabric, false)
	draw_line(body + Vector2(1, -29), body + Vector2(-3, skirt_end - 1.5), seam, 1.15, true)
	draw_line(body + Vector2(10.5, skirt_end - 3.0), body + Vector2(4.0, skirt_end - 1.4), seam, 1.0, true)
	shape(body, [Vector2(-13, -45), Vector2(-7, -48), Vector2(7, -48),
		Vector2(14, -43), Vector2(10, -29), Vector2(-11, -29)], fabric)
	shape(body, [Vector2(0, -44), Vector2(13, -43), Vector2(10, -31),
		Vector2(0, -29), Vector2(-3, -36)], hem, false)
	draw_line(body + Vector2(-11, -42), body + Vector2(-8, -46), seam, 1.1, true)
	if back:
		draw_line(body + Vector2(-8, -45), body + Vector2(8, -45), collar, 2.0, true)
		draw_line(body + Vector2(0, -43), body + Vector2(1, -31), seam, 1.25, true)
	else:
		draw_line(body + Vector2(-7, -47), body + Vector2(5, -36), collar, 3.4, true)
		draw_line(body + Vector2(7, -47), body + Vector2(-8, -32), collar, 3.0, true)
	draw_line(body + Vector2(-11, -29), body + Vector2(10, -29), INK, 5.0, true)
	draw_line(body + Vector2(-10, -29), body + Vector2(9, -29), accent, 1.7, true)
	if not back:
		draw_circle(body + Vector2(1, -29), 2.5, accent, true, -1.0, true)
		draw_line(body + Vector2(1, -27), body + Vector2(4, -18), accent, 1.3, true)
	if role == "instructor":
		draw_line(body + Vector2(-13, -46), body + Vector2(-9, -12), collar, 1.9, true)
		draw_line(body + Vector2(11, -44), body + Vector2(10, -12), collar, 1.9, true)
	elif role == "disciple":
		draw_line(body + Vector2(-10, -41), body + Vector2(-8, -39), accent, 1.6, true)
		draw_line(body + Vector2(7, -41), body + Vector2(9, -39), accent, 1.6, true)


func sleeves(body: Vector2, palette: Array, lean: float) -> void:
	var fabric: Color = palette[0]
	var hem: Color = palette[1]
	var seam: Color = palette[2]
	var ink: Color = palette[4]
	var target := facing.normalized()
	if target == Vector2.ZERO:
		target = Vector2.DOWN
	var dominant := 1 if target.x >= -0.1 else -1
	var stride := sin(walk_phase) * (2.4 if moving else 0.0)
	for i in [-1, 1]:
		var shoulder := body + Vector2(i * 10.0, -42.0)
		var hand := body + Vector2(i * 16.0 + lean, -29.0 + i * stride)
		if action == "guard":
			hand = body + Vector2(i * 7.0 + lean * 3.0, -39.0)
		elif action in ["strike", "jade_strike", "huashan_strike"] and i == dominant:
			hand = body + Vector2(0.0, -36.0) + target * 34.0
		elif action == "dodge":
			hand = body + Vector2(i * 19.0 - lean * 4.0, -33.0)
		var delta := hand - shoulder
		var across := Vector2(-delta.y, delta.x).normalized()
		var elbow := shoulder + delta * 0.48
		var arm := PackedVector2Array([shoulder + across * 5.0, elbow + across * 6.6,
			hand + across * 4.3, hand - across * 4.7, elbow - across * 5.2, shoulder - across * 5.1])
		solid_polygon(arm, fabric)
		draw_line(elbow + across * 4.6, shoulder + across * 3.9, seam, 1.0, true)
		draw_line(hand + across * 4.2, hand - across * 4.3, hem, 3.1, true)
		draw_circle(hand + delta.normalized() * 2.1, 3.1, INK, true, -1.0, true)
		draw_circle(hand + delta.normalized() * 2.6, 2.2, SKIN, true, -1.0, true)
		if wooden_sword and i == dominant:
			var tip := hand + Vector2(signf(facing.x) if absf(facing.x) > 0.1 else 1.0, -1.6) * 13.0
			draw_line(hand, tip, Color("#c6955b"), 3, true)
		if action in ["strike", "jade_strike", "huashan_strike"] and i == dominant and pose_clock < 0.25:
			var radius := 9.0 + pose_clock * 20.0
			draw_arc(hand + target * 4.0, radius, target.angle() - 0.9, target.angle() + 0.9,
				12, Color(ink, 0.94), 2.0, true)
	if action == "guard":
		var center := body + Vector2(lean * 6.0, -34.0)
		draw_arc(center, 21.0, target.angle() - 1.15, target.angle() + 1.15, 20,
			Color(ink, 0.8), 2.0, true)


func face(head: Vector2, lean: float, back: bool, accent: Color) -> void:
	draw_circle(head + Vector2(0, -9), 7.0, INK, true, -1.0, true)
	draw_circle(head + Vector2(0, -10), 5.1, HAIR_LIGHT, true, -1.0, true)
	shape(head, [Vector2(-7, -7), Vector2(0, -11), Vector2(6, -8), Vector2(9, -2),
		Vector2(7, 5), Vector2(3, 8), Vector2(-3, 8), Vector2(-8, 4), Vector2(-9, -1)],
		HAIR if back else SKIN)
	shape(head, [Vector2(-8, -4), Vector2(-6, -8), Vector2(0, -10), Vector2(7, -8),
		Vector2(9, -3), Vector2(6, 0), Vector2(2, -4), Vector2(-4, -1), Vector2(-7, 2)], HAIR, false)
	draw_line(head + Vector2(-5, -6), head + Vector2(4, -7), HAIR_LIGHT, 1.1, true)
	if role == "instructor":
		draw_line(head + Vector2(-6, -10), head + Vector2(7, -13), accent, 2.0, true)
	if back:
		draw_line(head + Vector2(-5, 4), head + Vector2(5, 4), HAIR_LIGHT, 1.3, true)
		return
	var eye := head + Vector2(lean * 4.0, 1.2)
	draw_circle(eye + Vector2(2, -0.4), 0.8, INK, true, -1.0, true)
	if absf(lean) < 0.73:
		draw_circle(eye + Vector2(-2.4, -0.4), 0.8, INK, true, -1.0, true)
	draw_line(eye + Vector2(-1.0, 3.7), eye + Vector2(2.0, 3.5), SKIN_SHADE, 1.0, true)
	if role == "instructor":
		shape(head + Vector2(lean * 2.0, 0.0),
			[Vector2(-5, 3), Vector2(1, 6), Vector2(5, 3), Vector2(4, 9), Vector2(1, 16), Vector2(-3, 11)],
			Color("#c8beb1"))
		draw_line(head + Vector2(-1, 8), head + Vector2(1, 13), Color("#ede5d6"), 1.2, true)


func shape(offset: Vector2, points: Array[Vector2], color: Color, edge := true) -> void:
	var path := PackedVector2Array()
	for point in points:
		path.append(offset + point)
	solid_polygon(path, color, edge)


func solid_polygon(path: PackedVector2Array, color: Color, edge := true) -> void:
	draw_colored_polygon(path, color)
	if edge:
		var outline := path.duplicate()
		outline.append(path[0])
		draw_polyline(outline, INK, 1.6, true)
