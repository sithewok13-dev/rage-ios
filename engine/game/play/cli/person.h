// What the test player is like when it is to play as a person does on a phone (rage_play --person). ALL NUMBERS HERE ARE
// OUR GUESSES: nobody was measured. They are for comparing places of the game with each other, and to find those where
// somebody slower than the bot falls again and again; how fair a fight is only people can say.
#pragma once
#include <algorithm>
#include <cmath>
#include <random>

#include "engine/core/math.h"

namespace rage::game {

struct PhonePlayer {
    // The thumb on the glass.
    float turn = radians(180.0f), tilt = radians(90.0f);  // a second, at most
    float pull = 9;            // how hard it goes for where it wants to look, a second
    float lag = 0.09f;         // seconds until it does what it wants to: with `pull` it goes too far by a tenth or so
    // How far it aims beside what it means to hit.
    float firstError = radians(5.0f), bestError = radians(1.0f), walkingError = radians(2.2f);
    float steadies = 0.5f;     // seconds until most of the first error is gone, while it stands
    float wanders = 0.45f;     // seconds between two errors
    float fires = radians(3.5f);  // the trigger is pressed when the crosshair is that close
    float assist = radians(2.5f);  // as the app has it unless somebody changes that
    // What it notices.
    float reacts = 0.35f;      // seconds that somebody has to be in the picture
    float sees = radians(38.0f);  // to either side
    float feels = 0.7f;        // seconds until it knows who hits it from outside the picture
    float remembers = 3;       // seconds
    // What it does late, or at the wrong time.
    float healsAt = 25, hidesAt = 32, wellAt = 75;  // health; the bot does so at 45, 55 and 90
    float healsAfter = 0.8f;   // seconds below that
    float emptyAfter = 0.35f;  // seconds until it notices an empty gun
    float hasty = 0.6f;        // how often it reloads after somebody fell though others stand there
    float hastyBelow = 0.6f;   // and only with less than this part of the rounds in it
    float throwsEvery = 8;     // seconds; the bot 2.5
};

// The same hands, but takes cover and heals in time, and waits until it is well again (rage_play --person --wary).
inline PhonePlayer waryPlayer() {
    PhonePlayer p;
    p.healsAt = 40, p.hidesAt = 50, p.wellAt = 90, p.healsAfter = 0.5f;
    return p;
}

// Who aims badly: slower to see and to press, wide of the mark, and without the help of the app (--habit clumsy).
inline PhonePlayer clumsyPlayer() {
    PhonePlayer p;
    p.firstError = radians(9.0f), p.bestError = radians(2.5f), p.walkingError = radians(4.5f), p.steadies = 0.9f;
    p.lag = 0.14f, p.reacts = 0.7f, p.feels = 1.2f, p.fires = radians(6.0f), p.assist = 0;
    return p;
}

// Turns the view as a thumb does: not at once, no faster than it can, and a little too far.
class LookThumb {
public:
    // By how much, this step, if it should turn by `by`.
    float step(const PhonePlayer& p, float by, float most, float seconds) {
        const float wish = std::clamp(by * p.pull, -most, most);
        speed_ += (wish - speed_) * std::min(1.0f, seconds / p.lag);
        return speed_ * seconds;
    }
    void rest() { speed_ = 0; }

private:
    float speed_ = 0;
};

// How far beside its mark it aims just now.
class Unsteady {
public:
    void begin(const PhonePlayer& p) { size_ = p.firstError, left_ = 0; }
    void step(const PhonePlayer& p, bool walks, float seconds, std::mt19937& rng) {
        const float least = walks ? p.walkingError : p.bestError;
        size_ += (least - size_) * std::min(1.0f, seconds / p.steadies);
        if ((left_ -= seconds) > 0) return;
        std::normal_distribution<float> some(0, 0.7f);
        left_ = p.wanders, yaw_ = std::clamp(some(rng), -1.5f, 1.5f), pitch_ = std::clamp(some(rng), -1.5f, 1.5f);
    }
    float yaw() const { return yaw_ * size_; }
    float pitch() const { return pitch_ * size_; }
    float size() const { return size_; }

private:
    float size_ = 0, left_ = 0, yaw_ = 0, pitch_ = 0;
};

// Whether it knows of somebody.
struct Noticed {
    float watched = 0, since = 1e9f;  // seconds in the picture; seconds since that was last enough
    void step(const PhonePlayer& p, bool inPicture, float seconds) {
        watched = inPicture ? watched + seconds : 0;
        since = watched >= p.reacts ? 0 : since + seconds;
    }
    bool known(const PhonePlayer& p) const { return since <= p.remembers; }
};

}  // namespace rage::game
