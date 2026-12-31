#include "engine/game/play/contest.h"
#include "engine/game/vehicle/roads.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace rage::game {
namespace {

using Tone = Widget::Tone;
constexpr const char* kSelectSound = "gui/menu/shared/menu_item_select";

std::string clock(float seconds) {
    const int s = std::max(0, int(std::floor(seconds)));
    char text[32];
    std::snprintf(text, sizeof text, "%d:%02d", s / 60, s % 60);
    return text;
}

void timeFacts(const Contest::Round& r, std::vector<ContestCard::Fact>& out) {
    if (r.par <= 0) return;
    out.push_back({"Time", clock(r.seconds) + ", par " + clock(r.par), r.seconds < r.par ? Tone::Good : Tone::Plain});
    out.push_back({"For the time", r.forTime() > 0 ? dollars(r.forTime()) : "too slow", r.forTime() > 0 ? Tone::Good : Tone::Dim});
}

}  // namespace

void Contest::start(const std::string& name, float par, int perScore, int rounds, const std::string& onwards) {
    if (planned_ <= 0) planned_ = rounds;  // a room of two shows starts the rounds of both, and says two numbers
    if (!running() || rounds_.back().name != name) {
        stop();
        rounds_.emplace_back();
        rounds_.back().name = name;
    }
    Round& r = rounds_.back();
    r.par = std::max(0.0f, par), r.perScore = std::max(0, perScore), r.seconds = 0;
    if (!onwards.empty()) r.onwards = onwards;
}

void Contest::stop() {
    if (Round* r = now()) r->over = true;
}

int Contest::pay() {
    Round* r = now();
    if (!r) return 0;
    r->paid = true;
    return r->total() - std::exchange(r->handed, r->total());
}

int Contest::total() const {
    int sum = 0;
    for (const Round& r : rounds_) sum += r.total();
    return sum;
}

std::string Contest::line(const ContestText& text) const {
    if (!running()) return {};
    const Round& r = rounds_.back();
    std::string out = text(r.name);
    if (planned_ > 0) out = "Round " + std::to_string(rounds_.size()) + " of " + std::to_string(std::max(planned_, int(rounds_.size()))) + (out.empty() ? "" : ", " + out);
    if (r.par > 0) out += "   " + clock(r.seconds) + " / " + clock(r.par);
    if (r.score > 0) out += "   " + std::to_string(r.score) + (r.score == 1 ? " kill" : " kills");
    if (const int won = r.forScore() + r.prizes; won > 0) out += "   " + dollars(won);
    return out;
}

void Contest::io(StateIo& io, bool aims) {
    io.io(planned_);
    const size_t n = io.count(rounds_.size(), 34);
    if (io.reading()) rounds_.assign(n, {});
    for (Round& r : rounds_) {
        io.io(r.name), io.io(r.onwards), io.io(r.seconds), io.io(r.par), io.io(r.score), io.io(r.perScore), io.io(r.prizes), io.io(r.over), io.io(r.paid), io.io(r.handed);
        if (aims) io.io(r.shots), io.io(r.hits);
        // Of no use for what is counted with it.
        if (io.reading())
            for (int* v : {&r.score, &r.perScore, &r.prizes, &r.handed, &r.shots, &r.hits}) *v = std::clamp(*v, 0, 100000);
    }
    if (io.reading()) planned_ = std::clamp(planned_, 0, 99);
}

const Vec3* ContestWay::next(Vec3 feet, int roundsOver) {
    constexpr float kThere = 90, kLevel = 150, kHalf = 16, kStrides = 300;
    // It is asked only now and then, and some triggers are as thin as a curtain.
    const Vec3 from = length(feet - before_) < kStrides ? before_ : feet, waist{0, 0, 40};
    before_ = feet;
    const auto through = [&](Aabb box) {
        box.min = box.min - Vec3{kHalf, kHalf, 30}, box.max = box.max + Vec3{kHalf, kHalf, 30};
        return RoadNetwork::crosses(box, from + waist, feet + waist);
    };
    for (size_t i = next_; i < places_.size() && places_[i].rounds <= roundsOver; ++i) {
        const Vec3 d = places_[i].at - feet;
        if (places_[i].box.valid() ? through(places_[i].box) : std::hypot(d.x, d.y) < kThere && std::fabs(d.z) < kLevel) next_ = i + 1;
    }
    return !done() && places_[next_].rounds <= roundsOver ? &places_[next_].at : nullptr;
}

