#include "engine/game/app/settings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

#include "engine/formats/game_files.h"

namespace rage::app {
namespace {

// Every setting once, for reading, writing and comparing.
template <class S, class F>
void each(S& s, F&& f) {
    f("touch_speed", s.touchSpeed, Settings::kSlowest, Settings::kFastest);
    f("stick_speed", s.stickSpeed, Settings::kSlowest, Settings::kFastest);
    f("aim_speed", s.aimSpeed, Settings::kSlowest, Settings::kFastest);
    f("invert_look", s.invertLook, 0, 1);
    f("left_handed", s.leftHanded, 0, 1);
    f("button_size", s.buttonSize, Settings::kSmallest, Settings::kLargest);
    f("aim_press", s.aim, 0, float(int(Press::Count) - 1));
    f("crouch_press", s.crouch, 0, float(int(Press::Count) - 1));
    f("text_size", s.textSize, 0, float(int(TextSize::Count) - 1));
    f("units", s.units, 0, float(int(Units::Count) - 1));
    f("vibration", s.vibration, 0, 1);
    f("aim_assist", s.assist, 0, float(int(Assist::Count) - 1));
    f("music", s.music, 0, 1);
    f("effects", s.effects, 0, 1);
    f("echo", s.echo, 0, 1);
    f("voices", s.voices, 0, 1);
    f("subtitles", s.subtitles, 0, 1);
    f("language", s.language, 0, float(voiceLanguages().size() - 1));
    f("hints", s.hints, 0, 1);
    f("help_when_stuck", s.help, 0, 1);
    f("frames_per_second", s.framesPerSecond, 30, 120);
    f("brightness", s.brightness, Settings::kDimmest, Settings::kBrightest);
    f("picture", s.picture, 0, float(int(Picture::Count) - 1));
    f("picture_detail", s.detail, 0, float(int(Detail::Count) - 1));
    f("show_frame_rate", s.showFrameRate, 0, 1);
    f("senses", s.senses, 0, 1);
    f("shaking", s.shaking, 0, 1);
    f("reduce_flashing", s.calm, 0, float(int(Calm::Count) - 1));
    f("gore", s.gore, 0, 1);
    f("places", s.places, 0, 1);
    f("walls", s.walls, 0, float(int(Walls::Count) - 1));
    f("two_passes", s.twoPasses, 0, 1);
    f("difficulty", s.difficulty, 0, float(Settings::kDifficulties - 1));
    f("opening", s.opening, 0, 1);
}

}  // namespace

std::string Settings::text() const {
    std::string out;
    each(*this, [&](const char* name, const auto& value, float, float) {
        char line[64];
        // Hundredths as whole numbers: a decimal point depends on the language of the device.
        std::snprintf(line, sizeof line, "%s %ld\n", name, std::lround(double(value) * 100));
        out += line;
    });
    return out;
}

Settings Settings::parse(std::string_view text) {
    Settings s;
    // Of one that was cut off, the last line may be anything: half of "music 100" is silence. A single line was written by hand.
    if (const size_t last = text.rfind('\n'); last != text.npos) text = text.substr(0, last + 1);
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const size_t space = line.find(' ');
        if (space == line.npos) continue;
        const std::string_view name = line.substr(0, space);
        const std::string number(line.substr(space + 1));
        char* rest = nullptr;
        const long v = std::strtol(number.c_str(), &rest, 10);
        if (rest == number.c_str() || (*rest && *rest != '\r')) continue;
        each(s, [&](const char* known, auto& value, float low, float high) {
            if (name != known) return;
            value = std::remove_reference_t<decltype(value)>(clampf(float(v) / 100, low, high));
        });
    }
    s.framesPerSecond = s.framesPerSecond < 45 ? 30 : s.framesPerSecond < 90 ? 60 : 120;
    return s;
}

std::string forHand(std::string text, bool leftHanded) {
    if (!leftHanded) return text;
    static constexpr const char* kPairs[][2] = {{"left thumb", "right thumb"}, {"Left thumb", "Right thumb"}, {"lower left", "lower right"}, {"buttons on the left", "buttons on the right"}};
    std::string out;
    for (size_t i = 0; i < text.size();) {
        const size_t before = i;
        for (const auto& p : kPairs)
            for (int k = 0; k < 2 && i == before; ++k)
                if (const std::string_view from = p[k]; text.compare(i, from.size(), from) == 0) out += p[1 - k], i += from.size();
        if (i == before) out += text[i++];
    }
    return out;
}

bool operator==(const Settings& a, const Settings& b) { return a.text() == b.text(); }

float Settings::assistAngle() const {
    static constexpr float kDegrees[] = {0, 1.2f, 2.5f, 4.5f};
    return radians(kDegrees[std::clamp(int(assist), 0, 3)]);
}

// The game's data names the four and gives some habits of the enemies for each, but not how much harm they do; that
// was in its code. "Normal" is what this app always had: aiming with a thumb is harder than with a mouse.
float Settings::damageToPlayer() const {
    static constexpr float kPart[] = {0.35f, 0.6f, 1.0f, 1.6f};
    return kPart[std::clamp(difficulty, 0, 3)];
}

// Never smaller than usual: it is read while playing. And the screen has no room for more than the largest.
float Settings::textScale(float system) const {
    switch (textSize) {
    case TextSize::Large: return 1.2f;
    case TextSize::Largest: return 1.4f;
    case TextSize::Automatic: return system > 1 ? std::min(system, 1.4f) : 1;
    default: return 1;
    }
}

float Settings::pictureScale() const {
    static constexpr float kScale[] = {0, 1, 0.85f, 0.72f, 0.55f};
    return kScale[std::clamp(int(picture), 0, 4)];
}

int Settings::frameRate(int most) const {
    return most > 0 ? std::min(framesPerSecond, std::max(most, 30)) : framesPerSecond;
}

}  // namespace rage::app
