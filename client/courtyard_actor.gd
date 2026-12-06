extends CharacterBody2D
## Compact, differentiated Song-era martial arts characters. Origin is at the character's feet.

const INK := Color("#212928")
const SHOE := Color("#22282b")
const SHOE_LIGHT := Color("#586059")
const SKIN := Color("#e0ad7c")
const SKIN_SHADE := Color("#b67958")
const HAIR := Color("#241e1a")
const HAIR_LIGHT := Color("#4a3830")
const WHITE_HAIR := Color("#e6e2d8")
const WHITE_HAIR_SHADE := Color("#bfb9ac")

# [fabric, hem, seam, collar, accent]
const PALETTES := {
	"player": [Color("#355974"), Color("#253849"), Color("#7198a6"), Color("#eee3c6"), Color("#b6d6d4")],
	"instructor": [Color("#726b60"), Color("#303d42"), Color("#9b9689"), Color("#f0dcc3"), Color("#e5bc6d")],
	"disciple": [Color("#964b3d"), Color("#5d3433"), Color("#cb7f61"), Color("#ecd5a8"), Color("#efab7a")],
	"senior": [Color("#526846"), Color("#303e37"), Color("#8b9d73"), Color("#f0e4c6"), Color("#c1c88c")],
	"longnu": [Color("#f4f1e9"), Color("#c9cecf"), Color("#eef9f7"), Color("#fcf8ef"), Color("#9ee0d8")],
	"wheel_master": [Color("#935735"), Color("#4a2828"), Color("#d4a659"), Color("#f1d8ae"), Color("#e2b45e")],
	"hong": [Color("#486944"), Color("#2e422c"), Color("#7a996e"), Color("#dfd0b2"), Color("#c95a3c")],
	"ouyang": [Color("#6a5b7b"), Color("#3d334c"), Color("#9e8cb2"), Color("#ece4f2"), Color("#d3b5ea")],
	"guo": [Color("#39554d"), Color("#233631"), Color("#638075"), Color("#e8d6b3"), Color("#b5483a")],
	"huang": [Color("#3f7b80"), Color("#275257"), Color("#76b4b8"), Color("#f4ead2"), Color("#94e0c8")],
	"yaoshi": [Color("#3c6e62"), Color("#254740"), Color("#6ba393"), Color("#ecf2e6"), Color("#8ce0bf")],
	"gongsun": [Color("#4f875e"), Color("#2f583b"), Color("#86bf92"), Color("#f5efe0"), Color("#d8676e")],
	"guzhu": [Color("#4c3357"), Color("#2b1c33"), Color("#8c6b96"), Color("#e4cfa0"), Color("#d8b05b")],
	"valley_guest": [Color("#75685a"), Color("#4a4036"), Color("#a19180"), Color("#e6dcc8"), Color("#cbb9a1")],
	"porter": [Color("#877355"), Color("#564631"), Color("#b39b78"), Color("#ebe0cb"), Color("#d6c29d")],
	"merchant": [Color("#7b5438"), Color("#4a3120"), Color("#b08159"), Color("#f2dfb8"), Color("#dba958")],
	"boatman": [Color("#675d45"), Color("#3e3727"), Color("#948766"), Color("#dcd1b5"), Color("#b8ad82")],
	"visitor": [Color("#6e533e"), Color("#423022"), Color("#9d7b5e"), Color("#eee1c8"), Color("#d4ab79")],
	"traveller": [Color("#52615e"), Color("#343e40"), Color("#7f9286"), Color("#e8d9bc"), Color("#b0b9a5")],
}

