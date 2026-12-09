#include "world_config.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace zhongnan {
namespace {

using Json = nlohmann::json;

std::string require_string(const Json& obj, const char* key, bool allow_empty = false) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) {
        throw std::runtime_error(std::string("world_config: missing string field '") + key + "'");
    }
    auto value = it->get<std::string>();
    if (!allow_empty && value.empty()) {
        throw std::runtime_error(std::string("world_config: empty field '") + key + "'");
    }
    return value;
}

int require_int(const Json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) {
        throw std::runtime_error(std::string("world_config: missing integer field '") + key + "'");
    }
    return it->get<int>();
}

bool require_bool(const Json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) {
        throw std::runtime_error(std::string("world_config: missing boolean field '") + key + "'");
    }
    return it->get<bool>();
}

}  // namespace

WorldConfig WorldConfig::builtin_default() {
    WorldConfig cfg;
    cfg.journey_npcs_ = {
        {"hong", "huashan", "watch_duel", "你方才在雪脊旁看了半天，倒耐得住风雪。"},
        {"ouyang", "huashan", "show_form", "孩儿，你刚才代演那一式，已摸着运劲的门道。"},
        {"valley_guest", "jueqing_valley", "help_traveler", "多亏你扶我离开情花径。"},
        {"gongsun", "jueqing_valley", "help_traveler", "那位旅人告诉我，是杨过救了他。多谢你出手。"},
        {"guzhu", "jueqing_valley", "valley_gate", "方才你走到内院门口。若有事，请先在庄门说清。"},
        {"guo", "xiangyang", "take_medicine", "过儿，我把药箱交给你了。去找蓉儿吧。"},
        {"huang", "xiangyang", "deliver_medicine", "过儿，你送来的药箱已交给医棚。"},
        {"boatman", "peach_island", "read_landmark", "我方才说的潮声与刻石，便是辨认回程的线索。"},
        {"yaoshi", "peach_island", "explain_path", "你刚才说的辨路之法有点意思。"},
        {"porter", "market", "take_errand", "少侠，我方才托你找的货单是交给前面那位行商的。"},
        {"merchant", "market", "report_errand", "你已经帮我找回了那张货单，多谢。"}
    };

    const LifeResident residents[] = {
        {"instructor", "courtyard", 0, "站稳了。你有何事？", false},
        {"senior", "courtyard", 2, "且看我的脚下。方才那步，你可看清了？", false},
        {"disciple", "courtyard", 4, "到边上说。场中央还要留给过招的人。", false},
        {"keeper", "tomb_room", 3, "坐下说。石室里听得见。", true},
        {"sun", "tomb", 4, "慢一点，这条山路不好走。", false},
        {"merchant", "market", 3, "我正理着账。是买药，还是有话要说？", false},
        {"porter", "market", 2, "让我放下担子。你说。", false},
        {"tea_keeper", "market", 3, "檐下有空位，来歇歇脚。", false},
        {"wheel_master", "market", 3, "年轻人，你为何在此停步？", false},
        {"hong", "huashan", 2, "风大，往背风处站。", false},
        {"ouyang", "huashan", 4, "站住，你看清方才那一式了吗？", false},
        {"valley_guest", "jueqing_valley", 2, "别碰路边的花，有刺。", false},
        {"guzhu", "jueqing_valley", 3, "客人来访，可曾问过庄门？", false},
        {"gongsun", "jueqing_valley", 4, "若要问路，我知道哪边能绕过去。", true},
        {"guo", "xiangyang", 2, "城门来往的人多，到这边说。", true},
        {"huang", "xiangyang", 4, "且等我把医棚这笔账记下。你有何事？", true},
        {"boatman", "peach_island", 2, "站稳。听见潮声了吗？", false},
        {"yaoshi", "peach_island", 4, "你是从哪条路进来的？", false},
        {"yelv", "city_wall", 2, "城上风紧。你若愿相助，跟紧守军。", true}
    };
    for (const auto& r : residents) {
        cfg.life_residents_.emplace(r.id, r);
    }

    cfg.scene_default_npcs_ = {
        {"courtyard", "instructor"},
        {"tomb_room", "keeper"},
        {"market", "merchant"},
        {"huashan", "hong"},
        {"jueqing_valley", "gongsun"},
        {"xiangyang", "guo"},
        {"peach_island", "boatman"}
    };

    cfg.expansion_links_ = {
        {"jueqing_valley", "heartbreak_cliff", 6, 0},
        {"heartbreak_cliff", "cliff_pool", 5, 0},
        {"cliff_pool", "hidden_vale", 4, 0},
        {"xiangyang", "eagle_forest", 6, 0},
        {"eagle_forest", "sword_tomb", 6, 0},
        {"eagle_forest", "eagle_stream", 4, 0},
        {"xiangyang", "city_wall", 5, 0}
    };

    return cfg;
}

