#include "../server/src/quest.hpp"
#include <cassert>
using namespace zhongnan;
int main() {
    Quest world(":memory:",42);
    auto first = world.guest(), second = world.guest();
    auto a = world.resume(first.at("token")), b = world.resume(second.at("token"));
    auto act = [&](auto player, std::string key, std::string verb, int life = 1) {
        return world.life(*player, player == a ? 1 : 2, key, {{"verb",verb},{"life",life}}, nullptr);
    };
    assert(act(a,"1","trail").at("ok"));
    assert(act(b,"1","trail").at("ok"));
    assert(act(a,"2","pick").at("ok"));
    assert(act(a,"2","pick").at("ok"));
    assert(!act(b,"2","pick").at("ok"));
    assert(act(a,"3","courtyard").at("ok"));
    assert(act(a,"4","learn").at("ok"));
    assert(act(a,"counter-check","counter").at("error")=="spar_required");
    auto start = act(a,"spar-1","spar");
    assert(start.at("ok") && start.at("stance") != "");
    auto move = start.at("stance") == "high" ? "duck" : "parry";
    auto win = act(a,"spar-2",move);
    assert(win.at("won") && win.at("hp")==2 && win.at("life")==1);
    assert(act(a,"spar-2",move).at("won"));
    assert(!act(a,"spar-3",move).at("ok"));
    assert(act(a,"5","trail").at("ok"));
    assert(act(a,"6","risk").at("ok"));
    auto child = act(a,"7","risk");
    assert(child.at("life")==2 && child.at("herbs")==0 && child.at("age")==7);
    assert(child.at("family")==2);
    assert(child.at("scene")=="home_room_2");
    assert(!act(a,"8","learn").at("ok"));
    assert(!act(a,"home-1","home_yard_1",2).at("ok"));
    assert(act(a,"home-2","home_yard_2",2).at("ok"));
    assert(act(a,"home-3","village_lane",2).at("ok"));
    assert(act(a,"home-4","market",2).at("ok"));
    assert(act(a,"home-5","trail",2).at("ok"));
    assert(act(a,"home-6","courtyard",2).at("ok"));
    assert(act(a,"9","watch",2).at("memory"));
    assert(!act(a,"10","watch",2).at("memory"));
    assert(act(b,"3","look").at("life")==1);
    assert(act(a,"rescue-trail","trail",2).at("ok"));
    assert(act(a,"rescue-tomb","tomb",2).at("ok"));
    assert(act(a,"rescue-walk-a","right",2).at("ok"));
    assert(act(a,"rescue-walk-b","right",2).at("ok"));
    assert(act(a,"rescue-find","find_sun",2).at("rescue")=="wounded");
    assert(act(a,"rescue-empty","rescue_sun",2).at("error")=="herb_required");
    assert(act(a,"return-trail","trail",2).at("ok"));
    assert(act(a,"repeat-risk-a","risk",2).at("hp")==1);
    assert(act(a,"repeat-risk-b","risk",2).at("life")==3);
    assert(act(a,"repeat-risk-c","risk",2).at("error")=="stale_life");
    assert(act(a,"third","look",3).at("life")==3);
    for (int life=3;life<=8;++life) {
        const auto key=std::to_string(life);
        const auto current=act(a,key+"state","look",life);
        assert(current.at("life")==life && current.at("age")==7);
        auto yard=current.at("scene").get<std::string>();
        yard.replace(5,4,"yard");
        assert(act(a,key+"yard",yard,life).at("ok"));
        assert(act(a,key+"lane","village_lane",life).at("ok"));
        assert(act(a,key+"market","market",life).at("ok"));
        assert(act(a,key+"trail","trail",life).at("ok"));
        assert(act(a,key+"hurt","risk",life).at("hp")==1);
        assert(act(a,key+"death","risk",life).at("life")==life+1);
    }
}