var wooden_sword := false
var role := "player"
var facing := Vector2.DOWN
var moving := false
var action := "idle"
var visual_scale := 1.0
var highlighted := false
var beacon := ""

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
			var center := body + Vector2(-16 + i * 8, -28 - absf(i - 2) * 2.5)
			draw_arc(center, 7.0, 0, TAU, 14, Color("#e6b655").lerp(Color("#9aa0a6"), i / 4.0), 2.2, true)
	ground(palette[4])
	if action == "meditate":
		draw_arc(Vector2(0, -8), 26, pose_clock, pose_clock + 4.6, 24, Color("#d6e7a9b0"), 2, true)
	boots(stride, lean)
	robe(body, palette, back)
	draw_role_props(body, palette, lean)
	sleeves(body, palette, lean)
	face(body + Vector2(lean * 1.5, -53.5), lean, back, palette[4])
	if action == "hit":
		draw_arc(body + Vector2(0.0, -28.0), 22.0, -2.2, 0.6, 12, Color("#ffdf9c"), 2.4, true)
	if not beacon.is_empty():
		draw_beacon(body)


func draw_beacon(body: Vector2) -> void:
	var float_y := sin(Time.get_ticks_msec() * 0.006) * 2.8
	var top := body + Vector2(0.0, -76.0 + float_y)
	var bg := Color("#b84330")
	var fg := Color("#fff5d6")
	var ring := Color("#f1cc78")
	if beacon == "◆":
		bg = Color("#2f685c")
		ring = Color("#92e0cf")
	elif beacon == "✓":
		bg = Color("#4c6c4e")
		ring = Color("#b9dfb2")
	elif beacon == "⚔":
		bg = Color("#8f2424")
		ring = Color("#f6a46b")
	draw_circle(top, 11.5, ring, true, -1.0, true)
	draw_circle(top, 9.5, bg, true, -1.0, true)
	if beacon == "◆":
		shape(top, [Vector2(0, -5), Vector2(4.5, 0), Vector2(0, 5), Vector2(-4.5, 0)], fg, false)
	elif beacon == "✓":
		draw_polyline(PackedVector2Array([top + Vector2(-4, 0), top + Vector2(-1, 3.5), top + Vector2(4.5, -3.5)]), fg, 2.2, true)
	elif beacon == "⚔":
		draw_line(top + Vector2(-4.5, 4.5), top + Vector2(4.5, -4.5), fg, 2.0, true)
		draw_line(top + Vector2(4.5, 4.5), top + Vector2(-4.5, -4.5), fg, 2.0, true)
	else:
		# Crisp exclamation glyph without relying on fallback font CJK glyphs.
		draw_line(top + Vector2(0, -5.2), top + Vector2(0, 1.2), fg, 2.5, true)
		draw_circle(top + Vector2(0, 4.5), 1.4, fg)


