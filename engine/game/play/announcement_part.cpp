// "idAnnouncementManager": what the loudspeakers of the towns say. Each has a list of lines and the speakers they come out
// of, all at once. Which of them is there is up to the layers, and so to the jobs done.
//
// From the data: the lists, the speakers, the line that comes before all others (firstAnnouncementVO), and the times:
// startDelay, iterationDelay, their ...Variance and chancePerIteration. Guesses: a variance is what is added at most; the
// pause is counted from the end of a line; and what it is where none is given.
//
// Ours: nothing is announced while somebody near the player talks or he stands before somebody who has something to say, and
// what is being announced goes quieter when somebody begins to talk.
//
// All of it is only heard, so chance comes from Game::looks.
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kPause = 60, kPauseMore = 30;  // seconds
constexpr float kUnknown = 20;                 // how long something lasts of which only the sound's name is known
constexpr float kTalkRange = 700;              // nobody is shouted down who talks this close to the player
constexpr float kBehindTalk = -14;             // dB, of an announcement while somebody talks

class AnnouncementPart : public GamePart {
public:
    const char* name() const override { return "announcements"; }

    void begin(Game& game) override {
        all_.clear(), sounding_.clear();
        busy_ = 0, quiet_ = false;
        for (const Entity& e : game.world().entities()) {
            if (e.className != "idAnnouncementManager") continue;
            const Field& f = e.fields;
            const auto seconds = [&](const char* key, float otherwise) { return clampf(float(f.number(key, double(otherwise))), 0, 3600); };
            Manager m;
            m.id = e.id;
            m.spoken = f.boolean("doVoiceOver", true);
            m.lines = f.names(m.spoken ? "announcementsVO" : "announcements");
            m.first = f.text("firstAnnouncementVO");
            m.speaker = f.text("talkerName");
            m.start = seconds("startDelay", 0), m.startMore = seconds("startDelayVariance", 0);
            const bool given = f.child("iterationDelay") != nullptr;
            m.pause = seconds("iterationDelay", kPause), m.pauseMore = seconds("iterationVariance", given ? 0 : kPauseMore);
            m.chance = clampf(float(f.number("chancePerIteration", 1)), 0, 1);
            if (!m.lines.empty() || !m.first.empty()) all_.push_back(std::move(m));
        }
    }

    void step(Game& game, const GameInput&) override {
        const float t = 1.0f / kTicksPerSecond;
        busy_ = std::max(0.0f, busy_ - t);
        if (busy_ <= 0 && !sounding_.empty()) {
            if (std::exchange(quiet_, false)) turn(game, 0, 0);  // the next that comes out of them is as loud as ever
            sounding_.clear();
        }
        if (const bool now = !sounding_.empty() && talking(game); now != quiet_) quiet_ = now, turn(game, now ? kBehindTalk : 0, now ? 0.3f : 1.0f);
        for (Manager& m : all_) {
            const Entity* e = game.world().get(m.id);
            if (!e || !e->present()) {
                m.on = false;
                continue;
            }
            if (!m.on) m.on = true, m.wait = m.start + game.looks(0, 1) * m.startMore;
            if ((m.wait -= t) > 0) continue;
            if (busy_ > 0 || talking(game) || (game.people() && game.people()->usable() != kNoEntity)) {
                m.wait = 1.5f + game.looks(0, 1.5f);  // when they are through
                continue;
            }
            const bool first = !m.first.empty() && heard_.count(lowerName(e->name)) == 0;
            float length = 0;
            if (first || (!m.lines.empty() && game.looks(0, 1) < m.chance)) {
                if (first) heard_.insert(lowerName(e->name));
                length = say(game, m, *e, first ? m.first : m.lines[choose(game, m)]);
                if (length >= 0) busy_ = length > 0 ? length : kUnknown;
            }
            m.wait = std::max(1.0f, std::max(0.0f, length) + m.pause + game.looks(0, 1) * m.pauseMore);
        }
    }

    void state(StateIo& io) override { io.io(heard_); }

private:
    struct Manager {
        EntityId id = kNoEntity;
        bool spoken = true;  // voiceovers with lines and texts; else plain sounds
        std::vector<std::string> lines;
        std::string first, speaker;
        float start = 0, startMore = 0, pause = 0, pauseMore = 0, chance = 1;
        bool on = false;
        float wait = 0;
        size_t last = SIZE_MAX;
    };

    static bool talking(Game& game) {
        if (game.phase() == Game::Phase::Cinematic) return true;
        People* const people = game.people();
        if (!people) return false;
        if (people->offer()) return true;
        const std::vector<Person>& all = people->all();
        return std::any_of(all.begin(), all.end(), [&](const Person& p) {
            return people->present(p) && p.talking() && lengthSq(p.feet() - game.playerFeet()) < kTalkRange * kTalkRange;
        });
    }

    // Not the same one twice in a row.
    static size_t choose(Game& game, Manager& m) {
        const size_t n = m.lines.size(), others = m.last < n && n > 1 ? n - 1 : n;
        size_t k = std::min(size_t(game.looks(0, float(others))), others - 1);
        if (others < n && k >= m.last) ++k;
        return m.last = k;
    }

    // How long that takes; 0 when nobody knows, and less when there is no speaker.
    float say(Game& game, const Manager& m, const Entity& self, const std::string& what) {
        std::vector<const Entity*> speakers;
        const Entity* nearest = nullptr;
        const Vec3 ear = game.playerFeet();
        for (const std::string& t : self.targets)
            if (const Entity* s = game.world().find(t); s && s->present()) {
                speakers.push_back(s);
                if (!nearest || lengthSq(s->origin - ear) < lengthSq(nearest->origin - ear)) nearest = s;
            }
        if (!nearest) return -1;
        std::string sound = what;
        float length = 0;
        if (VoiceLine line; m.spoken && game.people()) {
            const bool near = lengthSq(nearest->origin - ear) < square(float(nearest->fields.number("parms.maxDistance", 1024)));
            if (game.people()->caption(self.id, what, m.speaker, uint32_t(game.looks(0, 65536)), near ? &nearest->origin : nullptr, line)) {
                if (!line.sample.empty()) sound = line.sample;
                length = clampf(line.seconds, 0, 600);
            }
        }
        sounding_.clear();
        for (const Entity* s : speakers) {
            sounding_.push_back({m.id, s->name});
            SoundCue c;
            c.kind = SoundCue::Kind::Announce;
            c.sound = sound, c.channel = s->name, c.position = s->origin, c.positioned = true;
            game.sound(std::move(c));
        }
        game.log("announcement " + what + " from " + std::to_string(speakers.size()) + " speakers");
        return length;
    }
    // How loud what is being announced is from now on.
    void turn(Game& game, float db, float seconds) {
        for (const auto& [owner, name] : sounding_) {
            SoundCue c;
            c.kind = SoundCue::Kind::Fade, c.owner = owner, c.sound = name, c.volumeDb = db, c.seconds = seconds;
            game.sound(std::move(c));
        }
    }
    static float square(float v) { return v * v; }

    std::vector<Manager> all_;
    std::set<std::string> heard_;  // managers whose first line has been said
    float busy_ = 0;               // seconds until the last announcement is over
    std::vector<std::pair<EntityId, std::string>> sounding_;  // whose it is, and the speakers it comes out of
    bool quiet_ = false;           // it was turned down
};

}  // namespace

std::unique_ptr<GamePart> makeAnnouncementPart() { return std::make_unique<AnnouncementPart>(); }

}  // namespace rage::game
