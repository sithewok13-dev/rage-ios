// All that stands over the picture, line by line as it comes, for reading it as somebody does who does not know the game:
// what he was told, whether that came in the middle of a fight, and for how long nothing told him where to go. It changes
// nothing. How long is too long, and what is a fight, are guesses. What it prints is partly the game's own text: not to be published.
#pragma once
#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

#include "engine/game/app/pad_names.h"
#include "engine/game/play/game.h"

namespace rage::game {

class Shown {
public:
    // `pad`: as somebody with a controller reads it, and whether any of it speaks of the glass.
    void step(Game& game, const std::string& place, bool pad = false) {
        constexpr float kStep = 1.0f / 60, kHurtLately = 3;
        if (place != place_) finish(), place_ = place, objective_ = way_ = prompt_ = "-", nearest_ = meters_ = 1e9f;
        HudState h = game.hud();
        if (pad) {
            h.hintTouch = app::padWords(h.hintPad, app::PadKind::Xbox);
            if (!h.textPad.empty()) h.text = h.textPad;
            for (const std::string* t : {&h.title, &h.text, &h.hintTouch, &h.prompt, &h.offerText, &h.objective})
                for (const char* const word : {"[", "tap ", "Tap ", "wipe", "thumb", "(bag)", "(hand)", "(crosshair)", "arrow)", "finger", "button (", "screen"})
                    if (t->find(word) != std::string::npos && glass_.insert(*t).second) std::printf("SHOWN %7.0f %6.0f         OF THE GLASS: %s\n", double(all_), double(here_), t->c_str());
        }
        all_ += kStep, here_ += kStep;
        fight_ = h.wayWaits || h.hurt > 0.3f ? kHurtLately : std::max(0.0f, fight_ - kStep);
        const bool free = game.phase() == Game::Phase::Playing && game.playerAlive() && !game.screen() && !h.film && !h.offer;
        const bool told = !h.title.empty() || !h.text.empty();
        if (!h.race.on) line("OBJECTIVE", h.objective, objective_);  // there it is a clock
        line("ARROW", h.way ? h.wayName.empty() ? "to the objective" : h.wayName : "none", way_);
        line("OVER", told ? h.title + " | " + h.text : "", over_);
        // As in GameHudView: one or the other.
        const bool hint = !h.hintTouch.empty() && free && !told;
        line("HINT", hint ? h.hintTitle + " | " + h.hintTouch : "", hint_);
        if (hint) hintFor_ += kStep;
        line("BUTTON", free ? h.prompt : "", prompt_);
        line("OFFER", h.offer ? h.offerTitle + " | " + h.offerText : "", offer_);
        // Without an arrow while nobody talks, or with one that he gets no nearer to.
        const bool idle = free && fight_ <= 0 && h.subtitle.empty() && !h.race.on;
        if (!idle || h.way) end("NO ARROW", lost_);
        else lost_ += kStep;
        const float far = game.guide().length(), meters = h.wayMeters;  // by the way, and as the crow flies: either will do
        if (!free || h.race.on || !h.way || h.objective != nearFor_ || far > last_ + 400 || far < nearest_ - 120 || meters < meters_ - 3 || far < 200) {
            end("NO NEARER", stays_);
            nearest_ = h.way ? far : 1e9f, meters_ = h.way ? meters : 1e9f;
            nearFor_ = h.objective;
        } else {
            if (idle) stays_ += kStep;
            at_ = game.playerFeet();
        }
        last_ = far;  // farther all at once: the arrow leads to something else
    }
    void finish() {
        end("NO ARROW", lost_), end("NO NEARER", stays_);
        if (!place_.empty()) std::printf("SHOWN %7.0f %6.0f         LEFT %s\n", double(all_), double(here_), place_.c_str());
        here_ = 0, place_.clear();
    }

private:
    void line(const char* what, const std::string& now, std::string& was) {
        if (now == was) return;
        if (&was == &hint_) {
            if (!was.empty()) std::printf("SHOWN %7.0f %6.0f         hint gone after %.1f s: %s\n", double(all_), double(here_), double(hintFor_), was.c_str());
            hintFor_ = 0;
        }
        was = now;
        if (now.empty()) return;
        std::printf("SHOWN %7.0f %6.0f %-7s %s: %s\n", double(all_), double(here_), fight_ > 0 ? "FIGHT" : "", what, now.c_str());
    }
    void end(const char* what, float& seconds) {
        if (seconds > 40) std::printf("SHOWN %7.0f %6.0f         %s for %.0f s, objective \"%s\", at (%.0f %.0f %.0f)\n", double(all_), double(here_), what, double(seconds), objective_.c_str(), double(at_.x), double(at_.y), double(at_.z));
        seconds = 0;
    }

    std::string place_, objective_, way_, prompt_, over_, hint_, offer_, nearFor_;
    std::set<std::string> glass_;
    float all_ = 0, here_ = 0, fight_ = 0, hintFor_ = 0, lost_ = 0, stays_ = 0, nearest_ = 1e9f, meters_ = 1e9f, last_ = 0;
    Vec3 at_;
};

}  // namespace rage::game
