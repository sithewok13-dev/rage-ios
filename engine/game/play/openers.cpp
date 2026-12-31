#include "engine/game/play/openers.h"
#include "engine/game/story/action_script.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_regime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace rage::game {
namespace {

constexpr float kSentNear = 40;  // somebody sent there is within the trigger, or as good as
constexpr int kSteps = 12;  // from the door to whoever starts it all

bool letter(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::string withoutComments(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const std::string_view two = s.substr(i, 2);
        if (two == "//") {
            i = std::min(s.find('\n', i), s.size());
        } else if (two == "/*") {
            const size_t end = s.find("*/", i + 2);
            i = end == s.npos ? s.size() : end + 2;
            out += ' ';
        } else {
            out += s[i++];
        }
    }
    return out;
}

// The word that ends before `at`, over any space.
std::string wordBefore(const std::string& s, size_t at) {
    while (at > 0 && std::isspace(static_cast<unsigned char>(s[at - 1]))) --at;
    size_t from = at;
    while (from > 0 && (letter(s[from - 1]) || s[from - 1] == ':' || s[from - 1] == '.')) --from;
    return s.substr(from, at - from);
}

}  // namespace

void Openers::read(std::string_view script) {
    functions_.clear(), shows_.clear(), known_ = nullptr;
    mentioned_.clear();
    const std::string s = withoutComments(script);
    std::string function;
    std::unordered_map<std::string, std::set<std::string>> callers;  // of the methods of an object, among each other, and of functions
    std::map<std::string, float> rises, falls;
    int depth = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '{') {
            if (depth++) continue;
            const size_t close = s.find_last_of(')', i), open = close == s.npos ? s.npos : s.find_last_of('(', close);
            const size_t before = s.find_last_of(";}", i);
            function = open == s.npos || (before != s.npos && before > open) ? "" : lowerName(wordBefore(s, open));
        } else if (s[i] == '}') {
            depth = std::max(0, depth - 1);
        } else if (s[i] == '(' && depth && function.find("::") != function.npos) {
            std::string called = lowerName(wordBefore(s, i));
            if (called.compare(0, 5, "self.") == 0) called.erase(0, 5);
            // One that goes up by so much, and down again.
            const size_t object = function.find("::");
            if (called == "move" && function.compare(object, function.npos, "::ontrigger") == 0) {
                const std::string how = lowerName(s.substr(i + 1, 40));
                const size_t up = how.find("dir_up"), down = how.find("dir_down"), comma = how.find(','), end = how.find(')');
                if (comma < end && end != how.npos && std::min(up, down) < comma) (up < down ? rises : falls)[function.substr(0, object)] = std::strtof(how.c_str() + comma + 1, nullptr);
            }
            if (!called.empty()) callers[function.substr(0, function.find(':')) + "::" + called].insert(function);
        } else if (s[i] == '(' && depth && !function.empty()) {
            if (const std::string called = lowerName(wordBefore(s, i)); !called.empty() && called.find_first_of(".:") == called.npos) callers[called].insert(function);
        } else if (s[i] == '$' && depth && !function.empty()) {
            size_t end = i + 1;
            while (end < s.size() && letter(s[end])) ++end;
            const std::string name = lowerName(s.substr(i + 1, end - i - 1));
            mentioned_.insert(name);
            const size_t at = s.find_first_not_of(" \t", end);
            bool does = false;
            if (at != s.npos && s[at] == '.')
                for (const std::string_view what : {".open", ".activate", ".move", ".moveto", ".hide", ".remove", ".rotate", ".rotateonce", ".rotatedownto"})
                    does |= lowerName(s.substr(at, what.size())) == what && at + what.size() < s.size() && !letter(s[at + what.size()]);
            if (at != s.npos && lowerName(s.substr(at, 5)) == ".show" && at + 5 < s.size() && !letter(s[at + 5])) shows_[name].insert(function);
            // A screen is switched on for use.
            if (at != s.npos && lowerName(s.substr(at, 15)) == ".enableinteract")
                if (const size_t in = s.find_first_not_of(" \t(", at + 15); in != s.npos) does |= lowerName(s.substr(in, 4)) == "true";
            const size_t open = s.find_last_not_of(" \t", i - 1);
            does |= open != s.npos && s[open] == '(' && wordBefore(s, open) == "sys.trigger";
            std::vector<std::string>& all = functions_[name];
            if (does && std::find(all.begin(), all.end(), function) == all.end()) all.push_back(function);
            i = end - 1;
        }
    }
    lifts_.clear();
    for (const auto& [object, height] : rises)
        if (const auto f = falls.find(object); f != falls.end() && f->second == height && height > 0) lifts_[object] = height;
    // Of an object, only what happens to it from outside: somebody uses it, or something sets it off. The rest is what
    // these two do.
    const auto outside = [](const std::string& f) {
        const size_t at = f.find("::");
        return at == f.npos || f.substr(at) == "::use" || f.substr(at) == "::ontrigger";
    };
    for (auto& entry : functions_) {
        std::vector<std::string> all = entry.second;
        std::set<std::string> seen(all.begin(), all.end());
        for (size_t i = 0; i < all.size(); ++i)
            if (const auto c = outside(all[i]) && all[i].find("::") != std::string::npos ? callers.end() : callers.find(all[i]); c != callers.end())
                for (const std::string& by : c->second)
                    if (seen.insert(by).second) all.push_back(by);
        all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string& f) { return !outside(f); }), all.end());
        entry.second = std::move(all);
    }
    for (auto it = functions_.begin(); it != functions_.end();) it = it->second.empty() ? functions_.erase(it) : std::next(it);
}

