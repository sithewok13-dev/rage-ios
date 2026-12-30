#include "engine/game/story/voice_line.h"

#include <algorithm>

namespace rage::game {
namespace {

// Numbers are big-endian, the lengths of strings little-endian.
struct Reader {
    const uint8_t* data;
    size_t size, at = 0;
    bool ok = true;

    size_t left() const { return ok ? size - at : 0; }
    const uint8_t* take(size_t n) {
        if (left() < n) {
            ok = false;
            return nullptr;
        }
        at += n;
        return data + at - n;
    }
    uint32_t number(int bytes) {
        const uint8_t* p = take(size_t(bytes));
        uint32_t v = 0;
        for (int i = 0; p && i < bytes; ++i) v = v << 8 | p[i];
        return v;
    }
    float ms(int bytes) { return float(number(bytes)) * 0.001f; }
    std::string text() {
        const uint8_t* p = take(4);
        const size_t n = p ? p[0] | size_t(p[1]) << 8 | size_t(p[2]) << 16 | size_t(p[3]) << 24 : 0;
        p = take(n);
        return p ? std::string(reinterpret_cast<const char*>(p), n) : std::string();
    }
    // The length of a list with items of at least `each` bytes.
    size_t count(int bytes, size_t each) {
        const size_t n = number(bytes);
        if (n > left() / each) ok = false;
        return ok ? n : 0;
    }
};

bool magic(Reader& r, const char* tag) {
    const uint8_t* p = r.take(4);
    return p && p[0] == 0x1f && std::equal(p + 1, p + 4, tag);
}

}  // namespace

bool parseVoiceTrack(const std::vector<uint8_t>& file, std::string_view language, VoiceLine& out, std::string& error) {
    out = VoiceLine();
    Reader head{file.data(), file.size()};
    if (!magic(head, "VTR")) return error = "not a voicetrack", false;
    size_t from = 0, size = 0;
    bool found = false;
    for (size_t n = head.count(4, 24); n > 0 && !found; --n) {
        const uint8_t* name = head.take(16);
        size = head.number(4), from = head.number(4);
        found = name && std::string_view(reinterpret_cast<const char*>(name), size_t(std::find(name, name + 16, 0) - name)) == language;
    }
    if (!head.ok || !found) return error = "the voicetrack has no " + std::string(language), false;
    if (from > file.size() || size > file.size() - from) return error = "the voicetrack is cut off", false;

    Reader r{file.data() + from, size};
    bool good = magic(r, "RTV");
    r.take(4);  // time of its making
    r.text();   // viseme set
    out.textKey = r.text();
    r.take(8);  // checksums
    if (const std::string s = r.text(); !s.empty()) out.sample = "sound/" + s + ".wav";
    r.take(8);
    out.gesture = r.text();
    r.take(46);  // fades and other settings of that gesture, as far as they are understood
    out.seconds = r.ms(4);
    r.take(2);
    r.take(2 * r.count(2, 2));  // both lists serve other lipsync systems
    r.take(4 * r.count(2, 4));
    for (size_t n = r.count(4, 10); n > 0 && r.ok; --n) {
        VoiceLine::Viseme v;
        v.start = r.ms(4), v.seconds = r.ms(2);
        v.shape = int(r.number(1));
        v.fadeIn = r.ms(2);
        v.weight = float(r.number(1)) / 255.0f;
        out.visemes.push_back(v);
    }
    r.take(4);  // 0 in all of them
    for (size_t n = r.count(4, 10); n > 0 && r.ok; --n) {
        VoiceLine::Word w;
        w.start = r.ms(4), w.seconds = r.ms(2);
        w.text = r.text();
        out.words.push_back(std::move(w));
    }
    r.take(7 * r.count(4, 7));  // punctuation
    for (size_t n = r.count(4, 21); n > 0 && r.ok; --n) {
        VoiceLine::Gesture g;
        g.start = r.ms(4);
        r.take(2);
        g.clip = r.text();
        g.channel = int(r.number(2));
        g.fadeIn = r.ms(2), g.fadeOut = r.ms(2);
        r.take(5);  // strength, about 1 as 4096, and a flag
        out.gestures.push_back(std::move(g));
    }
    good = good && r.ok;
    if (!good) return out = VoiceLine(), error = "the voicetrack is damaged", false;
    const auto earlier = [](const auto& a, const auto& b) { return a.start < b.start; };
    std::stable_sort(out.visemes.begin(), out.visemes.end(), earlier);
    std::stable_sort(out.gestures.begin(), out.gestures.end(), earlier);
    return true;
}

void fitToRecording(VoiceLine& line, float recording) {
    constexpr float kUsual = 1;  // what most are longer by is less
    if (!(recording > 0) || line.seconds <= recording + kUsual) return;
    float words = 0;
    for (const VoiceLine::Word& w : line.words) words = std::max(words, w.start + w.seconds);
    line.shown = recording + 0.5f * kUsual;
    if (words <= recording + kUsual) return;
    line.seconds = line.shown;
    line.words.clear();  // when each is said is not known any more
    line.visemes.erase(std::remove_if(line.visemes.begin(), line.visemes.end(), [&](const VoiceLine::Viseme& v) { return v.start >= recording; }), line.visemes.end());
}

std::string subtitlePart(const std::string& text, const VoiceLine& line, float in) {
    if (line.shown > 0 && in > line.shown) return {};
    constexpr int kMost = 110;  // letters; those of Japanese count twice
    // Where one may stop reading, better and worse: after a sentence, a part of one, a word, anywhere.
    struct Stop {
        size_t at;
        int width, worth;
    };
    std::vector<Stop> stops;
    int width = 0;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const size_t n = std::min(text.size() - i, size_t(c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4));
        const std::string_view letter(text.data() + i, n);
        width += n >= 3 && letter != "\u2026" && letter != "\u2019" && letter != "\u2014" ? 2 : 1;
        i += n;
        const bool space = i >= text.size() || text[i] == ' ' || text[i] == '\n';
        int worth = space ? 1 : n >= 3 ? 0 : -1;
        if (letter == "\u3002" || letter == "\uff01" || letter == "\uff1f" || (space && (letter == "." || letter == "!" || letter == "?" || letter == "\u2026"))) worth = 3;
        else if (letter == "\u3001" || (space && (letter == "," || letter == ";" || letter == ":" || letter == "\u2014"))) worth = 2;
        if (worth >= 0) stops.push_back({i, width, worth});
    }
    if (width <= kMost) return text;

