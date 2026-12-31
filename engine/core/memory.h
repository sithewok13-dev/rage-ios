// What to do where a large thing is loaded and the memory may not be there.
#pragma once

#include <new>
#include <string>
#include <system_error>
#include <utility>

namespace rage {

constexpr const char* kNoMemory = "Not enough memory. Close other apps and try again.";

// Runs `load`, which says whether it went well. Running out of memory in it is a failure like any other, with its reason
// in `error`, instead of the end of the program. What it was filling is to be thrown away.
template <class Load>
bool withMemory(Load&& load, std::string& error) {
    try {
        if (std::forward<Load>(load)()) return true;
        // Somebody further down may have caught it, and handed on what it calls itself.
        if (error.find(std::bad_alloc().what()) != std::string::npos) error = kNoMemory;
    } catch (const std::bad_alloc&) {
        error = kNoMemory;
    } catch (const std::system_error&) {  // no more threads
        error = kNoMemory;
    }
    return false;
}

}  // namespace rage
