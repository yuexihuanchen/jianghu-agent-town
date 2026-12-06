extends RefCounted

const PLACES := {
	"huashan": ["华山之巅", "驿站 · 登华山"],
	"jueqing_valley": ["绝情谷", "谷道 · 绝情谷"],
	"xiangyang": ["襄阳城", "官道 · 赴襄阳"],
	"peach_island": ["桃花岛", "渡口 · 桃花岛"],
}
# name, location, position, interaction id, interaction label
const PEOPLE := {
	"hong": ["洪七公", "huashan", Vector2(420, 386), "watch_duel", "观摩前辈出招"],
	"ouyang": ["欧阳锋", "huashan", Vector2(685, 400), "show_form", "代演方才看到的一式"],
	"valley_guest": ["受伤的旅人", "jueqing_valley", Vector2(380, 455), "help_traveler", "扶旅人离开情花径"],
	"gongsun": ["公孙绿萼", "jueqing_valley", Vector2(655, 392), "ask_herbs", "询问绕开情花的路"],
	"guzhu": ["公孙止", "jueqing_valley", Vector2(515, 325), "", ""],
	"guo": ["郭靖", "xiangyang", Vector2(410, 398), "take_medicine", "领药箱"],
	"huang": ["黄蓉", "xiangyang", Vector2(705, 402), "deliver_medicine", "交药箱"],
	"boatman": ["艄公", "peach_island", Vector2(415, 420), "read_landmark", "向艄公问路并记下地标"],
	"yaoshi": ["黄药师", "peach_island", Vector2(710, 400), "explain_path", "说出如何循地标穿过桃林"],
	"porter": ["脚夫", "market", Vector2(358, 428), "take_errand", "接下寻找货单的委托"],
	"merchant": ["行商", "market", Vector2(558, 398), "report_errand", "把找到的货单交还行商"],
}
# location, position, road sign
const LANDMARKS := {
	"valley_gate": ["jueqing_valley", Vector2(805, 472), "内院外 · 药径"],
	"find_manifest": ["market", Vector2(598, 505), "翻查货架"],
	"inspect_medicine": ["xiangyang", Vector2(555, 492), "医棚点验"],
	"read_stele": ["peach_island", Vector2(565, 482), "查看刻石"],
}
const MARKET_RETURN := Vector2(120, 540)
const MARKET_ROUTES := {
	"huashan": Vector2(125, 385),
	"jueqing_valley": Vector2(280, 340),
	"xiangyang": Vector2(475, 558),
	"peach_island": Vector2(878, 545),
}
# Return from each destination on the street side of its sign.
const MARKET_ARRIVALS := {
	"huashan": Vector2(205, 412),
	"jueqing_valley": Vector2(316, 415),
	"xiangyang": Vector2(475, 482),
	"peach_island": Vector2(799, 522),
}
const RETURN_POINT := Vector2(168, 535)
