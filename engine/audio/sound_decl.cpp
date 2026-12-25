#include "engine/audio/sound_decl.h"

#include <algorithm>
#include <cmath>

namespace rage {
namespace {

struct FlagName {
    std::string_view name;
    uint32_t flag;
};
constexpr FlagName kFlags[] = {
    {"SSF_LOOPING", SoundParms::Looping},
    {"SSF_GLOBAL", SoundParms::Global},
    {"SSF_OMNIDIRECTIONAL", SoundParms::Omnidirectional},
    {"SSF_NO_OCCLUSION", SoundParms::NoOcclusion},
    {"SSF_NO_RANDOM_OFFSET", SoundParms::NoRandomOffset},
    {"SSF_SEQUENTIAL", SoundParms::Sequential},
    {"SSF_DISTANCE_LOW_PASS", SoundParms::DistanceLowPass},
    {"SSF_PRIVATE_SOUND", SoundParms::Private},
    {"SSF_NO_EFFECTS", SoundParms::NoEffects},
    {"SSF_AUTO_RESTART", SoundParms::AutoRestart},
    {"SSF_PLAY_ONCE", SoundParms::PlayOnce},
    {"SSF_ENVIRONMENTAL", SoundParms::Environmental},
};

// Calls fn for every space-separated word.
template <class Fn>
void forWords(std::string_view s, Fn fn) {
    while (!s.empty()) {
        const size_t end = std::min(s.find(' '), s.size());
        if (end) fn(s.substr(0, end));
        s.remove_prefix(std::min(end + 1, s.size()));
    }
}

SoundGroup groupFromNames(std::string_view names) {
    SoundGroup group = SoundGroup::Effects;
    forWords(names, [&](std::string_view w) {
        const auto starts = [&](std::string_view p) { return w.substr(0, p.size()) == p; };
        if (starts("SSG_VO")) group = SoundGroup::Voice;
        if (starts("SSG_MUSIC")) group = SoundGroup::Music;
        if (starts("SSG_SFX_UI")) group = SoundGroup::Interface;
        if (starts("SSG_SFX_AMBIENT")) group = SoundGroup::Ambient;
    });
    return group;
}

SoundRange readRange(const DeclNode& node, float limit) {
    const auto get = [&](std::string_view key) {
        return float(std::clamp(node.number(key), double(-limit), double(limit)));
    };
    return {get("min"), get("max"), std::fabs(get("granularity"))};
}

// Lists are written as num = 2; item[0] = "a"; item[1] = "b";
bool isItem(std::string_view key) { return key.substr(0, 5) == "item[" || key == "item"; }

std::string soundName(std::string_view s) { return s == "_emptyname" ? std::string() : std::string(s); }

}  // namespace

float SoundRange::pick(SoundRandom& random) const {
    const float lo = std::min(min, max), span = std::max(min, max) - lo;
    if (!(span > 0)) return lo;
    if (granularity > 0 && span / granularity < 10000.0f)
        return lo + granularity * float(random.below(uint32_t(span / granularity + 0.001f) + 1));
    return lo + span * random.unit();
}

bool SoundFalloff::parse(const DeclNode& body) {
    for (const DeclNode& node : body.children) {
        std::vector<std::pair<float, float>> points;
        for (const DeclNode& c : node.children) {
            std::vector<double> numbers;
            for (const DeclToken& t : c.tokens) {
                double v;
                if (t.kind == DeclToken::Kind::Word && parseDeclNumber(t.text, v)) numbers.push_back(v);
            }
            for (size_t i = 0; i + 1 < numbers.size(); i += 2)
                points.emplace_back(float(numbers[i]), float(numbers[i + 1]));
        }
        if (points.size() >= 2) {
            setPoints(std::move(points));
            return points_.size() >= 2;
        }
    }
    return false;
}

void SoundFalloff::setPoints(std::vector<std::pair<float, float>> points) {
    std::stable_sort(points.begin(), points.end(), [](auto& a, auto& b) { return a.first < b.first; });
    points_.clear();
    for (const auto& p : points)
        if (points_.empty() || p.first > points_.back().first) points_.push_back(p);
    slopes_.assign(points_.size(), 0.0f);
    if (points_.size() < 2) return;
    // Slopes that keep the curve from overshooting: harmonic means, 0 at a turning point.
    const auto secant = [&](size_t i) {
        return (points_[i + 1].second - points_[i].second) / (points_[i + 1].first - points_[i].first);
    };
    const size_t n = points_.size();
    slopes_[0] = secant(0);
    slopes_[n - 1] = secant(n - 2);
    for (size_t i = 1; i + 1 < n; ++i) {
        const float a = secant(i - 1), b = secant(i);
        slopes_[i] = a * b > 0 ? 2 * a * b / (a + b) : 0.0f;
    }
}

float SoundFalloff::at(float x) const {
    if (!(x > 0)) return 1;
    if (x >= 1) return 0;
    if (points_.size() < 2) return (1 - x) * (1 - x);
    if (x <= points_.front().first) return std::clamp(points_.front().second, 0.0f, 1.0f);
    size_t i = 1;
    while (i + 1 < points_.size() && points_[i].first < x) ++i;
    const auto& a = points_[i - 1];
    const auto& b = points_[i];
    const float h = b.first - a.first, t = std::min((x - a.first) / h, 1.0f), u = 1 - t;
    const float y = a.second * u * u * (1 + 2 * t) + b.second * t * t * (3 - 2 * t) +
                    h * t * u * (slopes_[i - 1] * u - slopes_[i] * t);
    return std::clamp(y, 0.0f, 1.0f);
}

void SoundParms::apply(const DeclNode& p) {
    const auto positive = [&](std::string_view key, float& value) {
        value = float(std::clamp(p.number(key, value), 0.0, 1e6));
    };
    positive("minDistance", minDistance);
    positive("maxDistance", maxDistance);
    positive("lowPassMinDistance", lowPassMinDistance);
    positive("lowPassStrength", lowPassStrength);
    if (const DeclNode* n = p.child("volume")) volume = readRange(*n, 90);
    if (const DeclNode* n = p.child("pitch")) pitch = readRange(*n, 36);
    if (const DeclNode* n = p.child("soundShaderFlags")) {
        flags = 0;
        forWords(n->value(), [&](std::string_view w) {
            for (const FlagName& f : kFlags)
                if (f.name == w) flags |= f.flag;
        });
    }
    if (const DeclNode* n = p.child("groups")) group = groupFromNames(n->value());
    if (const DeclNode* n = p.child("soundChannel")) channel = std::string(n->value());
    if (const DeclNode* n = p.child("falloff")) {
        falloffName = soundName(n->value());
        falloff = nullptr;
    }
}

bool SoundDecl::parse(const DeclNode& body) {
    const DeclNode* edit = body.child("edit");
    if (!edit) return false;
    if (const DeclNode* p = edit->child("parms")) parms.apply(*p);
    if (const DeclNode* files = edit->child("soundFiles"))
        for (const DeclNode& n : files->children)
            if (isItem(n.key()) && !n.value().empty()) samples.emplace_back(n.value());
    before = soundName(edit->string("preSound"));
    after = soundName(edit->string("postSound"));
    return true;
}

size_t SoundPicker::pick(size_t count, bool sequential, SoundRandom& random) {
    if (count < 2) return last_ = 0;
    if (sequential)
        last_ = last_ >= count - 1 ? 0 : last_ + 1;
    else if (last_ >= count)
        last_ = random.below(uint32_t(count));
    else
        last_ = (last_ + 1 + random.below(uint32_t(count - 1))) % count;
    return last_;
}

float decibelsToGain(float db) { return db <= kSilenceDb ? 0.0f : std::pow(10.0f, db / 20.0f); }
float semitonesToRatio(float semitones) { return std::exp2(semitones / 12.0f); }

}  // namespace rage
