// What goes on and on for as long as its cause does: the motor of a machine that walks, the fuse in a mutant's hand, the
// whirlwind that a mover carries about. Asked for anew in every step, so it is there after loading as well.
#include "engine/game/play/part.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {
namespace {

constexpr uint64_t kHumKey = 0x48554d0000000000ull;
constexpr float kHeard = 4096;  // units; none of these is made to be heard farther
constexpr float kBreast = 45;   // above the feet
constexpr double kSame = 0.2;   // seconds: what a script lets sound with the move is not heard twice

struct Alive {
    EntityId id = kNoEntity;
    std::string sound;
};

// Heard as it starts, while it moves, and as it slows down. Those of the first two that loop last as long as that does.
struct Moves {
    EntityId id = kNoEntity;
    std::string starts, goes, stops;
    bool startsOn = false, goesOn = false;
    MovePhase was = MovePhase::Still;
    bool known = false;  // what it did a step ago
    std::string told;    // the level's script had it make this sound
    double toldAt = 0;
};

class HumPart : public GamePart {
    const char* name() const override { return "hums"; }

    static bool loops(Game& g, const std::string& sound) {
        const Field* f = sound.empty() ? nullptr : g.assets().decls->find("sound", sound);
        return f && f->text("edit.parms.soundShaderFlags").find("SSF_LOOPING") != std::string::npos;
    }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal || e.text.compare(0, 13, "script sound ") != 0) return;
        for (Moves& m : moves_)
            if (m.id == e.entity) m.told = e.text2, m.toldAt = g.world().seconds();
    }

    void step(Game& g, const GameInput&) override {
        const auto& all = g.world().entities();
        for (; seen_ < all.size(); ++seen_) {
            const Entity& e = all[seen_];
            if (e.actor) {
                const std::string s = e.fields.text("aiEditable.sounds.sndAmbient");
                if (loops(g, s)) alive_.push_back({e.id, s});
            } else if (e.className == "idMover") {
                Moves m;
                m.id = e.id, m.starts = e.fields.text("sndAccel"), m.goes = e.fields.text("sndMove"), m.stops = e.fields.text("sndDecel");
                if (m.starts.empty() && m.goes.empty() && m.stops.empty()) continue;
                m.startsOn = loops(g, m.starts), m.goesOn = loops(g, m.goes);
                moves_.push_back(std::move(m));
            }
        }
        const Vec3 ear = g.playerEye();
        for (const Alive& a : alive_) {
            const Entity* const e = g.world().get(a.id);
            if (!e || !e->present() || !e->actor || e->actor->dead) continue;
            const Vec3 at = e->origin + Vec3{0, 0, kBreast};
            if (lengthSq(at - ear) < kHeard * kHeard) g.hum(kHumKey + uint64_t(a.id), a.sound, at, 0, 0);
        }
        for (Moves& m : moves_) {
            Entity* const e = g.world().get(m.id);
            if (!e || !e->active) continue;
            using Phase = MovePhase;
            const MoverLogic* const mover = moverOf(e);
            Phase is = mover ? mover->phase(g.world()) : Phase::Still;
            if (is == Phase::Still) is = scriptMovePhase(g.world(), m.id);
            const Phase was = m.known ? m.was : is;
            m.was = is, m.known = true;
            if (is == Phase::Still && was == Phase::Still) continue;
            const auto once = [&](const std::string& s) {
                if (!s.empty() && (s != m.told || g.world().seconds() > m.toldAt + kSame)) g.sound(s, e->origin, uint64_t(m.id));
            };
            const bool begins = was == Phase::Still || (was == Phase::SlowingDown && is != was && is != Phase::Still);
            if (begins && !m.startsOn) once(m.starts);
            if (is == Phase::Steady && (begins || was != is) && !m.goesOn) once(m.goes);
            if ((is == Phase::SlowingDown || is == Phase::Still) && was != Phase::SlowingDown) once(m.stops);
            const std::string* on = is == Phase::SpeedingUp && m.startsOn ? &m.starts : is == Phase::Steady && m.goesOn ? &m.goes : nullptr;
            if (on && *on != m.told && lengthSq(e->origin - ear) < kHeard * kHeard) g.hum(kHumKey + uint64_t(m.id), *on, e->origin, 0, 0);
        }
    }

    std::vector<Alive> alive_;
    std::vector<Moves> moves_;
    size_t seen_ = 0;  // so many entities have been looked at
};

}  // namespace

std::unique_ptr<GamePart> makeHumPart() { return std::make_unique<HumPart>(); }

}  // namespace rage::game
