// A campaign run by hand: levels, story and settlers without the rest of the game. For tools.
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <set>

#include "engine/game/play/strings.h"
#include "engine/game/story/action_script.h"
#include "engine/game/story/people.h"
#include "engine/game/world/game_level.h"

namespace rage::game {

constexpr float kEyes = 72;

struct Data {
    std::shared_ptr<GameData> game = std::make_shared<GameData>();
    std::shared_ptr<ClipLibrary> clips;
    StringTable strings;
    std::map<std::string, AnimatedModel> models;

    bool open(const std::string& dir, std::string& error) {
        if (!game->open(dir, GameData::Mode::SinglePlayer, error)) return false;
        clips = std::make_shared<ClipLibrary>(*game);
        std::vector<uint8_t> bytes;
        if (!game->readFile("strings/english.lang", bytes, error)) return false;
        strings.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        return true;
    }
    const AnimatedModel* model(const std::string& def) {
        const auto [it, fresh] = models.try_emplace(def);
        std::string why;
        if (fresh && !loadAnimatedModel(*game, def, "", it->second, why)) std::printf("  no model %s: %s\n", def.c_str(), why.c_str());
        return it->second.skeleton.size() ? &it->second : nullptr;
    }
};

// The game as it runs: everything here is made anew after a save.
struct Session {
    Data& data;
    DeclLibrary decls;
    Story story;
    std::unique_ptr<World> world;
    std::unique_ptr<People> people;
    Listener who;
    std::vector<std::string> said;     // text keys
    std::vector<std::string> samples;  // recordings
    std::vector<Notice> notices;
    std::vector<Event> events;         // of the last step
    std::string lastLine;

    explicit Session(Data& d) : data(d), decls(DeclLibrary::fromGame(*d.game)), story(decls) {}

    PeopleSources sources() {
        PeopleSources s = peopleFromGame(data.game, data.clips, decls, [this](const std::string& k) { return data.strings.get(k); });
        s.model = [this](const std::string& def) { return data.model(def); };
        return s;
    }
    bool enter() {
        std::string error, problem;
        world = std::make_unique<World>(decls, story.jobs());
        registerSceneClasses(*world);
        if (!loadLevel(*world, *data.game, story.map(), story.worldOptions(), error)) return std::printf("%s\n", error.c_str()), false;
        const bool there = story.entered(*world, &problem);
        if (!problem.empty()) std::printf("  the level starts afresh: %s\n", problem.c_str());
        people = std::make_unique<People>(sources(), story, decls);
        people->enter(*world);
        const Entity* p = world->get(world->player());
        if (p) who.feet = p->origin, who.eye = p->origin + Vec3{0, 0, kEyes}, who.yaw = std::atan2(p->axis.x.y, p->axis.x.x);
        return there && problem.empty();
    }
    void stand(Vec3 feet, float yaw) {
        who.feet = feet, who.eye = feet + Vec3{0, 0, kEyes}, who.yaw = yaw;
        if (world->player() != kNoEntity) world->setTransform(world->player(), feet, Axis::fromAngles(0, yaw * 180 / kPi, 0));
    }
    // In front of somebody, looking at him.
    void face(const Entity& e, float distance) {
        const Vec3 at = e.origin + e.axis.x * distance;
        stand(at, std::atan2(-e.axis.x.y, -e.axis.x.x));
    }
    void step() {
        people->step(*world, who);
        world->step();
        events = world->takeEvents();
        story.handle(events);
        story.step(*world);
        for (const Notice& n : story.takeNotices()) notices.push_back(n);
        for (const SpeechCue& c : people->takeCues())
            if (!c.sample.empty()) samples.push_back(c.sample);
        const Subtitle s = people->subtitle();
        if (s.text != lastLine && !s.text.empty()) std::printf("  [%.1f] %s: %.60s...\n", world->seconds(), s.speaker.c_str(), s.text.c_str()), said.push_back(s.text);
        lastLine = s.text;
    }
    void wait(double seconds) {
        for (int n = int(seconds * kTicksPerSecond); n > 0; --n) step();
    }
    bool told(Notice::Kind kind, const std::string& decl) const {
        return std::any_of(notices.begin(), notices.end(), [&](const Notice& n) { return n.kind == kind && n.decl == decl; });
    }
};

}  // namespace rage::game
