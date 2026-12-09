#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zhongnan {

struct JourneyNpc {
    std::string id;
    std::string scene;
    std::string witnessed_event;
    std::string evidence;

    bool operator==(const JourneyNpc& other) const noexcept {
        return id == other.id && scene == other.scene &&
               witnessed_event == other.witnessed_event && evidence == other.evidence;
    }
};

struct LifeResident {
    std::string id;
    std::string scene;
    int tile = 0;
    std::string greeting;
    bool movable = false;

    bool operator==(const LifeResident& other) const noexcept {
        return id == other.id && scene == other.scene && tile == other.tile &&
               greeting == other.greeting && movable == other.movable;
    }
};

struct TrailLink {
    std::string from;
    std::string to;
    int exit = 0;
    int entrance = 0;

    bool operator==(const TrailLink& other) const noexcept {
        return from == other.from && to == other.to &&
               exit == other.exit && entrance == other.entrance;
    }
};

class WorldConfig {
public:
    static WorldConfig builtin_default();
    static WorldConfig load_from_file(const std::string& path);
    static WorldConfig load_or_default();

    const std::vector<JourneyNpc>& journey_npcs() const noexcept { return journey_npcs_; }
    const std::map<std::string, LifeResident, std::less<>>& life_residents() const noexcept {
        return life_residents_;
    }
    const std::map<std::string, std::string, std::less<>>& scene_default_npcs() const noexcept {
        return scene_default_npcs_;
    }
    const std::vector<TrailLink>& expansion_links() const noexcept { return expansion_links_; }

    const JourneyNpc* find_journey_npc(std::string_view id) const noexcept;
    bool is_valid_npc(std::string_view id) const noexcept;
    const LifeResident* find_life_resident(std::string_view id) const noexcept;
    std::optional<std::string> default_npc_for_scene(std::string_view scene) const;
    std::optional<int> expansion_exit(std::string_view scene, std::string_view target) const noexcept;
    bool is_expansion_scene(std::string_view scene) const noexcept;

    bool operator==(const WorldConfig& other) const noexcept {
        return journey_npcs_ == other.journey_npcs_ &&
               life_residents_ == other.life_residents_ &&
               scene_default_npcs_ == other.scene_default_npcs_ &&
               expansion_links_ == other.expansion_links_;
    }

private:
    std::vector<JourneyNpc> journey_npcs_;
    std::map<std::string, LifeResident, std::less<>> life_residents_;
    std::map<std::string, std::string, std::less<>> scene_default_npcs_;
    std::vector<TrailLink> expansion_links_;
};

}  // namespace zhongnan