WorldConfig WorldConfig::load_from_file(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("world_config: could not open " + path);
    }
    Json root;
    file >> root;
    if (!root.is_object()) {
        throw std::runtime_error("world_config: root must be an object");
    }

    WorldConfig cfg;

    const auto& journey_arr = root.at("journey_npcs");
    if (!journey_arr.is_array()) {
        throw std::runtime_error("world_config: journey_npcs must be an array");
    }
    cfg.journey_npcs_.reserve(journey_arr.size());
    for (const auto& item : journey_arr) {
        if (!item.is_object()) {
            throw std::runtime_error("world_config: journey_npcs entry must be an object");
        }
        cfg.journey_npcs_.push_back(JourneyNpc{
            require_string(item, "id"),
            require_string(item, "scene"),
            require_string(item, "witnessed_event", true),
            require_string(item, "evidence", true)
        });
    }

    const auto& residents_arr = root.at("life_residents");
    if (!residents_arr.is_array()) {
        throw std::runtime_error("world_config: life_residents must be an array");
    }
    for (const auto& item : residents_arr) {
        if (!item.is_object()) {
            throw std::runtime_error("world_config: life_residents entry must be an object");
        }
        LifeResident resident{
            require_string(item, "id"),
            require_string(item, "scene"),
            require_int(item, "tile"),
            require_string(item, "greeting"),
            require_bool(item, "movable")
        };
        const auto id = resident.id;
        if (!cfg.life_residents_.emplace(id, std::move(resident)).second) {
            throw std::runtime_error("world_config: duplicate life_resident id");
        }
    }

    const auto& defaults_obj = root.at("scene_default_npcs");
    if (!defaults_obj.is_object()) {
        throw std::runtime_error("world_config: scene_default_npcs must be an object");
    }
    for (const auto& [scene, npc] : defaults_obj.items()) {
        if (scene.empty() || !npc.is_string() || npc.get_ref<const std::string&>().empty()) {
            throw std::runtime_error("world_config: invalid scene_default_npcs entry");
        }
        cfg.scene_default_npcs_.emplace(scene, npc.get<std::string>());
    }

    const auto& links_arr = root.at("expansion_links");
    if (!links_arr.is_array()) {
        throw std::runtime_error("world_config: expansion_links must be an array");
    }
    cfg.expansion_links_.reserve(links_arr.size());
    for (const auto& item : links_arr) {
        if (!item.is_object()) {
            throw std::runtime_error("world_config: expansion_links entry must be an object");
        }
        cfg.expansion_links_.push_back(TrailLink{
            require_string(item, "from"),
            require_string(item, "to"),
            require_int(item, "exit"),
            require_int(item, "entrance")
        });
    }

    return cfg;
}

WorldConfig WorldConfig::load_or_default() {
    if (const char* env = std::getenv("ZHONGNAN_WORLD_CONFIG"); env != nullptr && env[0] != '\0') {
        return load_from_file(env);
    }
    for (const char* candidate : {"./data/world_config.json", "../data/world_config.json"}) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec) && !ec) {
            return load_from_file(candidate);
        }
    }
    return builtin_default();
}

const JourneyNpc* WorldConfig::find_journey_npc(std::string_view id) const noexcept {
    const auto it = std::find_if(journey_npcs_.begin(), journey_npcs_.end(),
                                 [&](const JourneyNpc& npc) { return npc.id == id; });
    return it == journey_npcs_.end() ? nullptr : &(*it);
}

bool WorldConfig::is_valid_npc(std::string_view id) const noexcept {
    return id == "instructor" || id == "keeper" || find_journey_npc(id) != nullptr;
}

const LifeResident* WorldConfig::find_life_resident(std::string_view id) const noexcept {
    const auto it = life_residents_.find(id);
    return it == life_residents_.end() ? nullptr : &it->second;
}

std::optional<std::string> WorldConfig::default_npc_for_scene(std::string_view scene) const {
    const auto it = scene_default_npcs_.find(scene);
    if (it == scene_default_npcs_.end()) return std::nullopt;
    return it->second;
}

std::optional<int> WorldConfig::expansion_exit(std::string_view scene, std::string_view target) const noexcept {
    for (const auto& link : expansion_links_) {
        if (scene == link.from && target == link.to) return link.exit;
        if (scene == link.to && target == link.from) return link.entrance;
    }
    return std::nullopt;
}

bool WorldConfig::is_expansion_scene(std::string_view scene) const noexcept {
    return std::any_of(expansion_links_.begin(), expansion_links_.end(),
                       [&](const TrailLink& link) { return scene == link.to; });
}

}  // namespace zhongnan
