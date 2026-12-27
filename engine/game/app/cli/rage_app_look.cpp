// Writes how the menu, the buttons on the glass and the map come out, as JSON for a script that draws it. That is the
// layout the app uses, without the device's own letters and materials.
//   rage_app_look OUT.json                       with made-up contents
//   rage_app_look OUT.json GAMEDIR STEP [MAP.ppm]  with those of a point of the story; see story_steps.h
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "engine/game/app/area_map.h"
#include "engine/game/app/menu_facts.h"
#include "engine/game/app/menu_layout.h"
#include "engine/game/play/campaign.h"

using namespace rage;
using namespace rage::app;

namespace {

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') out += "\\n";
        else if (uint8_t(c) >= 32) out += c;
    }
    return out + '"';
}
std::string box(const MenuBox& b) {
    std::ostringstream o;
    o << '[' << b.x << ',' << b.y << ',' << b.w << ',' << b.h << ']';
    return o.str();
}

float roughHeight(const std::string& text, float size, bool, float width) {
    // Inter and the system's letters are about half as wide as they are high.
    float lines = 0;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines += std::max(1.0f, std::ceil(float(line.size()) * size * 0.54f / std::max(width, 1.0f)));
    return std::ceil(lines * size * 1.22f);
}

void writePage(std::ostream& out, const Menu& m, const TouchArea& area) {
    const MenuLayout l = layMenu(m, area, roughHeight);
    out << "{\"title\":" << quoted(m.title()) << ",\"page\":" << int(m.page()) << ",\"card\":" << box(l.card) << ",\"titleBox\":" << box(l.title) << ",\"back\":" << box(l.back)
        << ",\"close\":" << box(l.close) << ",\"list\":" << box(l.list) << ",\"scroll\":" << l.scrollTo(m.focus(), 0) << ",\"focus\":" << m.focus() << ",\"tab\":" << m.tab() << ",\"tabs\":[";
    for (size_t i = 0; i < l.tabs.size(); ++i) out << (i ? "," : "") << "[" << quoted(Menu::tabTitle(m.tabs()[i])) << "," << box(l.tabs[i]) << "]";
    out << "],\"rows\":[";
    for (size_t i = 0; i < l.rows.size(); ++i) {
        const MenuRow& r = m.rows()[i];
        const MenuLayout::Row& at = l.rows[i];
        out << (i ? "," : "") << "{\"kind\":" << int(r.kind) << ",\"title\":" << quoted(r.title) << ",\"detail\":" << quoted(r.detail) << ",\"value\":" << quoted(r.value) << ",\"fraction\":" << r.fraction
            << ",\"on\":" << r.on << ",\"enabled\":" << r.enabled << ",\"danger\":" << r.danger << ",\"primary\":" << r.primary << ",\"box\":" << box(at.box) << ",\"titleBox\":" << box(at.title)
            << ",\"detailBox\":" << box(at.detail) << ",\"valueBox\":" << box(at.value) << ",\"bar\":" << box(at.bar) << "}";
    }
    out << "]}";
}

