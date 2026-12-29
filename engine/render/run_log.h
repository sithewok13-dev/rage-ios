// A small log of what the program did, kept as a text file, that also tells how the previous run ended: closed,
// crashed, stuck, or killed by the system for its memory, which gives a program no chance to say anything.
//
// What is going on (phase, level, memory) sits in a small file that is mapped into memory. The system writes that
// file even if the process is killed, so the next run can read what the last moments were like.
//
// No names, no addresses of the user's files (see withoutPlaces), nothing is sent anywhere. POSIX only. All functions may be called from
// any thread, and do nothing before open().
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {
namespace runlog {

struct Options {
    std::string logFile;    // text, appended to
    std::string stateFile;  // of the mapped state
    std::string about;      // one line: version, device model, system
    std::string hide;       // a path that is replaced by "~" wherever it shows up, such as the home folder
    size_t mostBytes = 128 * 1024;  // the oldest half goes when the text gets longer
    bool catchCrashes = true;       // install the signal and terminate handlers
    // Called while an exception that is no std::exception ends the program: tells exception() about it and returns
    // true, or false if it doesn't know it either. For those of Objective-C.
    bool (*other)() = nullptr;
};

enum class End { FirstRun, Closed, InBackground, Crash, Exception, Memory, Stuck, Unknown };
struct Previous {
    End end = End::FirstRun;
    std::string text;  // a sentence about it, with phase, level and memory
    std::vector<std::string> doings;  // of its last half minute, see did()
    bool bad() const { return end == End::Crash || end == End::Exception || end == End::Memory || end == End::Stuck || end == End::Unknown; }
};

// A line without the places in it: of a path on this device, a drive or another computer only the name of a file stays, and
// only of one that is the game's or the app's own. All other names may be somebody's: of a drive, of a zip. Where it is
// unclear what still belongs to it, too much goes, not too little.
std::string withoutPlaces(std::string line);

// The same with a "?" for each piece that is no text in UTF-8, as is left of a letter that was cut in two: the system takes all
// of a text or nothing.
std::string readable(const std::string& text);

// Once per process. False if the files cannot be written; the reason for the last end is found either way.
bool open(const Options& options, Previous& previous);

// Adds a line with the seconds since the start in front.
void line(const char* format, ...) __attribute__((format(printf, 1, 2)));
// What the player did just now, or what happened to him, in a few words. Only the last ones are kept, and not in the log. They
// outlive the program, however it ends: after a bad end the next open() writes them there. The same again only counts up.
void did(const std::string& what);
// Those of the last `seconds`, the oldest first: "4 s ago: jumps". Of what came more than once, when that was last.
std::vector<std::string> doings(double seconds = 30);
// What the program is doing. Written to the log with the memory in use.
void phase(const std::string& what);
void level(const std::string& name);
void background(bool inBackground);
void memoryWarning();
void closed();  // the program is about to end in an orderly way

// Call ten times a second or so from a thread that is never held up. `free` is what is left before the system would
// kill the program, 0 if that is not known. Returns the seconds for which the main thread has not called beat().
double sample(size_t usedBytes, size_t freeBytes);
void beat();
size_t peakBytes();  // of sample()
size_t recentPeak();  // the same since forgetPeak()
void forgetPeak();

// An error that is about to end the program, for example an Objective-C exception. Not for signal handlers.
void exception(const std::string& name, const std::string& why, const std::vector<uintptr_t>& calls = {});

// For threads other than the one that called open(): from here until the thread ends, running out of stack can be told
// from other ends. Cheap when called again.
void guardThread();

// Forgets everything, so that open() can be used again. For tests.
void reset();

}  // namespace runlog
}  // namespace rage
