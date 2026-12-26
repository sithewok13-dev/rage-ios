#include "engine/game/world/contest.h"

namespace rage::game {
namespace {

using Type = Event::Type;

// Says that it was set off; the host does the rest.
class SayLogic : public EntityLogic {
public:
    explicit SayLogic(const char* what) : what_(what) {}
    void activate(World& w, Entity& self, EntityId by) override {
        w.emit(Type::Signal, self.id, by, what_, self.fields.text("specialCase"), float(self.fields.number("cashAmount")));
    }

private:
    const char* what_;
};

// play/contest_part.cpp reads what is in it.
class NothingLogic : public EntityLogic {};

template <class T, class... A>
World::Factory make(A... a) {
    return [=] { return std::make_unique<T>(a...); };
}

}  // namespace

void registerContestClasses(World& w) {
    w.registerClass("idTarget_JobTimerStart", make<SayLogic>("contest start"));
    w.registerClass("idTarget_JobTimerStop", make<SayLogic>("contest stop"));
    w.registerClass("idTarget_JobTimerIncrementScore", make<SayLogic>("contest score"));
    w.registerClass("idTarget_JobTimerGiveMoney", make<SayLogic>("contest money"));
    w.registerClass("idBashTVEncounter", make<NothingLogic>());
}

}  // namespace rage::game
