// What the buttons of a controller are called on the one that the player holds. Texts name them in brackets, after an
// Xbox controller: "Press [A] to jump."
#pragma once
#include <string>

namespace rage::app {

enum class PadKind { Xbox, PlayStation4, PlayStation5, Nintendo, Other };
// `category` as iOS says it: "DualSense", "Xbox One".
// `mark`: the symbol that iOS has for its lowest button, "xmark.circle". Some only say of themselves that they were made for
// iPhone, whatever is printed on them.
PadKind padKind(const std::string& category, const std::string& mark = "");

// [A] [B] [X] [Y] [LB] [RB] [LT] [RT] [Menu] [Options] in words; other brackets stay.
std::string padWords(const std::string& text, PadKind kind);
// For the small mark on a button, by the letter: the shapes of a PlayStation controller, otherwise the letter itself.
std::string padMark(const std::string& letter, PadKind kind);

}  // namespace rage::app
