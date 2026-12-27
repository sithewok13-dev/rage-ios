// Shows what the towns offer, from the game's own files: every merchant's stock with prices, the recipes, and the
// screens as text or as JSON for drawing them.
//
//   rage_town <game folder> stock <map> [job=state ...] [item=count ...]
//   rage_town <game folder> recipes
//   rage_town <game folder> page <shop|make|use|dice|fillet|strum|cards> <width> <height> <left> <right> <bottom> <map> <merchant> [presses, "job:x=3", "item=count", "reach" to print what a controller cannot get to]...
//   rage_town <game folder> icon <material> <out.rgba>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/game/play/assets.h"
#include "engine/game/play/inventory.h"
#include "engine/game/town/card_screen.h"
#include "engine/game/town/icons.h"
#include "engine/game/town/town_part.h"
#include "engine/formats/level.h"

using namespace rage;
using namespace rage::game;

namespace {

struct Bag {
    Inventory things;
    DeclLibrary& decls;
    Purse purse() {
        Purse p;
        p.count = [this](const std::string& i) { return things.count(i); };
        p.give = [this](const std::string& i, int n) { return things.give(decls, i, n); };
        p.take = [this](const std::string& i, int n) { return things.take(i, n); };
        p.items = [this] {
            std::vector<std::string> v;
            for (const Inventory::Weapon& w : things.weapons()) v.push_back(w.name);
            for (const auto& [i, n] : things.state().items) v.push_back(i);
            return v;
        };
        return p;
    }
};

std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += uint8_t(c) < 32 ? ' ' : c;
    }
    return o + "\"";
}

