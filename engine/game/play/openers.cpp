#include "engine/game/play/openers.h"
#include "engine/game/world/entities.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace rage::game {
namespace {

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
    functions_.clear();
    const std::string s = withoutComments(script);
    std::string function;
    std::map<std::string, std::set<std::string>> callers;
    std::map<std::string, float> rises, falls;
    int depth = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '{') {
            if (depth++) continue;
            const size_t close = s.find_last_of(')', i), open = close == s.npos ? s.npos : s.find_last_of('(', close);
            const size_t before = s.find_last_of(";}", i);
            function = open == s.npos || (before != s.npos && before > open) ? "" : lowerName(wordBefore(s, open));
        } else if (s[i] == '(' && depth && function.find("::") != function.npos) {
            // An object that does it by way of another function of its own.
            std::string called = lowerName(wordBefore(s, i));
            if (called.compare(0, 5, "self.") == 0) called.erase(0, 5);
            // One that goes up by so much, and down again.
            const size_t object = function.find("::");
            if (called == "move" && function.compare(object, function.npos, "::ontrigger") == 0) {
                const std::string how = lowerName(s.substr(i + 1, 40));
                const size_t up = how.find("dir_up"), down = how.find("dir_down"), comma = how.find(','), end = how.find(')');
                if (comma < end && end != how.npos && std::min(up, down) < comma) (up < down ? rises : falls)[function.substr(0, object)] = std::strtof(how.c_str() + comma + 1, nullptr);
            }
            if (!called.empty() && called.find_first_of(":.") == called.npos) callers[function.substr(0, function.find("::") + 2) + called].insert(function);
        } else if (s[i] == '}') {
            depth = std::max(0, depth - 1);
        } else if (s[i] == '$' && depth && !function.empty()) {
            size_t end = i + 1;
            while (end < s.size() && letter(s[end])) ++end;
            const std::string name = lowerName(s.substr(i + 1, end - i - 1));
            const size_t at = s.find_first_not_of(" \t", end);
            bool does = false;
            if (at != s.npos && s[at] == '.')
                for (const std::string_view what : {".open", ".activate", ".move", ".moveto", ".hide", ".remove"})
                    does |= lowerName(s.substr(at, what.size())) == what && at + what.size() < s.size() && !letter(s[at + what.size()]);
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
    // Of an object, only what happens to it from outside: somebody uses it, or something sets it off.
    const auto outside = [](const std::string& f) {
        const size_t at = f.find("::");
        return at == f.npos || f.compare(at, f.npos, "::use") == 0 || f.compare(at, f.npos, "::ontrigger") == 0;
    };
    for (auto& [name, all] : functions_) {
        std::vector<std::string> from;
        for (size_t i = 0; i < all.size(); ++i) {
            const std::string f = all[i];
            if (outside(f)) {
                from.push_back(f);
                continue;
            }
            if (const auto c = callers.find(f); c != callers.end())
                for (const std::string& caller : c->second)
                    if (std::find(all.begin(), all.end(), caller) == all.end()) all.push_back(caller);
        }
        all = std::move(from);
    }
    for (auto it = functions_.begin(); it != functions_.end();) it = it->second.empty() ? functions_.erase(it) : std::next(it);
}

bool Openers::shot(const Entity& e) {
    return (e.className == "idProp_Breakable" || e.className == "idBreakable") && e.present() && !e.targets.empty();
}

bool Openers::taken(const Entity& e) { return e.present() && !e.targets.empty() && !e.actor && !e.fields.text("inventoryDecl").empty(); }