bool Openers::shot(const Entity& e) {
    return (e.className == "idProp_Breakable" || e.className == "idBreakable") && e.present() && !e.targets.empty();
}

bool Openers::taken(const Entity& e) { return e.present() && !e.targets.empty() && !e.actor && !e.fields.text("inventoryDecl").empty(); }

// What feeds a field with power, and can be shot.
bool Openers::isLiveCore(World& world, const Entity& e) {
    const RegimeTileLogic* const tile = e.className == "idRegimeTile" && e.present() ? tileOf(world.get(e.id)) : nullptr;
    return tile && tile->powered() && e.fields.boolean("damageable") && e.fields.number("nonEMPDamageScale", 1) > 0;
}

// A switch that goes off when the right thing hits it, such as a bolt with a charge.
bool Openers::isTarget(World& world, const Entity& e) {
    return e.className == "idTrigger_TakeDamage" && e.present() && e.activatable && e.logic && !e.logic->idle() && world.get(e.id)->clipBounds.valid();
}

bool Openers::isBomb(World& world, const Entity& e) {
    if (e.className != "idProp_Breakable" || !e.present() || !e.fields.boolean("explodes")) return false;
    const auto* const logic = dynamic_cast<const BreakableLogic*>(world.get(e.id)->logic.get());
    return logic && !logic->broken();
}

// Many a trigger is only for the enemies, or for whoever tried the level out.
static bool forPlayer(const Field& f) { return f.boolean("playerCanActivate", true) || f.boolean("playerVehicleCanActivate") || f.boolean("anyVehicleCanActivate"); }

// Whether these orders lead whoever gets them to that place.
static bool sendsTo(World& world, const Entity& orders, const Aabb& place) {
    const Vec3 more{kSentNear, kSentNear, kSentNear};
    const Aabb near{place.min - more, place.max + more};
    for (const SceneStep& s : readScene(orders.fields)) {
        if (s.kind != SceneStep::Kind::MoveTo) continue;
        const Entity* const to = s.spot ? nullptr : world.find(s.entity);
        if ((s.spot && near.overlaps({s.at, s.at})) || (to && near.overlaps({to->origin, to->origin}))) return true;
    }
    return false;
}

