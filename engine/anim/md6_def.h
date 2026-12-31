// md6Def declarations: what an animated model is made of. One names a mesh, gives animations short names
// (aliases) and event lists, attaches tags to joints and groups joints for damage and aiming.
// Declarations inherit from each other, so load them with loadMd6Def unless you want a single file.
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/anim/pose.h"
#include "engine/anim/shared_entries.h"

namespace rage {

class GameData;

// Where to attach something: joint matrix * offset. `prop` names what the tag is meant for: the md6Def or
// model that goes there, or "_info" for plain positions such as muzzles.
struct JointTag {
    std::string prop, name, joint;
    RigidTransform offset;
};

struct AnimEvent {
    std::string type;  // "ae_leftFoot", "ae_sound", ...
    int frame = 0;
    std::vector<std::pair<std::string, std::string>> parameters;  // kind ("sound", "string", ...) and value
};
struct AnimEvents {
    std::string anim;  // full clip name
    std::vector<AnimEvent> events;
};

struct AnimAlias {
    std::string name;                // "pistol/combat/idle"
    std::vector<std::string> anims;  // full clip names; several are variations to choose from
};

struct JointGroup {
    struct Member {
        std::string joint;
        // hitTestGroup members are spheres around offset, in joint space.
        float radius = 0;
        Vec3 offset;
        float weight = 1;  // headTrackingGroup
        std::string surfaceType;
    };
    std::string kind, name;  // "damageGroup", "Head"
    std::vector<Member> members;
};

struct Md6Def {
    std::string name, inherit;
    std::string mesh;       // "md6/.../ghosts1.md6mesh"
    Vec3 offset;            // of the model from its entity; meaning inferred from the name
    bool hasOffset = false;
    SharedEntries<AnimAlias> aliases;  // these four are shared with those it inherits from
    SharedEntries<AnimEvents> events;
    SharedEntries<JointTag> tags;
    SharedEntries<JointGroup> groups;

    // Names are compared ignoring ASCII case. Null when absent.
    const AnimAlias* alias(std::string_view name) const;
    const AnimEvents* eventsOf(std::string_view anim) const;
    const JointTag* tag(std::string_view prop, std::string_view name) const;  // an empty name matches any
    const JointGroup* group(std::string_view kind, std::string_view name) const;
};

// Reads one declaration, without what it inherits.
bool parseMd6Def(std::string text, Md6Def& out, std::string& error);
// Fills in what `child` does not have itself. An alias, a tag, a group, or the event list of one clip
// replaces the parent's whole entry of that name.
void inheritMd6Def(Md6Def& child, const Md6Def& parent);
// `name` as other files write it: "bandits/ghost/ghost1/pistol.md6".
// Whoever loads several gives them the same `known`: most characters inherit from the same few, which are then read once.
// Several threads may use it at once.
class KnownMd6Defs {
public:
    std::shared_ptr<const Md6Def> find(const std::string& key) const;  // or null
    void add(std::string key, std::shared_ptr<const Md6Def> def);

private:
    mutable std::mutex lock_;
    std::map<std::string, std::shared_ptr<const Md6Def>> defs_;
};
bool loadMd6Def(const GameData& game, std::string_view name, Md6Def& out, std::string& error, KnownMd6Defs* known = nullptr);

// Events with from <= frame < to; when to < from, the clip has wrapped round after lastFrame.
std::vector<const AnimEvent*> eventsBetween(const AnimEvents& events, float from, float to);

// Skins: named lists of material replacements. One file holds several.
struct Skin {
    std::string name;
    std::vector<std::pair<std::string, std::string>> materials;  // from, to
    const std::string& replace(const std::string& material) const;
};
bool parseSkins(std::string text, std::vector<Skin>& out, std::string& error);

}  // namespace rage
