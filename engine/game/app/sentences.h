// Of a text that is too long for its place, the whole sentences that fit.
#pragma once
#include <functional>
#include <string>

namespace rage::app {

// `text` as it is if `fits` says so. Else its first sentences, as many as fit, and `more` after them if there is room for
// that as well. Not even the first one fits: `text`.
std::string wholeSentences(const std::string& text, const std::string& more, const std::function<bool(const std::string&)>& fits);

}  // namespace rage::app