func ground(accent: Color) -> void:
	draw_set_transform(Vector2.ZERO, 0.0, Vector2(visual_scale, visual_scale * 0.40))
	draw_circle(Vector2(0.0, -0.6), 20.0, Color("#22282055"), true, -1.0, true)
	if highlighted or role == "player":
		var ink := Color(accent, 0.92 if highlighted else 0.72)
		draw_arc(Vector2.ZERO, 22.5, 0.0, TAU, 44, ink, 2.0, true)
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
	var female := role in ["longnu", "huang", "gongsun"]
	var skirt_end: float = -4.0 if female else (-8.0 if role == "player" else -6.0)
	var flare: float = 17.5 if female else 15.0
	shape(body, [Vector2(-9, -32), Vector2(9, -32), Vector2(flare, skirt_end - 1.0),
		Vector2(6, skirt_end + 0.5), Vector2(0, skirt_end - 1.5), Vector2(-9, skirt_end + 0.8),
		Vector2(-flare, skirt_end - 0.3)], hem)
	shape(body, [Vector2(-8, -31), Vector2(5, -31), Vector2(3, skirt_end),
		Vector2(-10, skirt_end - 1.5), Vector2(-flare + 1.0, skirt_end - 1.3)], fabric, false)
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
	elif role == "guo":
		# Lamellar shoulder plates and red sash.
		shape(body, [Vector2(-15, -46), Vector2(-8, -48), Vector2(-7, -38), Vector2(-14, -38)], Color("#4d5d56"))
		shape(body, [Vector2(8, -48), Vector2(15, -45), Vector2(14, -38), Vector2(7, -38)], Color("#4d5d56"))
		draw_line(body + Vector2(-9, -45), body + Vector2(8, -31), Color("#b5483a"), 2.4, true)
	elif role == "hong":
		# Patched robe highlights and red wine gourd at hip.
		shape(body, [Vector2(-8, -22), Vector2(-2, -23), Vector2(-3, -16), Vector2(-9, -17)], Color("#607d57"), false)
		draw_circle(body + Vector2(-11, -27), 3.6, Color("#b84532"), true, -1.0, true)
		draw_circle(body + Vector2(-11, -31), 2.3, Color("#d46648"), true, -1.0, true)
	elif role == "visitor":
		shape(body, [Vector2(-7, -30), Vector2(7, -30), Vector2(8, -11), Vector2(-8, -11)], Color("#cfc2a8"), false)
	elif role == "valley_guest":
		draw_line(body + Vector2(-10, -45), body + Vector2(9, -32), Color("#ede7d8"), 3.2, true)
	elif role == "porter":
		shape(body, [Vector2(-12, -46), Vector2(-6, -47), Vector2(-5, -33), Vector2(-11, -33)], Color("#ebe2cf"), false)
	elif role == "gongsun" or role == "longnu":
		# Flowing silk side ribbons.
		draw_line(body + Vector2(-10, -29), body + Vector2(-14, -9), accent, 1.8, true)
		draw_line(body + Vector2(9, -29), body + Vector2(14, -9), accent, 1.8, true)


func draw_role_props(body: Vector2, palette: Array, lean: float) -> void:
	if role == "hong":
		# Jade-green Dog-Beating Bamboo Staff.
		draw_line(body + Vector2(15, -52), body + Vector2(13, -3), Color("#4f8d4e"), 3.2, true)
		draw_line(body + Vector2(15, -42), body + Vector2(14, -41), Color("#a8d69a"), 3.4, true)
		draw_line(body + Vector2(14, -24), body + Vector2(13.5, -23), Color("#a8d69a"), 3.4, true)
	elif role == "ouyang":
		# Curved Serpent Staff.
		draw_line(body + Vector2(-14, -50), body + Vector2(-13, -3), Color("#463956"), 3.0, true)
		draw_arc(body + Vector2(-14, -52), 4.0, -PI * 0.2, PI * 1.1, 10, Color("#cfc1de"), 2.2, true)
	elif role == "yaoshi":
		# Jade flute held at waist/chest.
		draw_line(body + Vector2(6, -34), body + Vector2(21, -43), Color("#79d4b4"), 2.6, true)
	elif role == "merchant":
		# Rolled scroll/ledger in hand.
		shape(body, [Vector2(11, -33), Vector2(17, -36), Vector2(18, -26), Vector2(12, -23)], palette[3])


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
			var tip := hand + Vector2(signf(facing.x) if absf(facing.x) > 0.1 else 1.0, -1.6) * 14.0
			draw_line(hand, tip, Color("#c6955b"), 3, true)
			draw_line(hand + Vector2(-2, -3), hand + Vector2(3, 2), Color("#63432d"), 2.4, true)
		if action in ["strike", "jade_strike", "huashan_strike"] and i == dominant and pose_clock < 0.25:
			var radius := 9.0 + pose_clock * 20.0
			draw_arc(hand + target * 4.0, radius, target.angle() - 0.9, target.angle() + 0.9,
				12, Color(ink, 0.94), 2.0, true)
	if action == "guard":
		var center := body + Vector2(lean * 6.0, -34.0)
		draw_arc(center, 21.0, target.angle() - 1.15, target.angle() + 1.15, 20,
			Color(ink, 0.8), 2.0, true)