// Who points at whom, the other way round. That only changes when something new comes into the level. In a fight that is
// often, and to read it all again takes long: only what is new is added, unless what was there is no longer the same.
void Openers::know(const World& world) const {
    const std::deque<Entity>& all = world.entities();
    if (known_ == &world && count_ == all.size()) return;
    bool more = known_ == &world && count_ < all.size();
    // The targets of what a layer brings are only there from then on. And a part of the level may have been named before.
    for (size_t i = 0; more && i < all.size(); ++i) more = i < count_ ? all[i].targets.size() == pointsAt_[i] : all[i].className != "idDynamicEntity";
    if (!more) known_ = &world, count_ = 0, pointsAt_.clear(), parts_.clear(), begins_ = {}, by_.clear(), calls_.clear(), things_.clear(), boxes_.clear(), losses_.clear(), spawns_.clear(), grouped_.clear(), named_.clear();
    if (!more)
        for (const EntityId id : world.ofClass("idDynamicEntity"))
            if (const std::string& name = all[size_t(id)].name; !name.empty()) parts_.insert(name), begins_[uint8_t(std::tolower(uint8_t(name[0])))] = begins_[uint8_t(std::toupper(uint8_t(name[0])))] = true;
    const std::function<void(const Field&, const std::string&)> look = [&](const Field& f, const std::string& self) {
        for (const Field& c : f.children)
            if (c.block) look(c, self);
            else if (!c.value.empty() && begins_[uint8_t(c.value[0])] && !sameName(c.value, self) && parts_.count(c.value)) named_.insert(lowerName(c.value));
    };
    for (; count_ < all.size(); ++count_) {
        const Entity& e = all[count_];
        pointsAt_.push_back(e.targets.size());
        if (!parts_.empty()) look(e.fields, e.name);
        if (const std::string t = e.fields.text("inventoryDecl"); !t.empty()) things_[lowerName(t)].push_back(e.id);
        if (const std::string t = e.fields.text("scriptObject.s_InventoryItem"); !t.empty()) boxes_[lowerName(t)].push_back(e.id);
        if (e.className == "idEncounterGroupMgr")
            for (const Field* g : e.fields.list("groups")) {
                const std::string group = lowerName(g->text("groupName"));
                const auto add = [&](const Field& of, const char* list) {
                    for (const Field* t : of.list(list)) {
                        const std::string to = lowerName(t->text("target")), type = t->text("type"), op = t->text("op");
                        const bool alive = type == "GROUP_MEMBERS_ALIVE";
                        if (to.empty() || (alive ? op.compare(0, 22, "TRIGGEROP_GREATER_THAN") == 0 : type != "GROUP_MEMBERS_DEAD")) continue;
                        losses_.push_back({e.id, group, to, alive, int(t->number("value")) - int(op == "TRIGGEROP_LESS_THAN")});
                    }
                };
                add(*g, "triggers");
                for (const Field* stage : g->list("combatStages")) add(*stage, "stageTriggers");
            }
        if (const std::string group = e.fields.text("aiEditable.groupName"); !group.empty()) grouped_.push_back({e.id, lowerName(group)});
        if (const std::string group = e.className == "idTarget_Spawn" ? e.fields.text("spawnEditable.groupName") : ""; !group.empty()) spawns_.push_back({e.id, lowerName(group)});
        for (const std::string& t : e.targets) by_[lowerName(t)].push_back(e.id);
        for (const std::string& t : orderedTriggers(e)) by_[lowerName(t)].push_back(e.id);
        if (const std::string t = e.className == "idGuiEntity" ? e.fields.text("target") : ""; !t.empty()) by_[lowerName(t)].push_back(e.id);  // a console
        // A lever that a script moves something with.
        if (const Field* script = e.fields.find("scriptObject"))
            for (const Field& f : script->children)
                if (!f.block && !f.value.empty()) {
                    if (f.key != "type") by_[lowerName(f.value)].push_back(e.id);
                    else calls_[lowerName(f.value) + "::use"].push_back(e.id), calls_[lowerName(f.value) + "::ontrigger"].push_back(e.id);
                }
        if (const std::string t = e.fields.text("spawner"); !t.empty()) by_[lowerName(t)].push_back(e.id);
        if (const std::string f = e.fields.text("call"); !f.empty()) calls_[lowerName(f)].push_back(e.id);
        for (const char* death : {"aiEditable.death.trigger", "spawnEditable.deathTrigger", "deathTrigger"})
            if (const std::string t = e.fields.text(death); !t.empty()) by_[lowerName(t)].push_back(e.id);
    }
}

const std::vector<EntityId>& Openers::of(const World& world, const ByName& all, const std::string& item) const {
    static const std::vector<EntityId> none;
    know(world);
    const auto it = all.find(lowerName(item));
    return it == all.end() ? none : it->second;
}

