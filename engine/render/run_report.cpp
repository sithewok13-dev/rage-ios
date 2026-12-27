#include "engine/render/run_report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rage {
namespace {

constexpr double kSlow = 50, kStep = 0.25;  // ms

const char* heatName(int heat) {
    static constexpr const char* kNames[] = {"normal", "fair", "serious", "critical"};
    return heat >= 0 && heat < 4 ? kNames[heat] : "unknown";
}
std::string minutes(double seconds) {
    const long m = std::lround(seconds / 60);
    return m < 1 ? "less than a minute" : m == 1 ? "1 minute" : std::to_string(m) + " minutes";
}
std::string percent(double share) { return std::to_string(std::lround(share * 100)) + "%"; }

}  // namespace

void RunReport::Count::add(const Count& c) {
    for (size_t i = 0; i < times.size(); ++i) times[i] += c.times[i];
    frames += c.frames, slow += c.slow, seconds += c.seconds, cpu += c.cpu, gpu += c.gpu, longest = std::max(longest, c.longest);
}

double RunReport::Count::slowest(double share) const {
    const double wanted = std::max(1.0, std::ceil(double(frames) * share));
    double n = 0;
    for (size_t i = kSteps; frames > 0; --i) {
        n += times[i];
        if (n >= wanted) return i == kSteps ? longest : double(i) * kStep;
        if (i == 0) break;
    }
    return 0;
}

void RunReport::begin(const std::string& level, const State& now) {
    if (part_.frames + whole_.frames > 0) end();
    look(now);
    level_ = level, levelFrom_ = partFrom_ = now, levelHottest_ = partHottest_ = now.heat;
}

void RunReport::frame(double ms, double cpuMs, double gpuMs) {
    if (!(ms > 0) || !std::isfinite(ms)) return;
    ++part_.times[std::min(Count::kSteps, size_t(std::min(ms / kStep, 1e6)))];
    ++part_.frames, part_.seconds += ms / 1000, part_.longest = std::max(part_.longest, ms);
    part_.slow += ms > kSlow;
    if (cpuMs > 0 && std::isfinite(cpuMs)) part_.cpu += cpuMs;
    if (gpuMs > 0 && std::isfinite(gpuMs)) part_.gpu += gpuMs;
}

bool RunReport::look(const State& now) {
    if (!begun_) {
        begun_ = true, first_ = levelFrom_ = partFrom_ = now, levelHottest_ = partHottest_ = now.heat;
        warmer_.push_back({now.heat, 0});
    }
    now_ = now;
    levelHottest_ = std::max(levelHottest_, now.heat), partHottest_ = std::max(partHottest_, now.heat);
    if (now.heat > warmer_.back().heat) warmer_.push_back({now.heat, played()});
    everLowPower_ |= now.lowPower, everCharging_ |= now.charging;
    return part_.seconds >= kEvery;
}

std::string RunReport::line(const Count& c, const State& from, int hottest) const {
    const double ms = std::max(1e-6, c.seconds * 1000);
    char text[400];
    std::snprintf(text, sizeof text, "%.1f min, %.1f of %d fps on average, the slowest 1%% from %.0f ms, %llu of %llu frames over %.0f ms, longest %.0f ms, cpu %.0f%% and gpu %.0f%% of the time", c.seconds / 60,
                  double(c.frames) / std::max(1e-9, c.seconds), now_.wanted, c.slowest(0.01), static_cast<unsigned long long>(c.slow), static_cast<unsigned long long>(c.frames), kSlow, c.longest, c.cpu / ms * 100, c.gpu / ms * 100);
    std::string out = "How it ran in " + (level_.empty() ? std::string("a level") : level_) + ": " + text + ", heat " + heatName(from.heat);
    if (hottest > from.heat && hottest != now_.heat) out += std::string(", at most ") + heatName(hottest);
    if (now_.heat != from.heat) out += std::string(", now ") + heatName(now_.heat);
    out += std::string(", low power mode ") + (now_.lowPower ? "on" : "off");
    if (now_.battery >= 0) out += ", battery " + (from.battery >= 0 ? percent(from.battery) + " to " : "") + percent(now_.battery) + (now_.charging ? ", charging" : "");
    out += ", picture " + percent(now_.picture) + (now_.chosen ? " as set" : "") + ", effects " + percent(now_.effects);
    if (!now_.detail.empty()) out += ", detail " + now_.detail;
    return out;
}

std::string RunReport::part(double least) {
    if (part_.frames == 0 || part_.seconds < least) return {};
    const std::string out = line(part_, partFrom_, partHottest_);
    whole_.add(part_);
    part_ = {}, partFrom_ = now_, partHottest_ = now_.heat;
    return out;
}

std::string RunReport::end() {
    whole_.add(part_);
    part_ = {}, partFrom_ = now_, partHottest_ = now_.heat;
    const std::string out = whole_.seconds < 5 ? "" : line(whole_, levelFrom_, levelHottest_) + "; that was all of it";
    all_.add(whole_);
    whole_ = {}, levelFrom_ = now_, levelHottest_ = now_.heat;
    return out;
}

std::string RunReport::words(const std::string& device) const {
    Count c = all_;
    c.add(whole_), c.add(part_);
    if (c.seconds < 30) return {};
    std::string out = "Played for " + minutes(c.seconds) + ". ";
    // What half of the frames keep to. Displays have steps, clocks are not exact.
    const double usual = 1000 / std::max(1.0, c.slowest(0.5) + kStep / 2), mean = double(c.frames) / c.seconds;
    const bool full = usual > now_.wanted * 0.95;
    const long mostly = full ? now_.wanted : std::lround(usual);
    out += "Mostly " + std::to_string(mostly) + " frames a second";
    if (!full) out += " instead of " + std::to_string(now_.wanted);
    if (mean < double(mostly) * 0.93) out += ", " + std::to_string(std::lround(mean)) + " on average";
    const double often = double(c.slow) / (c.seconds / 60);
    out += c.slow == 0 ? ", without a hitch. " : often < 1 ? ", with few hitches. " : ", with about " + std::to_string(std::lround(often)) + (std::lround(often) == 1 ? " hitch" : " hitches") + " a minute. ";
    if (!full && c.cpu + c.gpu > 0) out += c.gpu > c.cpu ? "The graphics chip has the most to do. " : "The processor has the most to do. ";

    static constexpr const char* kWarm[] = {"cool", "warm", "hot", "too hot"};
    std::string warm;
    for (const Warmth& w : warmer_) {
        if (w.heat <= 0 || w.heat > 3) continue;
        const bool start = w.seconds < 30;
        warm += (warm.empty() ? "The " + device : std::string(" and")) + (start ? " was " : " got ") + kWarm[w.heat] + (start ? " from the start" : " after " + minutes(w.seconds));
    }
    out += warm.empty() ? "The " + device + " stayed cool. " : warm + ". ";
    if (now_.picture < 0.995f) out += std::string("The picture is at ") + percent(now_.picture) + " of its full size" + (now_.chosen ? ", as set. " : ". ");
    if (everLowPower_) out += now_.lowPower ? "Low Power Mode is on. " : "Low Power Mode was on for a while. ";
    if (first_.battery >= 0 && now_.battery >= 0) out += "Battery: " + percent(first_.battery) + " at the start, " + percent(now_.battery) + " now" + (everCharging_ ? ", with a charger. " : ". ");
    out.pop_back();
    return out;
}

}  // namespace rage
