// One spoken line: which recording it is, the key of its text, and what the face and body do meanwhile.
// It comes from a voicetrack (.bmvtr), which holds the line in every language.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rage::game {

struct VoiceLine {
    std::string textKey;  // "#str_vo_...", for the string table
    std::string sample;   // "sound/vo/english/....wav", the recording
    float seconds = 0;    // mostly a little longer than the recording
    float shown = 0;      // its text goes then, if above 0 and sooner than that
    std::string gesture;  // clip alias for the line as a whole; mostly empty

    struct Viseme {
        float start = 0, seconds = 0, fadeIn = 0;
        int shape = 0;     // index into the visemes of the "visemeset" decl; 0 is the closed mouth at rest
        float weight = 0;  // 0..1
    };
    struct Word {
        float start = 0, seconds = 0;
        std::string text;  // as it is spoken; not for display
    };
    struct Gesture {
        float start = 0;
        std::string clip;  // an alias of the speaker's md6 def
        int channel = 0;   // 7 is the face; others the whole body
        float fadeIn = 0, fadeOut = 0;
    };
    std::vector<Viseme> visemes;  // by start time
    std::vector<Word> words;
    std::vector<Gesture> gestures;
};

// `language` as in "english". False on damaged data or a missing language.
bool parseVoiceTrack(const std::vector<uint8_t>& file, std::string_view language, VoiceLine& out, std::string& error);

// Some 20 of the game's lines take seconds more than their recordings, one of them nine: either there is a pause at the
// end, or the recording was cut after the rest had been made of it. Then the line is over with the recording. The text
// does not outstay the voice in either case. `recording` in seconds; not above 0 if there is none.
void fitToRecording(VoiceLine& line, float recording);

// What of the line's text to show `in` seconds after it began: all of it if it is short, else a piece of a sentence or
// two that goes with what is being said. A piece fits three rows of a small phone.
std::string subtitlePart(const std::string& text, const VoiceLine& line, float in);

}  // namespace rage::game
