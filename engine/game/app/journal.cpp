#include "engine/game/app/journal.h"

#include <algorithm>
#include <cmath>

#include <algorithm>

namespace rage::app {

using State = JournalJob::State;

Journal readJournal(game::Game& game) {
    Journal j;
    j.next = game.hud().objective;
    const std::string now = game.story() ? game.story()->objective(game.world()).job : "", picked = game.story() ? game.story()->followed() : "";
    for (const game::Game::OpenJob& o : game.openJobs()) {
        const std::string lacks = game.lacking(o.job), text = o.text == o.title ? "" : o.text;
        j.jobs.push_back({o.title, text + (text.empty() || lacks.empty() ? "" : "\n") + lacks, o.done ? State::HandIn : State::Open, o.leads ? o.job : "", game::sameName(o.job, now), !picked.empty() && game::sameName(o.job, picked)});
    }
    // What has to be handed in can be finished right away.
    std::stable_sort(j.jobs.begin(), j.jobs.end(), [](const JournalJob& a, const JournalJob& b) { return a.state == State::HandIn && b.state != State::HandIn; });
    if (game::Story* story = game.story()) {
        const game::StringTable& strings = game.assets().strings;
        const size_t open = j.jobs.size();
        for (const auto& [job, state] : story->jobs().states()) {
            // Many are only switches behind the scenes: they have no summary.
            if (state != game::JobState::Completed) continue;
            std::string title = strings.get(story->jobs().jobName(job)), text = strings.get(story->jobs().jobSummary(job));
            if (title.empty() || text.empty()) continue;
            const bool twice = std::any_of(j.jobs.begin() + std::ptrdiff_t(open), j.jobs.end(), [&](const JournalJob& o) { return o.title == title; });
            if (!twice) j.jobs.push_back({std::move(title), std::move(text), State::Done});
        }
    }
    return j;
}

MapMarks readMarks(game::Game& game) {
    MapMarks m;
    m.known = true, m.player = game.playerFeet(), m.yaw = game.view().yaw;
    if (game::Game::Car* car = game.car()) {
        m.carAt = car->vehicle.position(), m.car = !car->driven;
        if (car->driven) m.player = m.carAt;
    }
    if (game::Story* story = game.story()) {
        const game::Objective o = story->objective(game.world());
        m.goal = o.hasPlace, m.goalAt = o.place;
        if (m.goal && game.guide().known()) m.way = game.guide().line();
    }
    return m;
}

std::string inWords(const MapMarks& m) {
    if (!m.known) return {};
    const auto where = [&](const char* what, Vec3 at) {
        const float x = (at.x - m.player.x) / 39.37f, y = (at.y - m.player.y) / 39.37f, far = std::sqrt(x * x + y * y);
        if (!(far >= 10)) return std::string(what) + " is right here. ";
        static constexpr const char* kWays[] = {"east", "northeast", "north", "northwest", "west", "southwest", "south", "southeast"};
        return std::string(what) + " is " + std::to_string(int(std::lround(std::min(far, 1e6f) / 10)) * 10) + " meters to the " + kWays[size_t(std::lround(std::atan2(y, x) / (kPi / 4)) + 8) % 8] + ". ";
    };
    std::string s = m.goal ? where("The next goal", m.goalAt) : std::string();
    if (m.car) s += where("Your vehicle", m.carAt);
    if (!s.empty()) s.pop_back();
    return s;
}

}  // namespace rage::app