ContestCard roundCard(const Contest& c, const ContestText& text) {
    ContestCard out;
    out.button = "Continue";
    if (!c.begun()) return out;
    const Contest::Round& r = c.rounds().back();
    out.title = "Round over";
    out.subtitle = text(r.name);
    out.facts.push_back({"Kills", std::to_string(r.score) + (r.forScore() > 0 ? ", " + dollars(r.forScore()) : ""), Tone::Plain});
    timeFacts(r, out.facts);
    if (r.shots > 0) out.facts.push_back({"Accuracy", std::to_string(r.accuracy()) + " %" + (r.forAccuracy() > 0 ? ", " + dollars(r.forAccuracy()) : ""), r.accuracy() >= 100 ? Tone::Good : Tone::Plain});
    if (r.prizes > 0) out.facts.push_back({"Prizes", dollars(r.prizes), Tone::Good});
    out.facts.push_back({"This round", dollars(r.total()), Tone::Accent});
    if (c.rounds().size() > 1) out.facts.push_back({"So far", dollars(c.total()), Tone::Plain});
    return out;
}

ContestCard resultCard(const Contest& c, const ContestText& text) {
    ContestCard out;
    out.button = "Leave";
    out.title = "You survived";
    int kills = 0;
    for (const Contest::Round& r : c.rounds()) {
        kills += r.score;
        const std::string name = text(r.name);
        out.facts.push_back({name.empty() ? "Round " + std::to_string(&r - c.rounds().data() + 1) : name, dollars(r.total()), Tone::Plain});
    }
    out.facts.push_back({"Kills", std::to_string(kills), Tone::Plain});
    out.facts.push_back({"Won", dollars(c.total()), Tone::Good});
    return out;
}

Page ContestScreen::page(const ScreenSize& size) {
    Page p;
    const float edge = 16, top = std::max(size.top, 10.0f), bottom = size.height - std::max(size.bottom, 12.0f);
    const float width = std::min(480.0f, size.width - std::max(size.left, edge) - std::max(size.right, edge)), x = (size.width - width) / 2;
    const float head = card_.subtitle.empty() ? 54 : 76, foot = 14 + 48 + 14, words = card_.text.empty() ? 0 : 108;
    const float line = std::min(26.0f, std::max(14.0f, (bottom - top - head - foot - words) / float(std::max<size_t>(1, card_.facts.size()))));
    const float height = head + words + line * float(card_.facts.size()) + foot, y = std::max(top, (size.height - height) / 2);
    Widget card;
    card.kind = Widget::Kind::Card, card.id = "card", card.at = {x, y, width, height};
    p.widgets.push_back(card);
    const float left = x + 18, w = width - 36;
    p.widgets.push_back(textAt("title", {left, y + 12, w, 32}, card_.title, 26, 2, Tone::Good));
    if (!card_.subtitle.empty()) p.widgets.push_back(textAt("subtitle", {left, y + 44, w, 22}, card_.subtitle, 15, 0, Tone::Dim));
    if (!card_.text.empty()) p.widgets.push_back(textAt("text", {left, y + head, w, words - 8}, card_.text, 15, 0, Tone::Plain, -1, 5));
    for (size_t i = 0; i < card_.facts.size(); ++i) {
        const ContestCard::Fact& f = card_.facts[i];
        const float at = y + head + words + line * float(i);
        const std::string id = "fact " + std::to_string(i);
        p.widgets.push_back(textAt(id, {left, at, w * 0.5f, line}, f.name, 15));
        p.widgets.push_back(textAt(id + " value", {left + w * 0.5f, at, w * 0.5f, line}, f.value, 15, 1, f.tone, 1));
    }
    p.widgets.push_back(buttonAt("go", {left, y + height - 62, w, 48}, card_.button, "A"));
    return finish(std::move(p), "go");
}

void ContestScreen::pressed(const std::string& id) {
    if (id != "go") return;
    sound(kSelectSound);
    closed_ = true;
}

}  // namespace rage::game
