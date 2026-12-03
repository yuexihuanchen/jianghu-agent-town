extends CharacterBody2D
## Character feet are the origin. The atlas has a transparent 80 px cell per role.

const PORTRAITS := preload("res://art/jianghu-people.png")
const CELL := 80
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


func _ready() -> void:
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST


func portrait_contains(world_point: Vector2) -> bool:
	var point := (world_point - position) / visual_scale
	if facing.x < -0.2: point.x *= -1
	var pixel := Vector2i(floori(point.x + CELL / 2.0),floori(point.y + CELL - 2))
	if not Rect2i(0,0,CELL,CELL).has_point(pixel): return false
	if hit_image == null: hit_image = PORTRAITS.get_image()
	var atlas_position: Vector2i = ROLES.get(role,ROLES["visitor"]) * CELL
	return hit_image.get_pixelv(atlas_position + pixel).a > 0.1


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
	if highlighted or role == "player":
		draw_arc(Vector2.ZERO, 20, 0, TAU, 30, Color("#d0d9a5"), 1.6, true)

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
	draw_set_transform(shift * visual_scale, tilt, Vector2(side, 1) * visual_scale)
	var atlas_position := Vector2(ROLES.get(role,ROLES["visitor"])) * CELL
	var tint := Color("#ffd5c9") if action == "hit" else Color.WHITE
	draw_texture_rect_region(PORTRAITS, Rect2(-CELL / 2.0, -CELL + 2, CELL, CELL),
		Rect2(atlas_position, Vector2(CELL,CELL)), tint)
	draw_set_transform(Vector2.ZERO, 0, Vector2.ONE * visual_scale)
	draw_action(side)


func draw_action(side: float) -> void:
	var hand := Vector2(side * 14, -31)
	if wooden_sword:
		var tip := hand + (facing.normalized() * 32 if action.ends_with("strike") else Vector2(side * 13, -21))
		draw_line(hand, tip, Color("#3a2921"), 5, true)
		draw_line(hand, tip, Color("#c89059"), 2.5, true)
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