    // The time that so much of the text has been said.
    size_t letters = 0;
    for (const VoiceLine::Word& w : line.words) letters += w.text.size();
    const auto said = [&](float share) {
        size_t before = 0;
        for (const VoiceLine::Word& w : line.words) {
            if (letters && float(before) + 0.5f * float(w.text.size()) >= share * float(letters)) return w.start;
            before += w.text.size();
        }
        return share * line.seconds;
    };
    size_t from = 0;
    for (int done = 0;;) {
        const int left = width - done;
        if (left <= kMost) return text.substr(from);
        const int most = std::min(kMost, left * 2 / 3);  // no single word left for the last one
        const Stop* best = nullptr;
        for (const Stop& s : stops) {
            const int w = s.width - done;
            if (w <= 0) continue;
            if (w > most) break;
            const auto value = [&](const Stop& x) { return (x.width - done) * 2 >= most ? x.worth : x.worth > 0 ? 0 : -1; };
            if (!best || value(s) >= value(*best)) best = &s;
        }
        if (!best) return text.substr(from);  // a word longer than all that
        if (in < said(float(best->width) / float(width))) return text.substr(from, best->at - from);
        from = best->at, done = best->width;
        while (from < text.size() && (text[from] == ' ' || text[from] == '\n')) ++from, ++done;
    }
}

}  // namespace rage::game
