#include "engine/game/app/questions.h"

#include <algorithm>

#include "engine/game/play/deeds.h"

namespace rage::app {

const std::vector<Question>& questions() {
    static const std::string kForgot = "I don't remember";
    static const std::vector<std::string> kSpeed = {"Slower", "The same", "Faster", kForgot};
    static const std::vector<Question> kQuestions = {
        {"running", "Running", "You run on foot. Compared with the original, is it slower, the same, or faster?", kSpeed, "If you timed it: how many seconds for which way?", {"met/walk"}},
        {"healing", "Healing", "After a hit, your health comes back by itself. Is that slower or faster than in the original?", kSpeed,
         "On which difficulty, and how many seconds until it starts?", {"met/healed"}},
        {"hits", "Getting hit", "How many hits can you take before you go down, compared with the original?", {"Fewer", "The same", "More", kForgot}, "On which difficulty?", {"met/down"}},
        {"crowds", "Big fights", "In the original, when five or six bandits see you, how do they fire?", {"All at once", "A few at a time", kForgot}, "Do they hit you more or less often here?", {"met/crowd"}},
        {"kick", "Recoil", "When you fire a gun, how much does the view jump, compared with the original?", {"Less", "The same", "More", kForgot}, "Which gun is the most wrong?", {"met/gun"}},
        {"barrels", "Double-barreled shotgun", "In the original, what does one pull of the trigger fire?", {"One barrel", "Both barrels", kForgot}, "Anything else about this gun?", {"met/doublebarrel"}},
        {"flying", "Shotguns and grenades", "When they kill an enemy, how far do they fly, compared with the original?", {"Not as far", "The same", "Farther", kForgot}, "Do they push you in the original, too?", {"met/blast"}},
        {"wingstick", "Wingstick", "In the original, where does the wingstick come back to?", {"To where I am now", "To where I threw it from", kForgot}, "About how many out of ten break?", {"met/wingstick"}},
        {"shields", "Soldiers with a shield", "In the original, once a soldier's shield is broken, does it ever come back?", {"Yes", "No", kForgot}, "After how many seconds?", {"met/shield"}},
        {"giant", "The giant in Dead City", "Compared with the original, how long does that fight take?", {"Shorter", "The same", "Longer", kForgot}, "How many minutes, and with which weapons?", {"met/giant"}},
        {"armor", "Your car's armor", "In the original, does it come back by itself after a fight in the wasteland?", {"Yes, by itself", "No, only by repairs", kForgot}, "How long does that take?", {"RAGE_STAT_VEHICLE_KILLS"}},
        {"ramming", "Ramming", "How many rams does it take to wreck a bandit's car, compared with the original?", {"Fewer", "The same", "More", kForgot}, "And how much can your own car take?", {"RAGE_STAT_VEHICLE_KILLS"}},
        {"races", "Races", "In the original, when you are far ahead, do the others catch up?", {"Yes", "No", kForgot}, "Are the first races easier or harder here?", {"met/race", "won/*"}},
        {"mistakes", "Five Finger Fillet and Strum", "In the original, what does one mistake cost you?", {"One of a few tries", "The whole bet", kForgot}, "In which of the two, and how many rounds are there?", {"met/fillet", "met/strum", "table/fillet", "table/strum"}},
        {"picking", "Picking things up", "In the original, how do you take ammo and search dead enemies?", {"By walking over them", "With a button", kForgot}, "Which way do you like better?", {"met/loot"}},
    };
    return kQuestions;
}

std::vector<std::string> questionsFor(const game::Deeds& deeds) {
    std::vector<std::string> out;
    for (const Question& q : questions())
        if (std::any_of(q.met.begin(), q.met.end(), [&](const std::string& name) { return !name.empty() && name.back() == '*' ? deeds.any(std::string_view(name).substr(0, name.size() - 1)) : deeds.count(name) > 0; }))
            out.push_back(q.id);
    return out;
}

namespace {

// In one line, and never in the middle of a letter.
std::string line(std::string s, size_t most) {
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
    if (s.size() > most) {
        size_t end = most;
        while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xc0) == 0x80) --end;
        s.resize(end);
    }
    const size_t from = s.find_first_not_of(' ');
    return from == std::string::npos ? "" : s.substr(from, s.find_last_not_of(' ') - from + 1);
}

}  // namespace

void Answers::set(const std::string& id, Answer a) {
    a.answer = line(std::move(a.answer), 100), a.words = line(std::move(a.words), kMostWords), a.version = line(std::move(a.version), 100);
    if (a.answer.empty()) all_.erase(id);
    else if (id == line(id, 40) && !id.empty() && all_.size() < 200) all_[id] = std::move(a);
}

const Answer* Answers::find(const std::string& id) const {
    const auto it = all_.find(id);
    return it == all_.end() ? nullptr : &it->second;
}

std::string Answers::text() const {
    std::string out;
    for (const auto& [id, a] : all_) out += id + "\t" + a.answer + "\t" + a.words + "\t" + a.version + "\n";
    return out;
}

Answers Answers::parse(std::string_view text) {
    Answers out;
    while (!text.empty()) {
        std::string_view l = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(text.size(), l.size() + 1));
        std::string part[4];
        for (std::string& p : part) {
            const size_t end = std::min(l.size(), l.find('\t'));
            p = std::string(l.substr(0, end));
            l.remove_prefix(std::min(l.size(), end + 1));
        }
        out.set(part[0], {part[1], part[2], part[3]});
    }
    return out;
}

std::string Answers::told() const {
    std::string out;
    for (const Question& q : questions())
        if (const Answer* a = find(q.id)) {
            out += "- " + q.title + ": " + q.ask + "\n  " + a->answer + (a->words.empty() ? "" : ". " + a->words) + "\n";
            if (!a->version.empty()) out += "  (answered with " + a->version + ")\n";
        }
    return out;
}

}  // namespace rage::app
