#include "engine/anim/md6_def.h"

#include <algorithm>

#include "engine/formats/decl.h"
#include "engine/formats/resources.h"

namespace rage {
namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

// The words of a statement after the key, without brackets: "trans ( 1 2 3 )" gives 1 2 3.
std::vector<std::string_view> words(const DeclNode& node) {
    std::vector<std::string_view> out;
    for (size_t i = 1; i < node.tokens.size(); ++i)
        if (node.tokens[i].kind != DeclToken::Kind::Symbol) out.push_back(node.tokens[i].text);
    return out;
}
std::string word(const DeclNode& node) {
    const auto w = words(node);
    return w.empty() ? std::string() : std::string(w[0]);
}
void numbers(const DeclNode& node, float* out, size_t count) {
    const auto w = words(node);
    for (size_t i = 0; i < count && i < w.size(); ++i) {
        double v = 0;
        if (parseDeclNumber(w[i], v) && std::isfinite(v)) out[i] = float(v);
    }
}
Vec3 vector(const DeclNode& node) {
    float v[3] = {};
    numbers(node, v, 3);
    return {v[0], v[1], v[2]};
}

template <class T, class Match>
const T* findIn(const SharedEntries<T>& list, Match&& match) {
    auto it = std::find_if(list.begin(), list.end(), match);
    return it == list.end() ? nullptr : &*it;
}

void readEvents(const DeclNode& block, Md6Def& out) {
    for (const DeclNode& anim : block.children) {
        if (!same(anim.key(), "anim")) continue;
        AnimEvents list;
        list.anim = word(anim);
        for (const DeclNode& e : anim.children) {
            if (!same(e.key(), "event")) continue;
            AnimEvent event;
            event.type = word(e);
            for (const DeclNode& p : e.children) {
                float frame = 0;
                if (same(p.key(), "frame")) {
                    numbers(p, &frame, 1);
                    event.frame = int(clampf(frame, 0, 65535));
                } else if (!same(p.key(), "row") && !same(p.key(), "locked")) {  // editor layout only
                    std::string value;
                    for (std::string_view w : words(p)) value += (value.empty() ? "" : " ") + std::string(w);
                    event.parameters.emplace_back(std::string(p.key()), std::move(value));
                }
            }
            list.events.push_back(std::move(event));
        }
        std::stable_sort(list.events.begin(), list.events.end(),
                         [](const AnimEvent& a, const AnimEvent& b) { return a.frame < b.frame; });
        out.events.push_back(std::move(list));
    }
}

void readTags(const DeclNode& block, Md6Def& out) {
    for (const DeclNode& prop : block.children)
        for (const DeclNode& t : prop.children) {
            if (!same(t.key(), "tag")) continue;
            JointTag tag;
            tag.prop = word(prop);
            tag.name = word(t);
            if (const DeclNode* n = t.child("parent")) tag.joint = word(*n);
            if (const DeclNode* n = t.child("trans")) tag.offset.translation = vector(*n);
            if (const DeclNode* n = t.child("rot")) {
                float q[4] = {0, 0, 0, 0};
                numbers(*n, q, 4);
                // Written the other way round than in the clips: else exhausts blow into the car and mortars fire into the ground.
                tag.offset.rotation = conjugate(normalize(Quat{q[0], q[1], q[2], q[3]}));  // some are all zero
            }
            out.tags.push_back(std::move(tag));
        }
}

void readGroups(const DeclNode& block, Md6Def& out) {
    for (const DeclNode& g : block.children) {
        JointGroup group;
        group.kind = std::string(g.key());
        group.name = word(g);
        for (const DeclNode& m : g.children) {
            JointGroup::Member member;
            member.joint = std::string(m.key());
            if (const DeclNode* n = m.child("radius")) numbers(*n, &member.radius, 1);
            if (const DeclNode* n = m.child("offset")) member.offset = vector(*n);
            if (const DeclNode* n = m.child("weight")) numbers(*n, &member.weight, 1);
            if (const DeclNode* n = m.child("surfType")) member.surfaceType = word(*n);
            group.members.push_back(std::move(member));
        }
        out.groups.push_back(std::move(group));
    }
}

}  // namespace

const AnimAlias* Md6Def::alias(std::string_view n) const {
    return findIn(aliases, [&](const AnimAlias& a) { return same(a.name, n); });
}
const AnimEvents* Md6Def::eventsOf(std::string_view anim) const {
    return findIn(events, [&](const AnimEvents& a) { return same(a.anim, anim); });
}
const JointTag* Md6Def::tag(std::string_view prop, std::string_view n) const {
    return findIn(tags, [&](const JointTag& t) { return same(t.prop, prop) && (n.empty() || same(t.name, n)); });
}
const JointGroup* Md6Def::group(std::string_view kind, std::string_view n) const {
    return findIn(groups, [&](const JointGroup& g) { return same(g.kind, kind) && same(g.name, n); });
}

