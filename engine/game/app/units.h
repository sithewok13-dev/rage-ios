// Speeds and distances as the player knows them: miles and feet, or kilometers and meters.
#pragma once
#include <string>

namespace rage::app {

std::string speedText(float kmh, bool miles);        // "40 mph", "64 km/h"
std::string distanceText(float meters, bool miles);  // short, for the picture: "340 m", "1.2 km", "450 ft", "0.7 mi"
std::string distanceInWords(float meters, bool miles);  // to be read out, rounded: "420 meters", "0.3 miles"

}  // namespace rage::app
