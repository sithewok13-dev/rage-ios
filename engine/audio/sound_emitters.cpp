#include "engine/audio/sound_emitters.h"

#include <algorithm>
#include <cmath>

namespace rage {

bool readSoundEmitter(const DeclNode& entity, SoundEmitterDef& out) {
    out = SoundEmitterDef();
    const DeclNode* def = entity.child("entityDef");
    if (!def || def->string("class") != "idSound") return false;
    const DeclNode* edit = def->child("edit");
    if (!edit) return false;
    out.entity = std::string(def->value());
    if (const DeclNode* layers = entity.child("layers"))
        for (const DeclNode& n : layers->children)
            for (const DeclToken& t : n.tokens) out.layers.emplace_back(t.text);
    out.sound = std::string(edit->string("soundShader"));
    out.voiceOver = std::string(edit->string("voiceOver"));
    out.position = {float(edit->number("spawnPosition.x")), float(edit->number("spawnPosition.y")),
                    float(edit->number("spawnPosition.z"))};
    out.wait = float(std::clamp(edit->number("wait"), 0.0, 1e6));
    out.random = float(std::clamp(edit->number("random"), 0.0, 1e6));
    out.waitForTrigger = edit->boolean("waitForTrigger");
    if (const DeclNode* p = edit->child("parms")) out.overrides.push_back(*p);
    return (!out.sound.empty() || !out.voiceOver.empty() || out.waitForTrigger) && isFinite(out.position);
}

std::string textOfEmitters(const Decl& entities) {
    std::string out;
    SoundEmitterDef def;
    const std::vector<DeclNode>& all = entities.root().children;
    const char* const end = entities.text().data() + entities.text().size();
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].key() != "entity" || !readSoundEmitter(all[i], def)) continue;
        // Up to where the next one begins.
        const char* const from = all[i].key().data();
        const char* const to = i + 1 < all.size() && !all[i + 1].tokens.empty() ? all[i + 1].key().data() : end;
        if (from < to) out.append(from, size_t(to - from)), out += '\n';
    }
    return out;
}

int SoundEmitters::load(const Decl& entities) {
    clear();
    SoundEmitterDef def;
    for (const DeclNode& node : entities.root().children) {
        if (node.key() != "entity" || !readSoundEmitter(node, def)) continue;
        Emitter e;
        e.sound = def.sound;
        const auto decl = sounds_.library().find(def.sound);
        if (decl) e.parms = decl->parms;
        if (!def.voiceOver.empty()) {
            e.recordings = sounds_.library().voiceOverSamples(def.voiceOver);
            if (!decl) e.parms.group = SoundGroup::Voice;
        }
        if (!decl && e.recordings.empty() && !def.waitForTrigger) continue;  // its recordings are not in the data
        for (const DeclNode& p : def.overrides) e.parms.apply(p);
        sounds_.library().resolve(e.parms);
        e.ownWords = !def.overrides.empty();
        if (const auto line = e.recordings.empty() ? nullptr : sounds_.library().find(e.recordings[0])) e.words = line->parms;
        for (const DeclNode& p : def.overrides) e.words.apply(p);
        e.words.group = SoundGroup::Voice;
        sounds_.library().resolve(e.words);
        e.entity = def.entity;
        e.layers = std::move(def.layers);
        e.position = def.position;
        e.wait = def.wait;
        e.random = def.random;
        e.waitForTrigger = def.waitForTrigger;
        byName_.emplace(e.entity, emitters_.size());
        emitters_.push_back(std::move(e));
        start(emitters_.back());
    }
    return int(emitters_.size());
}

void SoundEmitters::clear() {
    for (Emitter& e : emitters_) sounds_.stop(e.handle, 0.05f, "all stopped");
    emitters_.clear();
    byName_.clear();
}

void SoundEmitters::setActiveLayers(const std::function<bool(std::string_view)>& isActive) {
    for (Emitter& e : emitters_) {
        const bool active = !isActive || e.layers.empty() || std::any_of(e.layers.begin(), e.layers.end(), isActive);
        if (active == e.active) continue;
        e.active = active;
        if (active) {
            start(e);
        } else {
            sounds_.stop(e.handle, 0.3f);
            e.handle = 0;
            e.running = false;
        }
    }
}