void print(const Page& p, const ScreenSize& s) {
    std::printf("{\"width\":%g,\"height\":%g,\"list\":[%g,%g,%g,%g],\"listHeight\":%g,\"focus\":%s,\"widgets\":[\n", double(s.width), double(s.height), double(p.list.x), double(p.list.y), double(p.list.w), double(p.list.h),
                double(p.listHeight), quoted(p.focus).c_str());
    bool first = true;
    for (const Widget& w : p.widgets) {
        std::printf("%s{\"kind\":%d,\"tone\":%d,\"id\":%s,\"at\":[%g,%g,%g,%g],\"scrolls\":%d,\"text\":%s,\"detail\":%s,\"side\":%s,\"picture\":%s,\"size\":%g,\"weight\":%d,\"align\":%d,\"lines\":%d,\"enabled\":%d,\"chosen\":%d,"
                    "\"value\":%g,\"hint\":%s}",
                    first ? "" : ",\n", int(w.kind), int(w.tone), quoted(w.id).c_str(), double(w.at.x), double(w.at.y), double(w.at.w), double(w.at.h), w.scrolls, quoted(w.text).c_str(), quoted(w.detail).c_str(), quoted(w.side).c_str(),
                    quoted(w.picture).c_str(), double(w.size), w.weight, w.align, w.lines, w.enabled, w.chosen, double(w.value), quoted(w.hint).c_str());
        first = false;
    }
    std::printf("\n]}\n");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::puts("see the top of rage_town.cpp"), 2;
    std::string error;
    const std::string what = argv[2];
    if (what == "icon" && argc == 5) {
        IconReader reader;
        Icon icon;
        if (!reader.open(argv[1], error) || !reader.read(argv[3], icon, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        std::FILE* f = std::fopen(argv[4], "wb");
        if (!f) return 1;
        std::fwrite(icon.rgba.data(), 1, icon.rgba.size(), f);
        std::fclose(f);
        std::printf("%d %d\n", icon.width, icon.height);
        return 0;
    }
    GameData game;
    if (!game.open(argv[1], GameData::Mode::SinglePlayer, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    DeclLibrary decls = DeclLibrary::fromGame(game);
    StringTable strings;
    {
        std::vector<uint8_t> all;
        if (game.readFile("strings/english.lang", all, error)) strings.load({reinterpret_cast<const char*>(all.data()), all.size()});
    }
    const TextSource text = [&](const std::string& key) { return key.empty() ? std::string() : strings.get(key); };
    JobLog jobs(decls);
    Bag bag{{}, decls};
    std::map<std::string, JobState> states;
    // "jobs/...=3" sets how far a job is, "item=4" gives things. True if it was one of those.
    const auto fact = [&](const std::string& a) {
        const size_t eq = a.find('=');
        if (eq == std::string::npos) return false;
        const int n = std::atoi(a.c_str() + eq + 1);
        if (a.compare(0, 5, "jobs/") == 0) states[lowerName(a.substr(0, eq))] = JobState(std::clamp(n, 0, int(JobState::Completed))), jobs.restore(states, {});
        else bag.things.give(decls, a.substr(0, eq), n);
        return true;
    };
    if (what == "recipes") {
        for (const auto& hit : {"adrenaline_health_pack", "bandages", "cluster_grenade", "damage_enhancer", "dynamite_bolt", "emp_grenade", "fat_mammas", "health_builder", "health_regen_pack", "lockgrinder", "mindsnare_bolt", "poprockets",
                                "rcbomb", "sentrybot", "turret", "turretfull", "wingstick", "wingstick_multitarget"}) {
            Recipe r;
            Goods g;
            if (!readRecipe(decls, std::string("inventory/recipes/") + hit, r)) {
                std::printf("%-24s no recipe\n", hit);
                continue;
            }
            const bool known = readGoods(decls, r.makes, g);
            std::printf("%-24s %d-%d x %s%s:", hit, r.yields, r.yieldsMore, known ? text(g.name).c_str() : ("UNKNOWN " + r.makes).c_str(), hasUse(decls, r.makes) ? "" : " (no use yet)");
            for (const Recipe::Part& p : r.parts) std::printf(" %d %s%s,", p.count, readGoods(decls, p.item, g) ? text(g.name).c_str() : ("UNKNOWN " + p.item).c_str(), p.used ? "" : " (kept)");
            std::printf("\n");
        }
        return 0;
    }
    const bool page = what == "page";
    if (argc < (page ? 11 : 4)) return 2;
    const std::string map = argv[page ? 9 : 3];
    std::vector<uint8_t> bytes;
    if (!game.readFile(entitiesPath(map), bytes, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    std::vector<std::pair<std::string, Merchant>> merchants;
    std::vector<std::pair<std::string, std::vector<DeckDef>>> players;
    Field table;
    EntityFile file;
    parseEntities(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), file, error, [&](const LevelEntity& e, const DeclNode* edit) {
        if (!edit) return;
        if (e.className == "idMiniGameVolume_Dice" || e.className == "idMiniGameVolume_TripleF") table = fieldsFrom(edit);
        if (e.className != "idAI2") return;
        if (std::vector<DeckDef> d = decksOf(decls, fieldsFrom(edit)); !d.empty()) players.emplace_back(e.name, std::move(d));
        Merchant m = readMerchant(fieldsFrom(edit));
        if (!m.empty()) merchants.emplace_back(e.name, std::move(m));
    });
    if (!page) {
        for (int i = 4; i < argc; ++i) fact(argv[i]);
        for (const auto& [name, m] : merchants) {
            std::printf("== %s%s\n", name.c_str(), m.vehicles ? " (vehicles)" : "");
            for (const std::string& i : stockOf(m, jobs, bag.purse())) {
                Goods g;
                if (!readGoods(decls, i, g)) {
                    std::printf("  UNKNOWN %s\n", i.c_str());
                    continue;
                }
                std::printf("  %-58s %3d for %-5d sells %3d for %-5d %s%s\n", i.c_str(), g.bundle, g.price, g.sellBundle, g.sellPrice, text(g.name).c_str(), hasUse(decls, i) ? "" : " (no use yet)");
            }
        }
        return 0;
    }
    const std::string kind = argv[3], who = argv[10];
    const ScreenSize size{float(std::atof(argv[4])), float(std::atof(argv[5])), float(std::atof(argv[6])), 0, float(std::atof(argv[7])), float(std::atof(argv[8]))};
    int next = 11;
    while (next < argc && fact(argv[next])) ++next;
    std::unique_ptr<Screen> screen;
    if (kind == "shop") {
        for (const auto& [name, m] : merchants)
            if (name.find(who) != std::string::npos) screen = makeShopScreen(decls, jobs, m, bag.purse(), text, who);
    } else if (kind == "make" || kind == "use") {
        Uses u;
        u.usable = [&](const std::string& i) { return std::string(i.compare(0, 11, "deployable/") == 0 ? "Put it up" : i.find("/health/") != std::string::npos ? "Use" : ""); };
        u.use = [](const std::string&) { return true; };
        screen = makeWorkScreen(decls, bag.purse(), text, u);
        screen->page(size);
        if (kind == "use") screen->press("use");
    } else if (kind == "dice" || kind == "fillet") {
        screen = kind == "dice" ? makeDiceScreen(bag.purse(), readTable(table), 4) : makeFilletScreen(bag.purse(), readTable(table), 4);
    } else if (kind == "strum") {
        screen = makeStrumScreen(bag.purse(), {}, {}, 4);
    }
    if (kind == "cards")
        for (const auto& [name, d] : players)
            if (name.find(who) != std::string::npos) {
                CardTalk talk;
                talk.opponent = who;
                screen = makeCardScreen(decls, bag.purse(), text, d, 4, {}, std::move(talk));
            }
    if (!screen) return std::fprintf(stderr, "nobody like that\n"), 1;
    for (; next < argc; ++next) {
        const std::string a = argv[next];
        screen->page(size);
        if (a.compare(0, 5, "wait:") == 0)
            for (int i = std::atoi(a.c_str() + 5); i > 0; --i) screen->step(1 / 60.0f);
        else if (a.compare(0, 4, "key:") == 0) screen->key(PadKey(std::clamp(std::atoi(a.c_str() + 4), 0, 9)));
        else if (a == "reach") {
            for (const std::string& id : outOfReach(*screen, size)) std::printf("OUT OF REACH %s\n", id.c_str());
            std::printf("on %s\n", screen->page(size).focus.c_str());
            return 0;
        } else screen->press(a);
    }
    print(screen->page(size), size);
    return 0;
}