bool Openers::untouched(const World& world, const Entity& e) const {
    know(world);
    const std::string name = lowerName(e.name);
    return e.className == "idDynamicEntity" && e.bindParent == kNoEntity && e.targets.empty() && !mentioned_.count(name) && !named_.count(name);
}

std::vector<EntityId> Openers::callers(const World& world, const Entity& door) const {
    know(world);
    std::vector<EntityId> out;
    if (const auto f = functions_.find(lowerName(door.name)); f != functions_.end())
        for (const std::string& function : f->second)
            if (const auto by = calls_.find(function); by != calls_.end())
                for (const EntityId id : by->second)
                    if (const Entity& e = world.entities()[size_t(id)]; e.active && e.clipBounds.valid() && (e.className == "idTrigger" || e.className == "idTrigger_Facing")) out.push_back(id);
    return out;
}

std::vector<EntityId> Openers::showers(const World& world, const Entity& bar) const {
    know(world);
    std::vector<EntityId> out;
    if (const auto f = shows_.find(lowerName(bar.name)); f != shows_.end())
        for (const std::string& function : f->second)
            if (const auto by = calls_.find(function); by != calls_.end()) out.insert(out.end(), by->second.begin(), by->second.end());
    return out;
}

bool Openers::scripted(World& world, const Entity& e) const {
    const std::string name = lowerName(e.name);
    if (functions_.count(name)) return true;
    know(world);
    const auto it = by_.find(name);
    return it != by_.end() && std::any_of(it->second.begin(), it->second.end(), [&](EntityId id) {
        const Entity* const other = world.get(id);
        const Field* const script = other ? other->fields.find("scriptObject") : nullptr;
        return script && std::any_of(script->children.begin(), script->children.end(), [&](const Field& f) { return !f.block && f.key != "type" && lowerName(f.value) == name; });
    });
}