void SoundEmitters::start(Emitter& e) {
    e.running = !e.waitForTrigger;
    // Repeating sounds are spread out, or all of them would play at once when the level starts.
    // What goes on and on has nothing to repeat, and would only be lacking for a while.
    e.countdown = e.wait > 0 && !e.parms.has(SoundParms::Looping) ? e.wait * sounds_.random().unit() : 0;
}

void SoundEmitters::play(Emitter& e) {
    PlayOptions o = at(e.position);
    o.parms = &e.parms, o.loudspeaker = true;
    const std::string& name =
        e.recordings.empty()
            ? e.sound
            : e.recordings[e.picker.pick(e.recordings.size(), e.parms.has(SoundParms::Sequential), sounds_.random())];
    e.handle = sounds_.play(name, o);
    if (e.faded != 0) sounds_.fade(e.handle, e.faded, 0);
}

SoundEmitters::Emitter* SoundEmitters::find(std::string_view entity) {
    const auto it = byName_.find(std::string(entity));
    return it == byName_.end() ? nullptr : &emitters_[it->second];
}

bool SoundEmitters::trigger(std::string_view entity) {
    Emitter* e = find(entity);
    if (!e || !e->active || (e->recordings.empty() && !sounds_.library().find(e->sound))) return false;
    e->running = true;
    e->countdown = 0;
    return true;
}

SoundHandle SoundEmitters::say(std::string_view entity, const std::string& sound) {
    Emitter* e = find(entity);
    if (!e || !e->active) return 0;
    PlayOptions o = at(e->position);
    o.parms = &e->parms, o.loudspeaker = true;
    sounds_.stop(e->handle);
    return e->handle = sounds_.play(sound, o);
}

bool SoundEmitters::speak(std::string_view entity, const std::string& recording, SoundHandle& sound) {
    Emitter* e = find(entity);
    if (!e || !e->active || !e->ownWords) return false;
    PlayOptions o = at(e->position);
    o.parms = &e->words, o.loudspeaker = true;
    sounds_.stop(e->handle, 0.05f, "next line");
    sound = e->handle = sounds_.play(recording, o);
    return true;
}

void SoundEmitters::on(std::string_view entity, const std::string& sound) {
    Emitter* e = find(entity);
    if (!e) return;
    e->faded = 0;
    if (sound != e->sound) {
        e->running = false;
        say(entity, sound);
    } else {
        sounds_.stop(e->handle);
        e->handle = 0;
        trigger(entity);
    }
}

void SoundEmitters::fade(std::string_view entity, float db, float seconds) {
    Emitter* e = find(entity);
    if (!e || !std::isfinite(db)) return;
    e->faded = db;
    sounds_.fade(e->handle, db, seconds);
}

bool SoundEmitters::stop(std::string_view entity, float fade) {
    Emitter* e = find(entity);
    if (!e) return false;
    e->running = false;
    sounds_.stop(e->handle, fade);
    e->handle = 0;
    return true;
}

bool SoundEmitters::setPosition(std::string_view entity, Vec3 position) {
    Emitter* e = find(entity);
    if (!e || !isFinite(position)) return false;
    e->position = position;
    sounds_.setPosition(e->handle, position);
    return true;
}

SoundHandle SoundEmitters::handle(std::string_view entity) const {
    const auto it = byName_.find(std::string(entity));
    return it == byName_.end() ? 0 : emitters_[it->second].handle;
}

void SoundEmitters::update(float seconds) {
    for (Emitter& e : emitters_) {
        if (!e.active || !e.running) continue;
        if (e.countdown > 0 && (e.countdown -= seconds) > 0) continue;
        if (e.parms.has(SoundParms::Looping)) {
            // A looping sound stays, whether it is in range or not.
            if (!sounds_.playing(e.handle)) play(e);
            e.running = e.handle == 0;  // try again if there was no room
            continue;
        }
        play(e);
        if (e.wait > 0)
            e.countdown = std::max(0.1f, e.wait + e.random * (2 * sounds_.random().unit() - 1));
        else
            e.running = false;
    }
}

}  // namespace rage
