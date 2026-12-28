#include "engine/game/app/units.h"

#include <cmath>
#include <cstdio>

namespace rage::app {
namespace {

constexpr float kFeet = 3.28084f, kMile = 1609.344f;

float sane(float v) { return v > 0 ? std::fmin(v, 1e6f) : 0; }

std::string number(const char* format, float v, const char* unit) {
    char s[32];
    std::snprintf(s, sizeof s, format, double(v));
    return std::string(s) + " " + unit;
}

float tens(float v) { return std::round(v / 10) * 10; }

}  // namespace

std::string speedText(float kmh, bool miles) {
    const float v = sane(kmh);
    return miles ? number("%.0f", v * 1000 / kMile, "mph") : number("%.0f", v, "km/h");
}

// Feet up to a thousand, as on the signs along a road; by tens, or they would never stand still.
std::string distanceText(float meters, bool miles) {
    const float m = sane(meters), feet = tens(m * kFeet);
    if (!miles) return m < 1000 ? number("%.0f", std::floor(m), "m") : number("%.1f", m / 1000, "km");
    return feet < 1000 ? number("%.0f", feet, "ft") : number("%.1f", m / kMile, "mi");
}

std::string distanceInWords(float meters, bool miles) {
    const float m = sane(meters), feet = tens(m * kFeet);
    if (!miles) return m < 995 ? number("%.0f", tens(m), "meters") : number("%.1f", m / 1000, "kilometers");
    return feet < 1000 ? number("%.0f", feet, "feet") : number("%.1f", m / kMile, "miles");
}

}  // namespace rage::app