EntityId Openers::find(World& world, const Entity& door, Vec3 from, const std::set<EntityId>& except) const {
    know(world);
    auto& by = by_;
    const auto& calls = calls_;
    // What the dead of a group set off changes, so that is added for this time only.
    std::vector<std::pair<std::string, size_t>> before;
    // And what comes once so many of a group are dead.
    std::unordered_map<std::string, std::vector<EntityId>> members;
    if (!losses_.empty()) {
        for (const auto& [id, group] : grouped_)
            if (const Entity& e = world.entities()[size_t(id)]; e.active && e.actor && e.actor->kind == ActorKind::Ai) members[group].push_back(id);
        // Those yet to come count by what makes them.
        for (const auto& [id, group] : spawns_)
            if (world.entities()[size_t(id)].active) members[group].push_back(id);
    }
    for (const Losses& l : losses_) {
        const auto m = members.find(l.group);
        if (m == members.end() || !world.entities()[size_t(l.manager)].active) continue;
        const World::GroupCount n = world.countGroup(l.group);
        if (l.alive ? n.alive <= l.count && n.alive + n.dead > 0 : n.dead >= l.count) continue;  // it has happened
        std::vector<EntityId>& all = by[l.target];
        before.push_back({l.target, all.size()});
        all.insert(all.end(), m->second.begin(), m->second.end());
    }
    EntityId found = kNoEntity;
    std::unordered_set<EntityId> seen{door.id};
    std::vector<EntityId> now{door.id};
    // What is there already is not brought by that; somebody closes it behind the player.
    const auto puts = [&](const Entity& e) { return door.present() && e.className == "idTarget_Show"; };
    for (int step = 0; step < kSteps && !now.empty(); ++step) {
        std::vector<EntityId> next;
        const auto add = [&](const std::unordered_map<std::string, std::vector<EntityId>>& who, const std::string& name) {
            if (const auto it = who.find(name); it != who.end())
                for (const EntityId id : it->second)
                    if (const Entity* e = world.get(id); e && e->active && (step > 0 || !puts(*e)) && seen.insert(id).second) next.push_back(id);
        };
        for (size_t i = 0; i < now.size(); ++i) {
            const std::string name = lowerName(world.get(now[i])->name);
            const size_t had = next.size();
            add(by, name);
            // Panels only pass it on, sometimes along a whole corridor.
            for (size_t k = had; k < next.size();)
                if (const Entity& e = *world.get(next[k]); e.className == "idRegimeTile" && !isLiveCore(world, e)) now.push_back(e.id), next.erase(next.begin() + std::ptrdiff_t(k));
                else ++k;
            if (const auto f = functions_.find(name); f != functions_.end())
                for (const std::string& function : f->second) add(calls, function);
        }
        // A trigger that waits for somebody else: whatever sends them there.
        for (size_t i = 0, n = next.size(); i < n; ++i) {
            const Entity& e = *world.get(next[i]);
            const std::string who = e.className == "idTrigger" && e.clipBounds.valid() ? e.fields.text("entityCanActivate") : "";
            // Or for any of the enemies: whoever has orders to go there, or what makes him.
            if (e.className == "idTrigger" && e.clipBounds.valid() && who.empty() && e.fields.boolean("aiCanActivate") && !forPlayer(e.fields))
                for (const Entity& orders : world.entities()) {
                    if (!orders.active || orders.className != "idTarget_ActionScript" || !sendsTo(world, orders, e.clipBounds)) continue;
                    for (const std::string& t : orders.targets)
                        if (const Entity* const sent = world.find(t); sent && sent->active && seen.insert(sent->id).second) next.push_back(sent->id);
                }
            const Entity* const other = who.empty() ? nullptr : world.find(who);
            if (!other || !other->actor || other->id == world.player()) continue;
            if (const auto it = by.find(lowerName(who)); it != by.end())
                for (const EntityId id : it->second)
                    if (const Entity* orders = world.get(id); orders && orders->active && orders->className == "idTarget_ActionScript" && sendsTo(world, *orders, e.clipBounds) && seen.insert(id).second) next.push_back(id);
        }
        EntityId best = kNoEntity;
        float least = 1e30f;
        for (const EntityId id : next) {
            const Entity& e = *world.get(id);
            if (!e.present() || except.count(id)) continue;
            // Some wait for somebody else.
            const std::string who = e.className == "idTrigger" ? e.fields.text("entityCanActivate") : "";
            const bool waits = (e.className == "idTrigger" || e.className == "idTrigger_Facing") && e.activatable && e.logic && !e.logic->idle() && (who.empty() ? forPlayer(e.fields) : world.find(who) == world.get(world.player()));
            const bool lives = e.actor && e.actor->kind == ActorKind::Ai && !e.actor->dead;
            if (!waits && !lives && !shot(e) && !taken(e) && !world.promptOf(e) && !isShot(world, e)) continue;
            if (const float d = length(e.origin - from); d < least) least = d, best = id;
        }
        if (found = best; found != kNoEntity) break;
        now = std::move(next);
    }
    for (auto it = before.rbegin(); it != before.rend(); ++it) by[it->first].resize(it->second);
    return found;
}

std::vector<EntityId> Openers::heldBy(World& world, const Entity& lock) {
    constexpr float kReach = 130, kSame = 8;
    std::vector<EntityId> out;
    float best = kReach;
    for (const bool find : {true, false})
        for (const EntityId id : world.doors()) {
            const Entity& d = *world.get(id);
            const float away = d.present() ? length(d.origin - lock.origin) : kReach;
            if (away >= kReach || (!find && away > best + kSame)) continue;
            if (const DoorLogic* door = doorOf(world.get(d.id)); !door || !door->locked()) continue;
            if (find) best = std::min(best, away);
            else out.push_back(d.id);
        }
    return out;
}

EntityId Openers::lockOn(World& world, const Entity& door, const std::function<bool(const std::string& item)>& has) {
    for (const EntityId id : world.ofClass("idProp_LockGrinder")) {
        const Entity& e = *world.get(id);
        if (!e.present() || !world.promptOf(e) || !has(lowerName(e.fields.text("requiredInvDecl", "inventory/lockgrinder")))) continue;
        const std::vector<EntityId> held = heldBy(world, e);
        if (std::find(held.begin(), held.end(), door.id) != held.end()) return e.id;
    }
    return kNoEntity;
}

const Entity* Openers::gateOf(World& world, const Entity& turned) {
    if (!turned.fields.find("scriptObject.playerClip") || !world.promptOf(turned)) return nullptr;
    const Entity* gate = world.find(turned.fields.text("scriptObject.playerClip"));
    return gate && gate->present() ? gate : nullptr;
}

}  // namespace rage::game