func face(head: Vector2, lean: float, back: bool, accent: Color) -> void:
	var white_haired := role in ["hong", "ouyang"]
	var female := role in ["longnu", "huang", "gongsun"]
	var hair_main := WHITE_HAIR if white_haired else HAIR
	var hair_shine := WHITE_HAIR_SHADE if white_haired else HAIR_LIGHT

	if female:
		# Flowing long hair behind head/neck.
		shape(head, [Vector2(-9, -4), Vector2(9, -4), Vector2(11, 14), Vector2(-11, 14)], hair_main, false)
	if role != "wheel_master" and role != "boatman":
		draw_circle(head + Vector2(0, -9), 7.0, INK, true, -1.0, true)
		draw_circle(head + Vector2(0, -10), 5.1, hair_shine, true, -1.0, true)
	shape(head, [Vector2(-7, -7), Vector2(0, -11), Vector2(6, -8), Vector2(9, -2),
		Vector2(7, 5), Vector2(3, 8), Vector2(-3, 8), Vector2(-8, 4), Vector2(-9, -1)],
		hair_main if back else SKIN)
	if role != "wheel_master":
		shape(head, [Vector2(-8, -4), Vector2(-6, -8), Vector2(0, -10), Vector2(7, -8),
			Vector2(9, -3), Vector2(6, 0), Vector2(2, -4), Vector2(-4, -1), Vector2(-7, 2)], hair_main, false)
		draw_line(head + Vector2(-5, -6), head + Vector2(4, -7), hair_shine, 1.1, true)

	if role == "instructor":
		draw_line(head + Vector2(-6, -10), head + Vector2(7, -13), accent, 2.0, true)
	elif role == "longnu":
		draw_line(head + Vector2(-7, -9), head + Vector2(7, -9), Color("#dff5f2"), 2.2, true)
	elif role == "huang" or role == "gongsun":
		draw_line(head + Vector2(-6, -10), head + Vector2(6, -10), accent, 2.2, true)
	elif role == "guzhu":
		shape(head, [Vector2(-4, -14), Vector2(4, -14), Vector2(3, -8), Vector2(-3, -8)], Color("#cfa452"))
	elif role == "visitor" or role == "merchant":
		shape(head, [Vector2(-8, -5), Vector2(-7, -12), Vector2(7, -12), Vector2(8, -5)], Color("#4f3b2e"))
	elif role == "boatman":
		# Wide bamboo conical hat (斗笠).
		shape(head, [Vector2(-18, -3), Vector2(0, -16), Vector2(18, -3), Vector2(0, -1)], Color("#c8b279"))
		draw_line(head + Vector2(-15, -3), head + Vector2(15, -3), Color("#947c48"), 1.3, true)

	if back:
		draw_line(head + Vector2(-5, 4), head + Vector2(5, 4), hair_shine, 1.3, true)
		return
	var eye := head + Vector2(lean * 4.0, 1.2)
	draw_circle(eye + Vector2(2, -0.4), 0.85, INK, true, -1.0, true)
	if absf(lean) < 0.73:
		draw_circle(eye + Vector2(-2.4, -0.4), 0.85, INK, true, -1.0, true)
	draw_line(eye + Vector2(-1.0, 3.7), eye + Vector2(2.0, 3.5), SKIN_SHADE, 1.0, true)
	if role in ["instructor", "hong", "ouyang", "guzhu"]:
		var beard_color := Color("#ded8cb") if role in ["instructor", "hong", "ouyang"] else Color("#241e1a")
		shape(head + Vector2(lean * 2.0, 0.0),
			[Vector2(-5, 3), Vector2(1, 6), Vector2(5, 3), Vector2(4, 9), Vector2(1, 15), Vector2(-3, 10)],
			beard_color)
		draw_line(head + Vector2(-1, 8), head + Vector2(1, 13), beard_color.lightened(0.15), 1.2, true)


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
