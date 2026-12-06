extends Sprite2D

const SCENES := {
	"trail": preload("res://art/zhongnan-trail.png"),
	"tomb": preload("res://art/zhongnan-tomb.png"),
	"tomb_room": preload("res://art/tomb-chamber.png"),
	"market": preload("res://art/zhongnan-market.png"),
	"huashan": preload("res://art/scene-huashan.png"),
	"jueqing_valley": preload("res://art/scene-jueqing.png"),
	"xiangyang": preload("res://art/scene-xiangyang.png"),
	"peach_island": preload("res://art/scene-peach-island.png"),
}
const WORLD_SIZE := Vector2(1000, 667)


func _ready() -> void:
	centered = false


func show_scene(destination: String) -> void:
	texture = SCENES[destination]
	scale = WORLD_SIZE / texture.get_size()
