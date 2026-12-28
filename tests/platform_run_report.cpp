// How the game runs, as the log and the feedback tell it.
#include "engine/render/run_report.h"
#include "tests/check.h"

using namespace rage;

namespace {

bool has(const std::string& s, const char* part) {
    if (s.find(part) != std::string::npos) return true;
    std::printf("not in it: %s\n  %s\n", part, s.c_str());
    return false;
}
void play(RunReport& r, double seconds, double ms, double cpu = 6, double gpu = 9) {
    for (double t = 0; t < seconds * 1000; t += ms) r.frame(ms, cpu, gpu);
}

}  // namespace

TEST(how_it_ran_is_told_for_each_level) {
    RunReport r;
    CHECK(r.end().empty() && r.part().empty() && r.words("iPhone").empty());
    RunReport::State s;
    s.battery = 0.8f, s.detail = "high";
    r.begin("A town", s);
    CHECK(!r.look(s));
    play(r, 594, 1000.0 / 60);
    CHECK(!r.look(s));
    for (int i = 0; i < 400; ++i) r.frame(25, 6, 9);
    for (int i = 0; i < 3; ++i) r.frame(80, 6, 9);
    s.heat = 1, s.battery = 0.75f, s.picture = 0.8f;
    CHECK(r.look(s));
    const std::string part = r.part();
    CHECK(has(part, "How it ran in A town: 10.1 min, 59.7 of 60 fps") && has(part, "slowest 1% from 25 ms") && has(part, "3 of 36043 frames over 50 ms, longest 80 ms"));
    CHECK(has(part, "cpu 36% and gpu 54% of the time") && has(part, "heat normal, now fair, low power mode off, battery 80% to 75%, picture 80%, effects 100%, detail high"));
    CHECK(!r.look(s) && r.part(60).empty());

    play(r, 60, 1000.0 / 60);
    s.heat = 2;
    r.look(s);
    s.heat = 0;
    r.look(s);
    CHECK(has(r.part(60), "heat fair, at most serious, now normal"));
    const std::string all = r.end();
    CHECK(has(all, "11.1 min") && has(all, "3 of 39644 frames") && has(all, "heat normal, at most serious, low power") && has(all, "battery 80% to 75%"));
    CHECK(r.end().empty());
    CHECK(r.words("iPhone") == "Played for 11 minutes. Mostly 60 frames a second, with few hitches. The iPhone got warm after 10 minutes and got hot after 11 minutes. The picture is at 80% of its full size. "
                               "Battery: 80% at the start, 75% now.");
}

TEST(how_it_ran_counts_only_what_makes_sense) {
    RunReport r;
    RunReport::State s;
    s.heat = 1, s.wanted = 120, s.lowPower = true;
    r.begin("", s);
    r.frame(0, 1, 1), r.frame(-3, 1, 1), r.frame(NAN, 1, 1), r.frame(INFINITY, 1, 1);
    CHECK(r.part().empty());
    r.frame(1e9, NAN, -1);  // however long
    CHECK(has(r.part(), "longest 1000000000 ms"));

    RunReport slow;
    slow.begin("Outside", s);
    play(slow, 120, 25, 8, 20);
    for (int i = 0; i < 4; ++i) slow.frame(100, 8, 20);
    s.lowPower = false;
    slow.look(s);
    CHECK(slow.words("iPad") == "Played for 2 minutes. Mostly 40 frames a second instead of 120, with about 2 hitches a minute. The graphics chip has the most to do. The iPad was warm from the start. "
                                "Low Power Mode was on for a while.");
    // What is asked for at 120 is one step of the display more or less.
    RunReport quick;
    s.heat = 0;
    quick.begin("Outside", s);
    play(quick, 90, 1000.0 / 120);
    CHECK(has(quick.words("iPhone"), "Mostly 120 frames a second, without a hitch. The iPhone stayed cool."));
}