// Who points at whom, the other way round.
Openers::Links Openers::linksOf(World& world) {
    Links out;
    out.known = true;
    auto& [by, calls, known] = out;
    for (const Entity& e : world.entities()) {
        if (!e.active) continue;
        for (const std::string& t : e.targets) by[lowerName(t)].push_back(e.id);
        if (const std::string t = e.className == "idGuiEntity" ? e.fields.text("target") : ""; !t.empty()) by[lowerName(t)].push_back(e.id);  // a console
        // A lever that a script moves something with.
        if (const Field* script = e.fields.find("scriptObject"))
            for (const Field& f : script->children)
                if (!f.block && !f.value.empty()) {
                    if (f.key != "type") by[lowerName(f.value)].push_back(e.id);
                    else calls[lowerName(f.value) + "::use"].push_back(e.id), calls[lowerName(f.value) + "::ontrigger"].push_back(e.id);
                }
        if (const std::string f = e.fields.text("call"); !f.empty()) calls[lowerName(f)].push_back(e.id);
        for (const char* death : {"aiEditable.death.trigger", "spawnEditable.deathTrigger", "deathTrigger"})
            if (const std::string t = e.fields.text(death); !t.empty()) by[lowerName(t)].push_back(e.id);
    }
    // And what comes once so many of a group are dead.
    std::unordered_map<std::string, std::vector<EntityId>> members;
    for (const Entity& e : world.entities())
        if (const std::string group = e.active && e.actor && e.actor->kind == ActorKind::Ai ? e.fields.text("aiEditable.groupName") : std::string(); !group.empty()) members[lowerName(group)].push_back(e.id);
    for (const Entity& e : world.entities()) {
        if (!e.active || e.className != "idEncounterGroupMgr" || members.empty()) continue;
        for (const Field* g : e.fields.list("groups")) {
            const std::string group = g->text("groupName");
            const auto m = members.find(lowerName(group));
            if (m == members.end()) continue;
            const int dead = world.countGroup(group).dead;
            for (const Field* t : g->list("triggers"))
                if (const std::string to = t->text("target"); !to.empty() && t->text("type") == "GROUP_MEMBERS_DEAD" && dead < t->number("value")) {
                    std::vector<EntityId>& all = by[lowerName(to)];
                    all.insert(all.end(), m->second.begin(), m->second.end());
                }
        }
    }
    return out;
}

EntityId Openers::find(World& world, const Entity& door, Vec3 from) const {
    if (!held_ || !links_.known) links_ = linksOf(world);
    const auto& [by, calls, listed] = links_;
    std::unordered_set<EntityId> seen{door.id};
    std::vector<EntityId> now{door.id};
    for (int step = 0; step < kSteps && !now.empty(); ++step) {
        std::vector<EntityId> next;
        const auto add = [&](const std::unordered_map<std::string, std::vector<EntityId>>& who, const std::string& name) {
            if (const auto it = who.find(name); it != who.end())
                for (const EntityId id : it->second)
                    if (seen.insert(id).second) next.push_back(id);
        };
        for (const EntityId id : now) {
            const std::string name = lowerName(world.get(id)->name);
            add(by, name);
            if (const auto f = functions_.find(name); f != functions_.end())
                for (const std::string& function : f->second) add(calls, function);
        }
        EntityId best = kNoEntity;
        float least = 1e30f;
        for (const EntityId id : next) {
            const Entity& e = *world.get(id);
            if (!e.present()) continue;
            // Some wait for somebody else.
            const std::string who = e.className.compare(0, 9, "idTrigger") == 0 ? e.fields.text("entityCanActivate") : "";
            const bool waits = (e.className == "idTrigger" || e.className == "idTrigger_Facing") && e.activatable && e.logic && !e.logic->idle() && (who.empty() || world.find(who) == world.get(world.player()));
            const bool lives = e.actor && e.actor->kind == ActorKind::Ai && !e.actor->dead;
            if (!waits && !lives && !shot(e) && !taken(e) && !world.promptOf(e)) continue;
            if (const float d = length(e.origin - from); d < least) least = d, best = id;
        }
        if (best != kNoEntity) return best;
        now = std::move(next);
    }
    return kNoEntity;
}

std::vector<EntityId> Openers::heldBy(World& world, const Entity& lock) {
    constexpr float kReach = 130, kSame = 8;
    std::vector<EntityId> out;
    float best = kReach;
    for (const bool find : {true, false})
        for (const Entity& d : world.entities()) {
            const float away = d.present() ? length(d.origin - lock.origin) : kReach;
            if (away >= kReach || (!find && away > best + kSame)) continue;
            if (const DoorLogic* door = doorOf(world.get(d.id)); !door || !door->locked()) continue;
            if (find) best = std::min(best, away);
            else out.push_back(d.id);
        }
    return out;
}

EntityId Openers::lockOn(World& world, const Entity& door, const std::function<bool(const std::string& item)>& has) {
    for (const Entity& e : world.entities()) {
        if (e.className != "idProp_LockGrinder" || !e.present() || !world.promptOf(e) || !has(lowerName(e.fields.text("requiredInvDecl", "inventory/lockgrinder")))) continue;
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
