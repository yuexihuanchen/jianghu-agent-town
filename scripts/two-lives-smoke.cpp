#include "../server/src/quest.hpp"
#include <cassert>
using namespace zhongnan;
int main() {
    Quest world(":memory:");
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
    assert(act(a,"5","trail").at("ok"));
    assert(act(a,"6","risk").at("ok"));
    auto child = act(a,"7","risk");
    assert(child.at("life")==2 && child.at("herbs")==0 && child.at("age")==7);
    assert(!act(a,"8","learn").at("ok"));
    assert(act(a,"9","watch",2).at("memory"));
    assert(!act(a,"10","watch",2).at("memory"));
    assert(act(b,"3","look").at("life")==1);
}
