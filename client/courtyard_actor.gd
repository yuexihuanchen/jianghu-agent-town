extends CharacterBody2D
## Character feet are the origin. The atlas has a transparent 80 px cell per role.

const PORTRAITS := preload("res://art/jianghu-people.png")
const EXPANSION_PORTRAITS := preload("res://art/expansion-people.png")
const CELL := 80
const EXPANSION_REGIONS := {
	"eagle": Rect2(187, 88, 631, 763),
	"yelv": Rect2(1136, 55, 325, 798),
}
const ROLES := {
	"player": Vector2i(0,0), "longnu": Vector2i(1,0), "instructor": Vector2i(2,0), "child": Vector2i(3,0),
	"hong": Vector2i(0,1), "ouyang": Vector2i(1,1), "guo": Vector2i(2,1), "huang": Vector2i(3,1),
	"gongsun": Vector2i(0,2), "guzhu": Vector2i(1,2), "yaoshi": Vector2i(2,2), "wheel_master": Vector2i(3,2),
	"senior": Vector2i(0,3), "disciple": Vector2i(1,3), "tea_keeper": Vector2i(2,3), "merchant": Vector2i(3,3),
	"porter": Vector2i(0,4), "boatman": Vector2i(1,4), "valley_guest": Vector2i(2,4), "visitor": Vector2i(3,4),
	"traveller": Vector2i(3,4),
	"sun": Vector2i(2,3),
}
static var hit_image: Image
static var expansion_hit_image: Image

var beacon := ""
var wooden_sword := false
var held_weapon := ""
var role := "player"
var facing := Vector2.DOWN
var moving := false
var action := "idle"
var visual_scale := 1.0
var highlighted := false
var peer_ring := false
var name_tag := ""

var walk_phase := 0.0
var pose_clock := 0.0
var previous_action := "idle"


func _ready() -> void:
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST


static func portrait_for(person: String) -> AtlasTexture:
	var portrait := AtlasTexture.new()
	portrait.atlas = EXPANSION_PORTRAITS if EXPANSION_REGIONS.has(person) else PORTRAITS
	portrait.region = portrait_region(person)
	portrait.filter_clip = true
	return portrait


static func portrait_region(person: String) -> Rect2:
	if EXPANSION_REGIONS.has(person): return EXPANSION_REGIONS[person]
	return Rect2(Vector2(ROLES.get(person,ROLES["visitor"])) * CELL,Vector2(CELL,CELL))


func sprite_bounds() -> Rect2:
	if not EXPANSION_REGIONS.has(role): return Rect2(-CELL / 2.0,-CELL + 2,CELL,CELL)
	var source := portrait_region(role)
	var height := 91.0 if role=="eagle" else 72.0
	var width := roundf(height*source.size.x/source.size.y)
	return Rect2(-width/2.0,-height,width,height)


func portrait_contains(world_point: Vector2) -> bool:
	var point := (world_point - position) / visual_scale
	if facing.x < -0.2: point.x *= -1
	var bounds := sprite_bounds()
	if not bounds.has_point(point): return false
	var source := portrait_region(role)
	var pixel := Vector2i(source.position+(point-bounds.position)/bounds.size*source.size)
	if EXPANSION_REGIONS.has(role):
		if expansion_hit_image == null: expansion_hit_image = EXPANSION_PORTRAITS.get_image()
		return expansion_hit_image.get_pixelv(pixel).a > 0.1
	if hit_image == null: hit_image = PORTRAITS.get_image()
	return hit_image.get_pixelv(pixel).a > 0.1


func _process(delta: float) -> void:
	if action != previous_action:
		pose_clock = 0.0
		previous_action = action
	pose_clock += delta
	walk_phase = fmod(walk_phase + delta * 13.0, TAU) if moving else 0.0
	queue_redraw()


