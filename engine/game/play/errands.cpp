// What a fighter sets off as part of the script that he comes into the level with: kicks a gate in, breaks the boards
// off a window, wakes the others. He himself just fights (Bandit), so all that is kept here is when he would be there;
// and what he was to set off happens at the latest when he dies, for the way on may hang on it.
#include <algorithm>
#include <map>
#include <set>

#include "engine/game/play/part.h"
#include "engine/game/story/action_script.h"

namespace rage::game {
namespace {

using Kind = SceneStep::Kind;

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kPace = 260;       // units per second
constexpr float kThere = 100;      // units
constexpr float kLongest = 12;     // seconds for one step, whatever it is
constexpr float kOneMove = 1.2f;   // seconds for an animation

class ErrandPart : public GamePart {
public:
    const char* name() const override { return "errands"; }

    void begin(Game& g) override {
        for (const Entity& e : g.world().entities()) add(g, e);
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::Spawned || e.type == Event::Type::Shown)
            if (const Entity* self = g.world().get(e.entity)) add(g, *self);
        if (e.type == Event::Type::Died)
            for (Errand& r : errands_)
                if (r.entity == e.entity) hasten(g, r);
    }

    void step(Game& g, const GameInput&) override {
        World& w = g.world();
        for (size_t i = 0; i < errands_.size(); ++i) {
            const Entity* e = w.get(errands_[i].entity);
            if (!e || !e->actor) {
                hasten(g, errands_[i]);
                continue;
            }
            if (e->actor->dead) hasten(g, errands_[i]);
            if (!e->present()) continue;
            Errand& r = errands_[i];
            while (r.at < r.steps.size() && over(w, *e, r)) {
                const SceneStep s = r.steps[r.at++];
                r.left = -1;
                if (s.kind == Kind::Trigger) set(g, s.text, r.entity);
            }
        }
        for (const Errand& r : errands_)
            if (r.at >= r.steps.size()) done_.insert(r.name);
        errands_.erase(std::remove_if(errands_.begin(), errands_.end(), [](const Errand& r) { return r.at >= r.steps.size(); }), errands_.end());
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        std::map<std::string, uint32_t> at = resumed_;
        if (!io.reading()) {
            for (const std::string& n : done_) at[n] = UINT32_MAX;
            for (const Errand& r : errands_) at[r.name] = uint32_t(r.at);
        }
        io.map(at, [&](uint32_t& n) { io.io(n); });
        if (io.reading() && !io.failed()) resumed_ = std::move(at);
    }

private:
    struct Errand {
        EntityId entity = kNoEntity;
        std::string name;
        std::vector<SceneStep> steps;
        size_t at = 0;
        float left = -1;  // of the step; less than 0: not begun
    };

    void add(Game& g, const Entity& e) {
        // Settlers do what they do elsewhere.
        const auto& list = g.bandits();
        if (!e.actor || std::none_of(list.begin(), list.end(), [&](const auto& b) { return b->entity() == e.id; })) return;
        const Field *ai = e.fields.child("aiEditable"), *settings = ai ? ai->child("spawnSettings") : nullptr;
        if (!settings || std::any_of(errands_.begin(), errands_.end(), [&](const Errand& r) { return r.entity == e.id; })) return;
        Errand r;
        r.entity = e.id, r.name = lowerName(e.name), r.steps = readScene(*settings);
        // Nothing after the last thing that he sets off matters.
        while (!r.steps.empty() && r.steps.back().kind != Kind::Trigger) r.steps.pop_back();
        if (r.steps.empty() || done_.count(r.name)) return;
        if (const auto was = resumed_.find(r.name); was != resumed_.end()) {
            if (was->second >= r.steps.size()) return done_.insert(r.name), void();
            r.at = was->second;
        } else if (e.actor->dead) {
            return;
        }
        errands_.push_back(std::move(r));
    }

    static bool over(World& w, const Entity& e, Errand& r) {
        const SceneStep& s = r.steps[r.at];
        const Entity* to = s.kind == Kind::MoveTo ? w.find(s.entity) : nullptr;
        const float far = to ? length(to->origin - e.origin) : 0;
        if (r.left < 0) {
            r.left = s.kind == Kind::Wait ? s.seconds : s.kind == Kind::Play ? kOneMove : s.kind == Kind::MoveTo ? far / kPace : 0;
            r.left = clampf(r.left, 0, kLongest);
        }
        if (s.kind == Kind::MoveTo && far < kThere) return true;
        return (r.left -= kStep) <= 0;
    }

    static void set(Game& g, const std::string& what, EntityId by) {
        g.log("errand: " + what);
        g.world().activateByName(what, by);
    }

    // Everything that is still to come, each once.
    static void hasten(Game& g, Errand& r) {
        std::set<std::string> what;
        for (; r.at < r.steps.size(); ++r.at)
            if (r.steps[r.at].kind == Kind::Trigger && what.insert(lowerName(r.steps[r.at].text)).second) set(g, r.steps[r.at].text, r.entity);
    }

    std::vector<Errand> errands_;
    std::set<std::string> done_;
    std::map<std::string, uint32_t> resumed_;  // by name: the step; more than there are: all done
};

}  // namespace

std::unique_ptr<GamePart> makeErrandPart() { return std::make_unique<ErrandPart>(); }

}  // namespace rage::game
