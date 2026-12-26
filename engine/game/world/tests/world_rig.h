// Made-up levels for the tests of the headless world.
#pragma once
#include "tests/check.h"

#include <map>
#include <string>

#include "engine/game/world/entities.h"
#include "engine/game/world/world.h"

namespace rage::game::test {

using Type = Event::Type;

inline Field parseFields(const std::string& text) {
    Decl d;
    std::string error;
    CHECK(d.parse(text, error));
    return fieldsFrom(&d.root());
}

inline std::string entity(const std::string& name, const std::string& cls, const std::string& edit, const std::string& layer = {}) {
    return "entity {\n" + (layer.empty() ? "" : "layers { \"" + layer + "\" }\n") + "entityDef " + name + " {\ninherit = \"none\"; class = \"" + cls +
           "\"; expandInheritance = false; edit = {\n" + edit + "\n}\n}\n}\n";
}
inline std::string at(int x, int y, int z) {
    return "spawnPosition = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; z = " + std::to_string(z) + "; }\n";
}
inline std::string targets(std::initializer_list<const char*> names) {
    std::string s = "targets = { num = " + std::to_string(names.size()) + ";";
    int i = 0;
    for (const char* n : names) s += " item[" + std::to_string(i++) + "] = \"" + n + "\";";
    return s + " }\n";
}
inline const std::string kBox = "clipModelInfo = { clipModelName = \"test/box\"; }\n";

struct Rig {
    std::map<std::string, std::string> files;
    DeclLibrary decls;
    JobLog jobs;
    World world;
    std::string error;

    Rig()
        : decls([this](const std::string& type, const std::string& name, std::string& text) {
              const auto it = files.find(type + "/" + name);
              if (it == files.end()) return false;
              text = it->second;
              return true;
          }),
          jobs(decls),
          world(decls, jobs) {
        files["entitydef/none"] = "{ edit = { } }";
    }
    bool load(const std::string& entities, WorldOptions o = {}, const std::string& map = "game/test") {
        const auto clips = [](const std::string& name, ClipVolume& v) {
            if (name != "test/box") return false;
            v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}});
            return true;
        };
        const bool ok = world.load("Version 3\n" + entity("start", "idPlayerStart", at(5000, 0, 0)) + entities, map, clips, std::move(o), error);
        if (!ok) std::printf("%s\n", error.c_str());
        return ok;
    }
    void steps(int n) {
        while (n--) world.step();
    }
    void put(float x, float y = 0, float z = 0) { world.setTransform(world.player(), {x, y, z}, Axis()); }
    int count(Type t, const std::string& text = {}) {
        int n = 0;
        for (const Event& e : seen) n += e.type == t && (text.empty() || e.text == text);
        return n;
    }
    std::vector<Event> seen;
    void take() { seen = world.takeEvents(); }
};

}  // namespace rage::game::test
