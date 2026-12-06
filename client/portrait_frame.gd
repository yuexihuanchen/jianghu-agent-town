extends Control
## Adaptive Song-era ink-and-color bust portrait frame for the dialogue panel.

const Story = preload("res://story.gd")
const Palette = preload("res://ink_theme.gd")

var npc_id := "instructor"
var sheet_cache := {}
var current_atlas: AtlasTexture


func _ready() -> void:
	custom_minimum_size = Vector2(124, 124)
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func set_npc(next_npc: String) -> void:
	npc_id = next_npc
	current_atlas = null
	var spec := Story.portrait_spec(npc_id)
	var sheet_path: String = spec["sheet"]
	if ResourceLoader.exists(sheet_path, "Texture2D"):
		var tex: Texture2D = sheet_cache.get(sheet_path)
		if tex == null:
			tex = load(sheet_path) as Texture2D
			if tex != null:
				sheet_cache[sheet_path] = tex
		if tex != null:
			var atlas := AtlasTexture.new()
			atlas.atlas = tex
			var cell := tex.get_size() * 0.5
			atlas.region = Rect2(Vector2(spec["col"], spec["row"]) * cell, cell)
			current_atlas = atlas
	queue_redraw()


func _draw() -> void:
	var frame := Rect2(Vector2.ZERO, size)
	draw_rect(frame, Color("#efe5d0"), true)
	if current_atlas != null:
		draw_texture_rect(current_atlas, frame.grow(-2), false)
	else:
		_draw_zhongnan_portrait(frame.grow(-2))
	draw_rect(frame.grow(-0.5), Color("#9d8354"), false, 2.0)
	draw_rect(frame.grow(-3.5), Color("#cbb993"), false, 1.0)


func _draw_zhongnan_portrait(area: Rect2) -> void:
	var bg := Color("#ebe2ce")
	var ink_wash := Color("#9ea49b38")
	var robe := Color("#355974")
	var robe_shade := Color("#23384a")
	var collar := Color("#f2e8cf")
	var hair := Color("#201c1a")
	var seal := "過"
	var seal_color := Palette.RED

	if npc_id == "instructor":
		bg = Color("#eae1ce")
		ink_wash = Color("#8c887d36")
		robe = Color("#736b5f")
		robe_shade = Color("#41494d")
		collar = Color("#efe2c6")
		hair = Color("#dcd6c9")
		seal = "真"
	elif npc_id in ["keeper", "longnu"]:
		bg = Color("#e7eeec")
		ink_wash = Color("#8ab0aa38")
		robe = Color("#f6f4ed")
		robe_shade = Color("#cdd6d4")
		collar = Color("#ffffff")
		seal = "龍"
		seal_color = Palette.JADE
	elif npc_id == "wheel_master":
		bg = Color("#ede0cf")
		ink_wash = Color("#9b583430")
		robe = Color("#9a492e")
		robe_shade = Color("#59291e")
		collar = Color("#e3b963")
		seal = "輪"

	draw_rect(area, bg, true)
	var cx := area.position.x + area.size.x * 0.5
	var bottom := area.position.y + area.size.y
	draw_circle(Vector2(cx - 26, area.position.y + 38), 34.0, ink_wash)
	draw_circle(Vector2(cx + 28, area.position.y + 74), 40.0, ink_wash)

	if npc_id == "wheel_master":
		for i in 5:
			var angle := -PI * 0.85 + float(i) * (PI * 0.7 / 4.0)
			var wc := Vector2(cx, area.position.y + 56) + Vector2.from_angle(angle) * 44.0
			draw_arc(wc, 9.5, 0, TAU, 16, Color("#d4a448").lerp(Color("#8c9298"), i / 4.0), 2.2, true)

	# Shoulders & robe.
	var body := PackedVector2Array([
		Vector2(cx - 46, bottom), Vector2(cx - 34, bottom - 34),
		Vector2(cx - 12, bottom - 44), Vector2(cx + 12, bottom - 44),
		Vector2(cx + 34, bottom - 34), Vector2(cx + 46, bottom)
	])
	draw_colored_polygon(body, robe)
	draw_colored_polygon(PackedVector2Array([
		Vector2(cx + 4, bottom - 44), Vector2(cx + 34, bottom - 34),
		Vector2(cx + 46, bottom), Vector2(cx - 4, bottom)
	]), robe_shade)
	draw_line(Vector2(cx - 14, bottom - 43), Vector2(cx + 8, bottom - 12), collar, 4.5, true)
	draw_line(Vector2(cx + 14, bottom - 43), Vector2(cx - 12, bottom - 8), collar, 4.0, true)
	draw_polyline(body, Color("#262b29"), 1.6, true)

	# Neck & face.
	draw_rect(Rect2(cx - 8, bottom - 56, 16, 16), Color("#d7a374"))
	var head := Vector2(cx, area.position.y + 50)
	if npc_id in ["keeper", "longnu"]:
		draw_colored_polygon(PackedVector2Array([
			head + Vector2(-21, -8), head + Vector2(21, -8),
			head + Vector2(25, 36), head + Vector2(-25, 36)
		]), hair)
	draw_circle(head + Vector2(0, -24), 12.0, hair)
	draw_colored_polygon(PackedVector2Array([
		head + Vector2(-17, -14), head + Vector2(0, -22), head + Vector2(17, -14),
		head + Vector2(18, 6), head + Vector2(9, 20), head + Vector2(-9, 20), head + Vector2(-18, 6)
	]), Color("#e6b98d"))
	if npc_id != "wheel_master":
		draw_colored_polygon(PackedVector2Array([
			head + Vector2(-19, -8), head + Vector2(-15, -22), head + Vector2(0, -25),
			head + Vector2(15, -22), head + Vector2(19, -8), head + Vector2(12, -13),
			head + Vector2(0, -15), head + Vector2(-12, -12)
		]), hair)
	if npc_id in ["keeper", "longnu"]:
		draw_line(head + Vector2(-13, -22), head + Vector2(13, -22), Color("#eef9f7"), 3.2, true)
	elif npc_id == "instructor":
		draw_line(head + Vector2(-11, -26), head + Vector2(12, -31), Color("#e5bc6d"), 2.5, true)
		draw_colored_polygon(PackedVector2Array([
			head + Vector2(-9, 13), head + Vector2(9, 13),
			head + Vector2(6, 32), head + Vector2(0, 42), head + Vector2(-6, 32)
		]), Color("#e5dfd2"))
	elif npc_id in ["player", "trail"]:
		draw_line(head + Vector2(-11, -24), head + Vector2(11, -24), Color("#8ec1d4"), 2.8, true)

	# Eyes & mouth.
	draw_line(head + Vector2(-11, -5), head + Vector2(-4, -6), Color("#23201e"), 1.6, true)
	draw_line(head + Vector2(4, -6), head + Vector2(11, -5), Color("#23201e"), 1.6, true)
	draw_circle(head + Vector2(-7.5, -1.5), 1.8, Color("#1f1c1a"))
	draw_circle(head + Vector2(7.5, -1.5), 1.8, Color("#1f1c1a"))
	draw_line(head + Vector2(-4, 10), head + Vector2(4, 10), Color("#a86c52"), 1.4, true)

	# Small corner ink seal.
	var seal_rect := Rect2(area.position.x + 6, area.position.y + 6, 20, 20)
	draw_rect(seal_rect, seal_color, true)
	var font := ThemeDB.fallback_font
	if font != null:
		draw_string(font, seal_rect.position + Vector2(3, 15), seal, HORIZONTAL_ALIGNMENT_CENTER, 14, 13, Palette.WHITE)
