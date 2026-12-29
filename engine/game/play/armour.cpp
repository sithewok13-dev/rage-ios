#include "engine/game/play/armour.h"

#include <algorithm>

namespace rage::game {

void Armour::read(const Field& edit) {
    zones_.clear();
    ++version_;
    for (const Field* g : edit.list("actorEditable.damageGroups")) {
        const std::string name = lowerName(g->text("groupName"));
        if (name.empty()) continue;
        // Some list a group twice; what comes later replaces it.
        Zone* z = zone(name);
        if (!z) z = &zones_.emplace_back();
        *z = Zone();
        z->group = name;
        z->scale = std::clamp(float(g->number("damageScale", 1)), 0.0f, 1000.0f);
        z->points = std::max(0.0f, float(g->number("locationArmor")));
        z->through = std::clamp(float(g->number("armoredDamageScale", 1)), 0.0f, 1.0f);
        z->had = z->points > 0;
        z->piece = g->text("spawnEntity"), z->particle = g->text("spawnParticle"), z->tag = g->text("tagName");
        for (const std::string& s : g->names("hideMeshes")) z->surfaces.push_back(lowerName(s));
    }
    for (const std::string& name : edit.names("aiEditable.spawnSettings.missingArmor"))
        if (Zone* z = zone(lowerName(name))) z->points = 0;
    most_ = std::clamp(float(edit.number("maxShieldPoints", edit.number("shieldPoints"))), 0.0f, 100000.0f);
    shield_ = std::clamp(float(edit.number("shieldPoints")), 0.0f, most_);
    lit_ = edit.number("renderModelInfo.color.a", 1) >= 0.5;
    carry_ = std::clamp(float(edit.number("aiEditable.attachment.damageScale", 1)), 0.0f, 1.0f);
    bleed_ = std::clamp(float(edit.number("shieldBleedThrough", 0.5)), 0.0f, 1.0f);
}

Armour::Zone* Armour::zone(std::string_view group) {
    for (Zone& z : zones_)
        if (z.group == group) return &z;
    return nullptr;
}

float Armour::scale(std::string_view group) const {
    for (const Zone& z : zones_)
        if (z.group == group) return z.scale;
    return 1;
}

Armour::Blow Armour::hit(std::string_view group, float damage, float bite) {
    Blow b;
    if (!(damage > 0)) return b;
    b.damage = damage;
    Zone* z = zone(group);
    if (z && z->points > 0) {
        b.damage *= std::min(1.0f, z->through * bite), b.stopped = true;
        z->points -= damage * bite;
        if (z->points <= 0) z->points = 0, b.broke = z, ++version_;
    } else if (z) {
        b.damage *= z->scale;
    }
    absorb(b);
    return b;
}

Armour::Blow Armour::blast(float damage, std::vector<const Zone*>& broken, float bite) {
    Blow b;
    if (!(damage > 0)) return b;
    int had = 0, on = 0;
    for (Zone& z : zones_) {
        // What takes nothing at all, such as the rock on a giant's back, does not count.
        if (!z.had || z.points > 1000) continue;
        ++had;
        if (z.points <= 0) continue;
        ++on;
        z.points -= 0.5f * damage * bite;
        if (z.points <= 0) z.points = 0, broken.push_back(&z), ++version_;
    }
    // Guess: in full armour half of it is kept off.
    b.damage = damage * (had ? 1 - 0.5f / std::max(1.0f, bite) * float(on) / float(had) : 1);
    absorb(b);
    return b;
}

// A shield all around lets a share through and takes the rest as long as it lasts.
void Armour::absorb(Blow& b) {
    if (carried || shield_ <= 0 || b.damage <= 0) return;
    const float taken = std::min(shield_, b.damage * (1 - bleed_));
    shield_ -= taken, b.damage -= taken;
    if (shield_ <= 0) shield_ = 0, b.shieldBroke = true;
}

Armour::Blow Armour::block(float damage) {
    Blow b;
    if (!(damage > 0)) return b;
    if (shield_ <= 0) return b.damage = damage, b;
    b.stopped = true;
    // Of the shot that breaks it, a share of what is left over goes on.
    const float worn = damage * carry_;
    if (worn >= shield_) b.damage = (damage - shield_ / std::max(carry_, 1e-3f)) * bleed_, b.shieldBroke = true;
    shield_ = std::max(0.0f, shield_ - worn);
    return b;
}

bool Armour::bare(std::string_view surface) const {
    const std::string name = lowerName(surface);
    for (const Zone& z : zones_)
        if (z.had && z.points <= 0 && std::find(z.surfaces.begin(), z.surfaces.end(), name) != z.surfaces.end()) return true;
    return false;
}

int Armour::pieces() const {
    return int(std::count_if(zones_.begin(), zones_.end(), [](const Zone& z) { return z.points > 0; }));
}

void Armour::state(StateIo& io) {
    const size_t n = io.count(zones_.size(), 4);
    if (io.reading() && n != zones_.size()) return io.fail();
    for (Zone& z : zones_) io.io(z.points);
    io.io(shield_);
    if (io.reading()) shield_ = std::clamp(shield_, 0.0f, most_), ++version_;
}

}  // namespace rage::game
