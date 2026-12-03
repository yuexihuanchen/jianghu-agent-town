extends CanvasLayer

const Actor := preload("res://courtyard_actor.gd")
# name, identity, introduction, arts, manuals, strength tier
const PEOPLE := {
	"sun": ["孙婆婆","古墓 · 老人","照拂古墓里的人，也愿意护着独自上山的孩子。","","","未显露"],
	"instructor": ["赵志敬","全真教道士","主持重阳宫晨课，重门规，要求少年杨过先背口诀。","全真剑法、全真内功","", "高手"],
	"senior": ["清和师兄","全真教弟子","常在庭院拆招，肯让留心观察的师弟跟着练剑。","全真剑法","", "熟练"],
	"disciple": ["明远师兄","全真教弟子","守着演武场，愿意陪新人过招，点到即止。","全真剑法","", "熟练"],
	"longnu": ["小龙女","古墓派掌门","久居活死人墓，话少而心细，常在石室习剑。","玉女剑法、玉蜂针","《玉女心经》、部分《九阴真经》", "高手"],
	"hong": ["洪七公","北丐 · 丐帮前任帮主","爱美食，性情直爽，曾在华山与欧阳锋较量。","降龙十八掌、打狗棒法","", "绝顶"],
	"ouyang": ["欧阳锋","西毒 · 白驼山","痴于武学，认杨过为义子，与洪七公在华山较量。","蛤蟆功、灵蛇拳","《九阴真经》（逆练）", "绝顶"],
	"gongsun": ["公孙绿萼","绝情谷 · 谷主之女","熟悉谷中情花和药径，见到伤者常愿出手相助。","","", "未显露"],
	"guzhu": ["公孙止","绝情谷谷主","衣冠严整，常在庄门查问来客。","阴阳倒乱刃法","", "高手"],
	"guo": ["郭靖","襄阳守城","重信守义，与黄蓉守护襄阳，城中医棚也受他照拂。","降龙十八掌、左右互搏","《九阴真经》", "绝顶"],
	"huang": ["黄蓉","襄阳 · 丐帮前任帮主","心思敏捷，协助守城，也会亲自查验医棚收到的药箱。","打狗棒法、落英神剑掌","", "高手"],
	"yaoshi": ["黄药师","东邪 · 桃花岛主","性情疏旷，精于音律和阵法，常携玉箫。","弹指神通、玉箫剑法、碧海潮生曲","", "绝顶"],
	"wheel_master": ["金轮法王","蒙古国师","精于内功，行走时携轮为兵器。","五轮运使","龙象般若功（内功）", "绝顶"],
	"merchant": ["行商","山下市集","往来山路与城镇，收购药草，常为货单费心。","","", "平民"],
	"tea_keeper": ["茶铺掌柜","山下市集","在临街檐下开茶铺，熟悉来往的脚夫和商客。","","", "平民"],
	"porter": ["脚夫","山下市集","在铺面与驿道之间挑担，有时会托人寻回遗失的货单。","","", "平民"],
	"boatman": ["艄公","桃花岛渡口","靠摆渡为生，认得潮声、沿岸刻石和回程的水路。","","", "平民"],
	"valley_guest": ["受伤旅人","绝情谷","经过情花径时受伤，正在路旁等待援手。","","", "未显露"],
}
const CREAM := Color("#f2e6ce")
const GOLD := Color("#d9bb84")
const MUTED := Color("#a9ab9a")

var layout := Control.new()
var portrait := TextureRect.new()
var card_name := Label.new()
var identity := Label.new()
var introduction := Label.new()
var arts := Label.new()
var manuals := Label.new()
var strength := Label.new()


func _ready() -> void:
	layer = 12
	add_child(layout)
	layout.size = Vector2(1440,900)
	layout.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var shade := ColorRect.new()
	shade.color = Color("#090d0bc0")
	shade.size = layout.size
	layout.add_child(shade)
	shade.gui_input.connect(func(event: InputEvent):
		if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
			hide())
	var panel := Panel.new()
	panel.position = Vector2(266,194)
	panel.size = Vector2(908,512)
	panel.add_theme_stylebox_override("panel", panel_style(Color("#1d2926"),Color("#9a7950")))
	layout.add_child(panel)
	var frame := Panel.new()
	frame.position = Vector2(26,30)
	frame.size = Vector2(228,452)
	frame.add_theme_stylebox_override("panel",panel_style(Color("#283a33"),Color("#445246")))
	panel.add_child(frame)
	portrait.position = Vector2(-46,55)
	portrait.size = Vector2(320,342)
	portrait.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	portrait.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	portrait.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	portrait.mouse_filter = Control.MOUSE_FILTER_IGNORE
	frame.add_child(portrait)
	configure_text(panel,card_name,Vector2(285,26),Vector2(530,55),40,CREAM)
	configure_text(panel,identity,Vector2(288,84),Vector2(530,32),20,GOLD)
	configure_text(panel,introduction,Vector2(288,140),Vector2(555,82),23,CREAM)
	add_row(panel,"武学",arts,246)
	add_row(panel,"秘笈／心法",manuals,330)
	add_row(panel,"战力",strength,414)
	var close := Button.new()
	close.text = "×"
	close.tooltip_text = "关闭人物卡"
	close.position = Vector2(842,24)
	close.size = Vector2(40,40)
	close.add_theme_font_size_override("font_size",27)
	close.add_theme_stylebox_override("normal",panel_style(Color("#33423a"),Color("#6b654b")))
	close.pressed.connect(hide)
	panel.add_child(close)
	hide()


func panel_style(fill: Color, border: Color) -> StyleBoxFlat:
	var style := StyleBoxFlat.new()
	style.bg_color = fill
	style.border_color = border
	style.set_border_width_all(1)
	style.set_corner_radius_all(9)
	return style


func configure_text(parent: Control, label: Label, anchor: Vector2, bounds: Vector2,
		font_size: int, color: Color) -> void:
	label.position = anchor
	label.size = bounds
	label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	label.add_theme_font_size_override("font_size",font_size)
	label.add_theme_color_override("font_color",color)
	parent.add_child(label)


func add_row(parent: Control, heading: String, value: Label, top: float) -> void:
	var caption := Label.new()
	caption.text = heading
	configure_text(parent,caption,Vector2(288,top),Vector2(200,27),18,MUTED)
	configure_text(parent,value,Vector2(288,top+27),Vector2(555,54),24,CREAM)


func show_person(role: String, profile: Array) -> void:
	var texture := AtlasTexture.new()
	texture.atlas = Actor.PORTRAITS
	texture.region = Rect2(Vector2(Actor.ROLES.get(role,Actor.ROLES["visitor"])) * Actor.CELL,
		Vector2(Actor.CELL, Actor.CELL))
	texture.filter_clip = true
	portrait.texture = texture
	card_name.text = str(profile[0])
	identity.text = str(profile[1])
	introduction.text = str(profile[2])
	arts.text = str(profile[3]) if not str(profile[3]).is_empty() else "暂无记录"
	manuals.text = str(profile[4]) if not str(profile[4]).is_empty() else "暂无记录"
	strength.text = str(profile[5])
	show()
