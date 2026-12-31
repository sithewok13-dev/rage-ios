// What the player can choose about the app: controls, sound, picture and difficulty. Kept as a small text of
// `name value` lines, so that an older or newer version of the app can read it: what it does not know it leaves out,
// and what is missing keeps its usual value.
#pragma once
#include <string>
#include <string_view>

#include "engine/core/math.h"

namespace rage::app {

enum class Assist : int { Off, Slight, Normal, Strong, Count };
enum class Picture : int { Automatic, Full, High, Medium, Low, Count };
enum class Detail : int { Low, Medium, High, Count };
enum class Press : int { Usual, Hold, Tap, Count };  // of a button that stays on
enum class TextSize : int { Automatic, Large, Largest, Normal, Count };  // as saved: before there was the first, 0 was what nobody had touched
enum class Units : int { Automatic, Miles, Kilometers, Count };
enum class Calm : int { Automatic, On, Off, Count };
enum class Walls : int { Automatic, On, Off, Count };

struct Settings {
    // Controls. Speeds are times the usual one.
    float touchSpeed = 1, stickSpeed = 1, aimSpeed = 1;
    bool invertLook = false;
    bool leftHanded = false;  // the stick on the right, the buttons on the left
    float buttonSize = 1;
    Press aim = Press::Usual;     // a tap on the glass, held on a controller
    Press crouch = Press::Usual;  // a tap
    bool vibration = true;
    Assist assist = Assist::Normal;
    // Sound, 0..1.
    float music = 1, effects = 1, voices = 1;
    float echo = 1;          // of rooms
    bool subtitles = true;
    int language = 0;    // of the voices and words of the game, one of voiceLanguages(); if the copy has it
    TextSize textSize = TextSize::Automatic;  // of subtitles, hints and messages while playing; automatic: as in the settings of the system
    Units units = Units::Automatic;           // of speeds and distances; automatic: as in the region of the device
    bool hints = true;  // for new players: which button does what
    bool help = true;   // for who falls again and again in the same place
    // Picture.
    float brightness = 1;      // of the game, not of the menus; 1: as its data says
    int framesPerSecond = 60;  // 30, 60 or 120
    Picture picture = Picture::Automatic;
    Detail detail = Detail::High;  // of smoke, fire, shadows and colours: RenderQuality::of
    bool showFrameRate = false;
    float senses = 1;        // 0..1: what a player sees and hears of being hurt and of blasts; 0: only a mark for where a hit came from
    bool shaking = true;     // of the picture, by blasts and blows
    Calm calm = Calm::Automatic;  // lamps, shots and blasts flash less; automatic: as the system is set
    bool places = true;      // smoke, fire, dust and the like that stand in a level
    bool gore = true;        // bodies come apart
    Walls walls = Walls::Automatic;  // whether what they hide is left out; automatic: render/wall_switch.h
    bool twoPasses = false;  // the careful way to draw what fades; the app takes it by itself where the other fails
    // Of the game's own four, from the easiest.
    int difficulty = 1;
    // Whether a new game starts with waking up and the ride to the first settlement, or there.
    bool opening = true;

    static constexpr int kDifficulties = 4;
    static constexpr float kSlowest = 0.3f, kFastest = 2.5f, kSmallest = 0.8f, kLargest = 1.4f, kDimmest = 0.7f, kBrightest = 1.5f;

    std::string text() const;
    // Never fails; anything that makes no sense is left as usual or brought into range.
    static Settings parse(std::string_view text);

    // ---- What they mean.
    float lookScale(bool stick, bool aiming) const { return (stick ? stickSpeed : touchSpeed) * (aiming ? aimSpeed : 1); }
    float textScale(float system) const;  // `system`: how much larger than usual it writes
    bool miles(bool region) const { return units == Units::Automatic ? region : units == Units::Miles; }
    bool aimHolds(bool pad) const { return aim == Press::Usual ? pad : aim == Press::Hold; }
    bool crouchHolds() const { return crouch == Press::Hold; }
    // How much the picture shakes, 0..1. `lessMotion`: what the system is set to.
    float shakes(bool lessMotion) const { return !shaking ? 0 : lessMotion ? 0.3f : 1; }
    bool isCalm(bool systemCalm) const { return calm == Calm::Automatic ? systemCalm : calm == Calm::On; }
    float pitchSign() const { return invertLook ? -1.0f : 1.0f; }
    float assistAngle() const;      // radians, for GameOptions::aimAssist
    float damageToPlayer() const;   // for GameOptions::damageToPlayer
    // Of the sides of the picture; 0: whatever the device manages.
    float pictureScale() const;
    // The rate to ask of a display that can do so many.
    int frameRate(int most) const;
};

// A text that says which thumb and which side of the glass, for whoever has them the other way round.
std::string forHand(std::string text, bool leftHanded);

bool operator==(const Settings& a, const Settings& b);
inline bool operator!=(const Settings& a, const Settings& b) { return !(a == b); }

}  // namespace rage::app