bool parseMd6Def(std::string text, Md6Def& out, std::string& error) {
    out = Md6Def();
    Decl decl;
    if (!decl.parse(std::move(text), error)) return false;
    const DeclNode& body = decl.body();
    if (const DeclNode* init = body.child("init")) {
        if (const DeclNode* n = init->child("inherit")) out.inherit = word(*n);
        if (const DeclNode* n = init->child("mesh")) out.mesh = word(*n);
        if (const DeclNode* n = init->child("offset")) out.offset = vector(*n), out.hasOffset = true;
    }
    if (const DeclNode* n = body.child("events")) readEvents(*n, out);
    if (const DeclNode* n = body.child("aliases"))
        for (const DeclNode& a : n->children) {
            AnimAlias alias;
            for (const DeclNode& line : a.children) {
                if (same(line.key(), "name")) alias.name = word(line);
                if (same(line.key(), "anim")) alias.anims.push_back(word(line));
            }
            if (!alias.name.empty()) out.aliases.push_back(std::move(alias));
        }
    if (const DeclNode* n = body.child("props")) readTags(*n, out);
    if (const DeclNode* n = body.child("jointGroups")) readGroups(*n, out);
    return true;
}

void inheritMd6Def(Md6Def& child, const Md6Def& parent) {
    if (child.mesh.empty()) child.mesh = parent.mesh;
    if (!child.hasOffset) child.offset = parent.offset, child.hasOffset = parent.hasOffset;
    // Each search only looks at the child's own entries, not at the ones added here.
    const Md6Def own = child;
    for (auto a = parent.aliases.begin(); a != parent.aliases.end(); ++a)
        if (!own.alias(a->name)) child.aliases.push_back(a.shared());
    for (auto e = parent.events.begin(); e != parent.events.end(); ++e)
        if (!own.eventsOf(e->anim)) child.events.push_back(e.shared());
    for (auto t = parent.tags.begin(); t != parent.tags.end(); ++t)
        if (!own.tag(t->prop, t->name)) child.tags.push_back(t.shared());
    for (auto g = parent.groups.begin(); g != parent.groups.end(); ++g)
        if (!own.group(g->kind, g->name)) child.groups.push_back(g.shared());
}

std::shared_ptr<const Md6Def> KnownMd6Defs::find(const std::string& key) const {
    std::lock_guard<std::mutex> l(lock_);
    const auto it = defs_.find(key);
    return it == defs_.end() ? nullptr : it->second;
}

void KnownMd6Defs::add(std::string key, std::shared_ptr<const Md6Def> def) {
    std::lock_guard<std::mutex> l(lock_);
    defs_.emplace(std::move(key), std::move(def));
}

bool loadMd6Def(const GameData& game, std::string_view name, Md6Def& out, std::string& error, KnownMd6Defs* known) {
    out = Md6Def();
    std::string next(name);
    for (int depth = 0; !next.empty(); ++depth) {
        if (depth == 16) return error = "md6Def: inheritance does not end in " + std::string(name), false;
        std::string key = next;
        std::transform(key.begin(), key.end(), key.begin(), lower);
        std::shared_ptr<const Md6Def> def = known ? known->find(key) : nullptr;
        if (!def) {
            const GameData::Hit hit = game.find("md6Def", next);
            if (!hit) return error = "md6Def not found: " + next, false;
            std::vector<uint8_t> bytes;
            const auto read = std::make_shared<Md6Def>();
            if (!game.read(hit, bytes, error) || !parseMd6Def(std::string(bytes.begin(), bytes.end()), *read, error)) {
                error = next + ": " + error;
                return false;
            }
            def = read;
            if (known) known->add(std::move(key), def);
        }
        next = def->inherit;
        if (depth == 0) {
            out = *def;
            out.name = std::string(name);
        } else {
            inheritMd6Def(out, *def);
        }
    }
    out.aliases.shrink_to_fit(), out.events.shrink_to_fit(), out.tags.shrink_to_fit(), out.groups.shrink_to_fit();
    return true;
}

std::vector<const AnimEvent*> eventsBetween(const AnimEvents& events, float from, float to) {
    std::vector<const AnimEvent*> out;
    const bool wrapped = to < from;
    for (const AnimEvent& e : events.events)
        if (float(e.frame) >= from && (wrapped || float(e.frame) < to)) out.push_back(&e);
    if (wrapped)
        for (const AnimEvent& e : events.events)
            if (float(e.frame) < to) out.push_back(&e);
    return out;
}

const std::string& Skin::replace(const std::string& material) const {
    for (const auto& m : materials)
        if (same(m.first, material)) return m.second;
    return material;
}

bool parseSkins(std::string text, std::vector<Skin>& out, std::string& error) {
    out.clear();
    Decl decl;
    if (!decl.parse(std::move(text), error)) return false;
    for (const DeclNode& s : decl.body().children) {
        if (!s.hasBlock) continue;
        Skin skin;
        skin.name = std::string(s.key());
        for (const DeclNode& line : s.children)
            for (size_t i = 0; i + 1 < line.tokens.size(); i += 2)  // usually one pair per line
                skin.materials.emplace_back(std::string(line.tokens[i].text), std::string(line.tokens[i + 1].text));
        out.push_back(std::move(skin));
    }
    return true;
}

}  // namespace rage