double since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 && argc != 4 && argc != 5) return std::fprintf(stderr, "usage: rage_app_look OUT.json [GAMEDIR STEP [MAP.ppm]]\n"), 2;
    MenuFacts facts;
    facts.playing = facts.story = true;
    facts.place = "Somewhere";
    facts.displayRate = 120;
    facts.levels = {"First level", "Second level", "Third level"};
    facts.slots[0].there = facts.slots[0].good = true, facts.slots[0].info.savedAt = 2;
    facts.slotTitle[0] = "A town", facts.slotDetail[0] = "2:05 played, today 20:15";
    facts.slots[1].there = true, facts.slots[1].problem = "the save is damaged";
    MapMarks marks;
    AreaMap map;
    std::string error;
    game::GameAssets assets;
    game::Campaign campaign;
    std::unique_ptr<game::Game> game;
    if (argc >= 4) {
        auto t = std::chrono::steady_clock::now();
        if (!campaign.open(argv[2], "", error) || !campaign.startAt(argv[3])) return std::fprintf(stderr, "%s\n", error.empty() ? "no such step" : error.c_str()), 1;
        if (!game::loadGameAssets(argv[2], campaign.map(), assets, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        assets.settle();
        std::printf("mission: %.2f s\n", since(t));
        game = std::make_unique<game::Game>(assets);
        game::GameOptions options;
        options.story = &campaign.story();
        if (!game->start(options, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        for (int i = 0; i < 90; ++i) game->step({});
        tellOfGame(facts, *game);
        marks = readMarks(*game);
        for (int i = 0; i < Settings::kDifficulties; ++i) facts.difficulties[size_t(i)] = campaign.text("#str_difficulty_desc" + std::to_string(i));
        t = std::chrono::steady_clock::now();
        if (facts.map && !loadAreaMap(*assets.game, assets.map, map, error)) std::printf("no map: %s\n", error.c_str());
        else std::printf("map: %.2f s, %d x %d\n", since(t), map.width, map.height);
        std::printf("next: %s\n", facts.journal.next.c_str());
        for (const JournalJob& j : facts.journal.jobs) std::printf("%s: %s | %s\n", j.state == JournalJob::State::Done ? "done" : j.state == JournalJob::State::HandIn ? "hand in" : "open", j.title.c_str(), j.text.c_str());
    } else {
        facts.mission = facts.campaign = facts.canSave = facts.map = true;
        facts.journal.next = "Bring the letter to the mayor";
        facts.journal.jobs = {{"A letter", "Bring it to the mayor of the next town.", JournalJob::State::Open}, {"Parts", "Find three parts.", JournalJob::State::Done}};
        facts.things = {{"weapon/a", "Pistol", "", "Weapons", true, false}, {"weapon/b", "Rifle", "", "Weapons", false, true}};
        map.width = map.height = 1200, map.middle = {600, 600}, map.unitsPerPixel = 71;
        marks.known = marks.goal = true, marks.goalAt = {9000, 4000, 0}, marks.yaw = 0.5f;
    }
    if (argc == 5 && !map.rgba.empty()) {
        std::ofstream picture(argv[4], std::ios::binary);
        picture << "P6 " << map.width << ' ' << map.height << " 255\n";
        for (size_t i = 0; i < map.rgba.size(); i += 4) picture.write(reinterpret_cast<const char*>(&map.rgba[i]), 3);
    }

    const TouchArea area{956, 440, 62, 0, 62, 21};
    std::ofstream out(argv[1]);
    out << "{\"width\":" << area.width << ",\"height\":" << area.height << ",\"pages\":[";
    for (int page = 0; page < int(MenuPage::Confirm); ++page) {
        Menu m;
        m.open(facts, {}, MenuPage(page));
        out << (page ? "," : "");
        writePage(out, m, area);
    }
    // The menu it starts with, a question, and a small phone.
    Menu m;
    MenuFacts start = facts;
    start.playing = start.mission = start.campaign = false;
    start.notice = "The app ended unexpectedly last time: most likely closed by iOS for its memory, while playing.";
    m.open(start, {});
    out << ",", writePage(out, m, area);
    m.open(facts, {}, MenuPage::NewGame);
    m.press(0);
    m.press(1);
    out << ",", writePage(out, m, area);
    m.open(facts, {}, MenuPage::Controls);
    out << ",", writePage(out, m, {568, 320, 0, 0, 0, 0});
    out << "],\"touch\":[";
    bool first = true;
    for (const bool left : {false, true})
        for (const float size : {1.0f, Settings::kLargest}) {
            const TouchLayout l = layTouch(area, size, left, 60);
            out << (first ? "" : ",") << "{\"left\":" << left << ",\"size\":" << size << ",\"scale\":" << l.scale << ",\"stick\":[" << l.stick.x << ',' << l.stick.y << "],\"buttons\":[";
            first = false;
            for (int i = 0; i < kTouchButtons; ++i) out << (i ? "," : "") << '[' << l.button[i].middle.x << ',' << l.button[i].middle.y << ',' << l.button[i].size << ']';
            out << "]}";
        }
    m.open(facts, {}, MenuPage::Map);
    const MenuLayout l = layMenu(m, area, roughHeight);
    MapView view;
    view.show({float(map.width), float(map.height)}, {l.list.w, l.list.h}, map.place(marks.player));
    const auto spot = [&](Vec3 p) {
        const Vec2 v = view.toWindow(map.place(p));
        std::ostringstream o;
        o << '[' << v.x << ',' << v.y << ']';
        return o.str();
    };
    out << "],\"map\":{\"picture\":" << box(view.picture()) << ",\"player\":" << spot(marks.player) << ",\"yaw\":" << marks.yaw;
    if (marks.goal) out << ",\"goal\":" << spot(marks.goalAt);
    if (marks.car) out << ",\"car\":" << spot(marks.carAt);
    out << ",\"way\":[";
    for (size_t i = 0; i < marks.way.size(); ++i) out << (i ? "," : "") << spot(marks.way[i]);
    out << "]}}\n";
    return 0;
}