func _draw() -> void:
	draw_set_transform(Vector2.ZERO, 0, Vector2(visual_scale, visual_scale * 0.36))
	draw_circle(Vector2.ZERO, 18, Color("#1d211d7d"))
	if highlighted or (role == "player" and not peer_ring):
		draw_arc(Vector2.ZERO, 20, 0, TAU, 30, Color("#d0d9a5"), 1.6, true)
	elif peer_ring:
		draw_arc(Vector2.ZERO, 19, 0, TAU, 30, Color("#88c9be99"), 1.4, true)

	var side := -1.0 if facing.x < -0.2 else 1.0
	var stride := sin(walk_phase)
	var shift := Vector2(roundf(stride), -roundf(absf(stride) * 2))
	var tilt := stride * 0.035
	match action:
		"dodge":
			shift += Vector2(side * 7, 2)
			tilt = side * 0.16
		"guard":
			shift.y += 3
			tilt = side * 0.05
		"strike", "jade_strike", "huashan_strike":
			shift.x += side * 6 * maxf(0, 1.0 - pose_clock * 3)
			tilt = side * 0.10
		"hit":
			shift.x -= side * 4
		"meditate":
			shift.y += 5
		"talk":
			shift.y -= roundf(maxf(0.0,sin(pose_clock*12.0))*2.0) if pose_clock<1.0 else 0.0
			tilt = side*0.035
		"acknowledge":
			tilt = side * 0.14 * sin(clampf(pose_clock,0.0,1.0)*PI)
		"practice":
			var beat := fmod(pose_clock,5.0)
			if beat>4.0:
				tilt = side * sin((beat-4.0)*TAU)*0.12
				shift.x += tilt*28.0
	draw_set_transform(shift * visual_scale, tilt, Vector2(side, 1) * visual_scale)
	var tint := Color("#ffd5c9") if action == "hit" else Color.WHITE
	var atlas := EXPANSION_PORTRAITS if EXPANSION_REGIONS.has(role) else PORTRAITS
	draw_texture_rect_region(atlas,sprite_bounds(),portrait_region(role),tint)
	draw_set_transform(Vector2.ZERO, 0, Vector2.ONE * visual_scale)
	draw_action(side)
	if not beacon.is_empty(): draw_beacon(Vector2.ZERO)
	if not name_tag.is_empty():
		draw_set_transform(Vector2.ZERO, 0, Vector2.ONE)
		var font := ThemeDB.fallback_font
		var text_size := font.get_string_size(name_tag, HORIZONTAL_ALIGNMENT_LEFT, -1, 14)
		var tag_pos := Vector2(-text_size.x / 2.0, -82.0 * visual_scale)
		draw_rect(Rect2(tag_pos + Vector2(-6, -14), Vector2(text_size.x + 12, 19)), Color("#152124cc"))
		draw_string(font, tag_pos, name_tag, HORIZONTAL_ALIGNMENT_LEFT, -1, 14, Color("#d9efe9"))


func draw_action(side: float) -> void:
	var hand := Vector2(side * 14, -31)
	if wooden_sword:
		var tip := hand + (facing.normalized() * 32 if action.ends_with("strike") else Vector2(side * 13, -21))
		draw_line(hand, tip, Color("#3a2921"), 5, true)
		draw_line(hand, tip, Color("#c89059"), 2.5, true)
	if not held_weapon.is_empty():
		var tip := hand+Vector2(side*18,-38 if held_weapon.ends_with("spear") else -26)
		var metal := Color("#baa07b") if held_weapon=="wood" else Color("#d2d7d0")
		if held_weapon=="heavy": metal = Color("#747e89")
		draw_line(hand,tip,Color("#282823"),7 if held_weapon=="heavy" else 4)
		draw_line(hand,tip,metal,4 if held_weapon=="heavy" else 2)
	if action.ends_with("strike"):
		var color := Color("#9cdad3") if action == "jade_strike" else Color("#edd39b")
		var direction := facing.angle()
		draw_arc(Vector2(0,-33), 25 + minf(8, pose_clock * 30), direction - 0.9,
			direction + 0.9, 20, color, 2.7, true)
		if role == "wheel_master":
			for i in 5:
				var center := Vector2(side * (18 + i * 7), -51 + absf(i - 2) * 3)
				draw_arc(center, 6, 0, TAU, 16, Color("#d9ad52"), 1.7, true)
	elif action == "guard":
		draw_arc(Vector2(0,-32), 23, facing.angle() - 1.0, facing.angle() + 1.0,
			20, Color("#d1cba5"), 2, true)
	elif action == "meditate":
		draw_arc(Vector2(0,-4), 24, pose_clock, pose_clock + 4, 24, Color("#d6e7a9b0"), 2, true)
	elif action == "listen" or action == "talk":
		var bubble := Vector2(0,-87)
		draw_rect(Rect2(bubble-Vector2(14,8),Vector2(28,16)),Color("#182320"))
		draw_rect(Rect2(bubble-Vector2(14,8),Vector2(28,16)),Color("#bb9d69"),false,1.0)
		for dot in 3:
			var active := action == "talk" or dot == int(pose_clock*4.0)%3
			draw_circle(bubble+Vector2((dot-1)*6,0),1.7,Color("#f5ddb1") if active else Color("#6e6557"))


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
		draw_colored_polygon(PackedVector2Array([top + Vector2(0, -5), top + Vector2(4.5, 0),
			top + Vector2(0, 5), top + Vector2(-4.5, 0)]), fg)
	elif beacon == "✓":
		draw_polyline(PackedVector2Array([top + Vector2(-4, 0), top + Vector2(-1, 3.5), top + Vector2(4.5, -3.5)]), fg, 2.2, true)
	elif beacon == "⚔":
		draw_line(top + Vector2(-4.5, 4.5), top + Vector2(4.5, -4.5), fg, 2.0, true)
		draw_line(top + Vector2(4.5, 4.5), top + Vector2(-4.5, -4.5), fg, 2.0, true)
	else:
		# Crisp exclamation glyph without relying on fallback font CJK glyphs.
		draw_line(top + Vector2(0, -5.2), top + Vector2(0, 1.2), fg, 2.5, true)
		draw_circle(top + Vector2(0, 4.5), 1.4, fg)
