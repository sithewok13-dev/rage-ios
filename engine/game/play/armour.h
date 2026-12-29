// What keeps bullets off an enemy: pieces of armour, each over one part of the body, and a shield of energy. While a
// piece holds, little of a hit gets through; every hit wears it down, and when it breaks it falls off and that part
// is as soft as any.
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "engine/game/world/fields.h"
#include "engine/game/world/state_io.h"

namespace rage::game {

class Armour {
public:
    // One damage group of the body. Most have no armour, only a scale.
    struct Zone {
        std::string group;     // lower case, as in HitBox::damageGroup
        float scale = 1;       // of the damage when nothing is in the way
        float points = 0;      // what the armour still takes; 0: none, or gone
        float through = 1;     // the share that gets through while it holds
        bool had = false;      // it had armour to begin with
        std::string piece;     // the entityDef that falls off
        std::string particle, tag;
        std::vector<std::string> surfaces;  // of the model, to hide once it is gone; lower case
    };
    struct Blow {
        float damage = 0;               // to the body
        bool stopped = false;           // armour or shield took most of it: sparks, not blood
        const Zone* broke = nullptr;    // this one just did
        bool shieldBroke = false;
    };

    // Of an actor with these fields: actorEditable.damageGroups, aiEditable.spawnSettings.missingArmor, shieldPoints.
    void read(const Field& edit);

    // A bullet or a blow to one part; an unknown or empty group is plain skin. `bite`: how much better than others it is
    // at armour, both at getting through and at breaking it.
    Blow hit(std::string_view group, float damage, float bite = 1);
    // An explosion, from all sides: every piece takes half of it. `broken` gets those that go.
    Blow blast(float damage, std::vector<const Zone*>& broken, float bite = 1);

    // The shield. One that is carried only stops what comes from the front, and stops all of it: call block() for that
    // instead of hit(). One that surrounds the body, as the big bandits have, softens every hit by itself.
    bool carried = false;
    float shield() const { return shield_; }
    float shieldMost() const { return most_; }
    // Whether the lights of the suit say so: its model's alpha is 0 for those who never have one.
    bool showsShield() const { return lit_ && (most_ <= 0 || shield_ > 0); }
    void setShield(float points) { shield_ = most_ > 0 ? std::min(std::max(points, 0.0f), most_) : 0; }
    Blow block(float damage);

    float scale(std::string_view group) const;
    const std::vector<Zone>& zones() const { return zones_; }
    // Whether the piece that this surface of the model belongs to is gone.
    bool bare(std::string_view surface) const;
    int pieces() const;                    // still on
    uint32_t version() const { return version_; }  // changes when bare() may

    void state(StateIo& io);

private:
    Zone* zone(std::string_view group);
    void absorb(Blow& blow);

    std::vector<Zone> zones_;
    float shield_ = 0, most_ = 0, bleed_ = 0.5f;
    bool lit_ = true;
    float carry_ = 1;  // of the damage to a carried shield
    uint32_t version_ = 0;
};

}  // namespace rage::game
