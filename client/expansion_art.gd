extends RefCounted

const VALLEY := preload("res://art/expansion-valley.png")
const FOREST := preload("res://art/expansion-forest.png")
const TILES := {
	"heartbreak_cliff": [VALLEY, Vector2.ZERO],
	"cliff_pool": [VALLEY, Vector2.RIGHT],
	"hidden_vale": [VALLEY, Vector2.DOWN],
	"city_wall": [VALLEY, Vector2.ONE],
	"eagle_forest": [FOREST, Vector2.ZERO],
	"sword_tomb": [FOREST, Vector2.RIGHT],
	"eagle_stream": [FOREST, Vector2.DOWN],
}

static func texture_for(scene: String) -> AtlasTexture:
	var tile: Array = TILES[scene]
	var panel := AtlasTexture.new()
	panel.atlas = tile[0]
	var size := panel.atlas.get_size() / 2.0
	panel.region = Rect2(tile[1] * size + Vector2.ONE, size - Vector2(2, 2))
	panel.filter_clip = true
	return panel

static func draw_siege(canvas: CanvasItem) -> void:
	# The soldiers are on the floodplain behind the parapet, below the player's route.
	for i in 32:
		var rank := i / 8
		var x := 85 + (i % 8) * 69 + rank * 14
		var y := 307 + rank * 22 - (i % 8) * 2
		canvas.draw_line(Vector2(x, y), Vector2(x, y + 7), Color("#382d29"), 3)
		canvas.draw_line(Vector2(x + 3, y + 4), Vector2(x + 5, y - 6), Color("#675344"), 1)
	for point in [Vector2(207, 323), Vector2(486, 303)]:
		canvas.draw_line(point, point + Vector2(0, -21), Color("#514438"), 2)
		canvas.draw_colored_polygon(PackedVector2Array([point + Vector2(0, -21),
			point + Vector2(19, -17), point + Vector2(0, -11)]), Color("#77372e"))
