extends RefCounted

const PAPER := Color("#f4ede0")
const CARD := Color("#fbf7ee")
const INK := Color("#1d2926")
const MUTED := Color("#58605a")
const RULE := Color("#cbc1ac")
const RED := Color("#883326")
const JADE := Color("#3b6e5e")
const WOOD := Color("#382f24")
const GOLD := Color("#ecd5a7")
const WHITE := Color("#fff8e8")
const DARK := Color("#1f2a26")
const INPUT_BG := Color("#f8f3e8")
const INPUT_EDGE := Color("#bfb296")


static func box(fill: Color, edge: Color = Color.TRANSPARENT, padding: float = 0, radius: int = 5) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = edge
	if edge.a > 0:
		style.set_border_width_all(1)
	if radius > 0:
		style.set_corner_radius_all(radius)
	style.content_margin_left = padding
	style.content_margin_right = padding
	style.content_margin_top = padding
	style.content_margin_bottom = padding
	return style


static func capsule(fill: Color, edge: Color = Color.TRANSPARENT, px: float = 10, py: float = 4, radius: int = 6) -> StyleBoxFlat:
	var style := box(fill, edge, 0, radius)
	style.content_margin_left = px
	style.content_margin_right = px
	style.content_margin_top = py
	style.content_margin_bottom = py
	return style


static func make_theme() -> Theme:
	var result := Theme.new()
	var font := SystemFont.new()
	font.font_names = PackedStringArray(["Microsoft YaHei UI", "Microsoft YaHei", "PingFang SC", "Noto Sans CJK SC", "sans-serif"])
	result.default_font = bundled_font(font)
	result.default_font_size = 15
	result.set_color("font_color", "Label", INK)
	result.set_color("font_color", "Button", INK)
	result.set_color("font_hover_color", "Button", INK)
	result.set_color("font_pressed_color", "Button", INK)
	result.set_color("font_focus_color", "Button", INK)
	result.set_color("font_disabled_color", "Button", Color("#7c796e"))
	result.set_stylebox("normal", "Button", capsule(Color("#ece3d0"), RULE, 12, 7, 5))
	result.set_stylebox("hover", "Button", capsule(Color("#e2d5ba"), Color("#9c8a68"), 12, 7, 5))
	result.set_stylebox("pressed", "Button", capsule(Color("#d7c8a8"), Color("#8c7a56"), 12, 7, 5))
	result.set_stylebox("disabled", "Button", capsule(Color("#eae3d6"), Color("#d6cebe"), 12, 7, 5))
	var focus := box(Color.TRANSPARENT, Color("#c2812f"), 0, 5)
	focus.set_border_width_all(2)
	focus.set_expand_margin_all(1)
	result.set_stylebox("focus", "Button", focus)
	result.set_stylebox("focus", "LineEdit", focus)
	result.set_stylebox("normal", "LineEdit", capsule(Color("#18211e"), Color("#5d6b5e"), 12, 7, 5))
	result.set_stylebox("read_only", "LineEdit", capsule(Color("#2a332e"), Color("#4f5950"), 12, 7, 5))
	result.set_color("font_color", "LineEdit", WHITE)
	result.set_color("font_placeholder_color", "LineEdit", Color("#a9afa3"))
	result.set_color("font_uneditable_color", "LineEdit", Color("#a9afa3"))
	result.set_color("caret_color", "LineEdit", GOLD)
	return result


static func style_paper_input(field: LineEdit) -> void:
	field.add_theme_stylebox_override("normal", capsule(INPUT_BG, INPUT_EDGE, 10, 6, 5))
	field.add_theme_stylebox_override("read_only", capsule(Color("#ebe3d3"), RULE, 10, 6, 5))
	field.add_theme_color_override("font_color", INK)
	field.add_theme_color_override("font_placeholder_color", Color("#7d786c"))
	field.add_theme_color_override("caret_color", RED)


static func bundled_font(system_font: Font) -> Font:
	const FALLBACK_PATH := "res://art/portable-font.ttf"
	if ResourceLoader.exists(FALLBACK_PATH, "FontFile"):
		return load(FALLBACK_PATH) as Font
	return system_font


static func title_font() -> Font:
	var font := SystemFont.new()
	font.font_names = PackedStringArray(["Songti SC", "STSong", "SimSun", "Noto Serif CJK SC", "Microsoft YaHei UI"])
	return bundled_font(font)


static func color_button(button: Button, color: Color, hover: Color, ink: Color) -> void:
	button.add_theme_stylebox_override("normal", capsule(color, color.darkened(0.18), 12, 7, 5))
	button.add_theme_stylebox_override("hover", capsule(hover, color.darkened(0.22), 12, 7, 5))
	button.add_theme_stylebox_override("pressed", capsule(hover.darkened(0.12), color.darkened(0.28), 12, 7, 5))
	button.add_theme_stylebox_override("disabled", capsule(color.lerp(PAPER, 0.55), Color("#c6bcab"), 12, 7, 5))
	for property in ["font_color", "font_hover_color", "font_pressed_color", "font_focus_color"]:
		button.add_theme_color_override(property, ink)
	button.add_theme_color_override("font_disabled_color", Color("#f2ece0"))
