// The echo of rooms, and how the listener's room is found. All sounds and rooms here are made up.
#include <cstring>
#include <limits>
#include <vector>

#include "engine/audio/mixer.h"
#include "engine/audio/sound_rooms.h"
#include "tests/check.h"

using namespace rage;

namespace {

constexpr float kRate = 48000;

EchoParams hall(float decay) {
    EchoParams p;
    p.roomDb = 0, p.roomHighDb = 0;
    p.decay = decay, p.highRatio = 1;
    p.reflectionsDb = -10, p.reflectionsDelay = 0.02f;
    p.reverbDb = 0, p.reverbDelay = 0.03f;
    return p;
}

struct Ears {
    std::vector<float> l, r;
    double energy(double from, double to) const {
        double e = 0;
        for (size_t i = size_t(from * kRate); i < std::min(l.size(), size_t(to * kRate)); ++i) e += double(l[i]) * double(l[i]) + double(r[i]) * double(r[i]);
        return e;
    }
    double peak(size_t from = 0) const {
        double p = 0;
        for (size_t i = from; i < l.size(); ++i) p = std::max({p, std::fabs(double(l[i])), std::fabs(double(r[i]))});
        return p;
    }
};

// What comes out for these samples and then silence.
Ears run(Echo& e, double seconds, const std::vector<float>& in = {}) {
    Ears out;
    const size_t chunks = size_t(seconds * double(kRate) / Echo::kChunk);
    out.l.resize(chunks * Echo::kChunk), out.r.resize(chunks * Echo::kChunk);
    for (size_t c = 0; c < chunks; ++c) {
        if (e.asleep() && c * Echo::kChunk >= in.size()) continue;  // as the mixer does
        float chunk[Echo::kChunk] = {};
        for (size_t i = 0; i < Echo::kChunk; ++i)
            if (const size_t at = c * Echo::kChunk + i; at < in.size()) chunk[i] = in[at];
        e.process(chunk, &out.l[c * Echo::kChunk], &out.r[c * Echo::kChunk]);
    }
    return out;
}

// Seconds for 60 dB, from how the energy that is still to come gets less between -5 and -35 dB.
double fallTime(const Ears& x, double from) {
    std::vector<double> left(x.l.size() + 1);
    for (size_t i = x.l.size(); i-- > 0;) left[i] = left[i + 1] + double(x.l[i]) * double(x.l[i]) + double(x.r[i]) * double(x.r[i]);
    const size_t begin = size_t(from * double(kRate));
    const auto when = [&](double db) {
        for (size_t i = begin; i < x.l.size(); ++i)
            if (left[i] < left[begin] * std::pow(10, db / 10)) return double(i) / double(kRate);
        return 1e9;
    };
    return 2 * (when(-35) - when(-5));
}

std::shared_ptr<const AudioClip> silence() {
    AudioClip c;
    c.channels = 1, c.sampleRate = 48000, c.frames = c.loopEnd = 128 * 4;
    c.data.assign(70 * 4, 0);
    return std::make_shared<const AudioClip>(std::move(c));
}
// Not a pretty sound, but a loud one.
std::shared_ptr<const AudioClip> rattle() {
    AudioClip c = *silence();
    for (size_t i = 0; i < c.data.size(); ++i) c.data[i] = uint8_t(i % 70 < 7 ? (i % 70 == 2 ? 8 : 0) : i % 11 < 5 ? 0x77 : 0x99);
    return std::make_shared<const AudioClip>(std::move(c));
}

}  // namespace

TEST(echo_dies_away_in_the_time_it_should) {
    for (const float decay : {0.4f, 1.5f, 4.0f}) {
        Echo e(48000);
        e.set(hall(decay));
        const Ears x = run(e, double(decay) * 1.6 + 0.5, {1});
        CHECK_NEAR(fallTime(x, 0.1) / double(decay), 1, 0.05);
        // Nothing before the first reflection; the reflections; and as much of a tail as was asked for, over both ears.
        CHECK(x.energy(0, 0.019) == 0 && x.energy(0.019, 0.045) > 0.02);
        CHECK_NEAR(10 * std::log10(x.energy(0, 1e3)), 0.4, 1);
    }
}

TEST(echo_loses_its_treble_first) {
    // The same tone, high and low, in a room that swallows the high one.
    const auto fall = [](double hz) {
        EchoParams p = hall(3);
        p.highRatio = 0.3f, p.highHz = 5000;
        Echo e(48000);
        e.set(p);
        std::vector<float> in(24000);
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.2f * float(std::sin(2 * M_PI * hz * double(i) / double(kRate)) * (0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(in.size()))));
        return fallTime(run(e, 5, in), 0.6);
    };
    CHECK_NEAR(fall(200), 3, 0.3);
    CHECK_NEAR(fall(5000), 0.9, 0.12);
}

TEST(echo_takes_any_values) {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    const float odd[] = {nan, inf, -inf, 1e30f, -1e30f, 0, -5, 1e-30f, 100, 0.5f};
    for (const uint32_t rate : {8000u, 48000u, 192000u}) {
        Echo e(rate);
        uint32_t at = 1;
        const auto pick = [&] { return odd[(at = at * 1103515245u + 12345u) / 65536 % std::size(odd)]; };
        std::vector<float> noise(Echo::kChunk * 8);
        for (size_t i = 0; i < noise.size(); ++i) noise[i] = (i * 7919) % 13 < 6 ? 1.0f : -1.0f;
        double worst = 0;
        for (int i = 0; i < 400; ++i) {
            EchoParams p;
            for (float* f : {&p.roomHighDb, &p.decay, &p.highRatio, &p.reflectionsDb, &p.reflectionsDelay, &p.reverbDb, &p.reverbDelay, &p.diffusion, &p.density, &p.highHz}) *f = pick();
            p.roomDb = i % 3 ? 100 : pick();
            e.set(p);
            e.setLevel(i % 7 ? 1 : pick());
            worst = std::max(worst, run(e, 0.02, noise).peak());
        }
        CHECK(worst < 60);  // loud, for a noise that never stops, but it does not run away
        EchoParams quiet = hall(0.1f);
        e.set(quiet);
        run(e, 100, {});
        CHECK(e.asleep());
    }
}

TEST(echo_sleeps_and_can_be_switched_off) {
    Echo e(48000);
    CHECK(e.asleep() && !e.wanted());  // no room yet
    e.set(hall(0.5f));
    CHECK(e.wanted());
    run(e, 0.1, {1});
    CHECK(!e.asleep());
    run(e, 3);
    CHECK(e.asleep());
    // Out of the room: no more goes in, but what is in the air dies away as before.
    run(e, 0.1, {1});
    e.set({});
    CHECK(!e.wanted());
    const Ears x = run(e, 1);
    CHECK_NEAR(fallTime(x, 0.05), 0.5, 0.08);
    // The switch works at once, in both directions.
    e.set(hall(5));
    run(e, 0.5, {1});
    e.setLevel(0);
    CHECK(!e.wanted());
    CHECK(run(e, 0.5).peak(12000) < 1e-5);
    e.setLevel(std::numeric_limits<float>::quiet_NaN());
    CHECK(!e.wanted());
}

TEST(echo_changes_rooms_without_a_click) {
    // A low tone goes on and on while the room becomes another one. A click is a step from one frame to the next.
    std::vector<float> tone(96000);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * float(std::sin(2 * M_PI * 100 * double(i) / double(kRate)) * std::min(1.0, double(i) / 4800));
    const auto steepest = [](const Ears& x) {
        float most = 0;
        for (size_t i = 1; i < x.l.size(); ++i) most = std::max({most, std::fabs(x.l[i] - x.l[i - 1]), std::fabs(x.r[i] - x.r[i - 1])});
        return most;
    };
    EchoParams small = hall(0.3f);
    small.reflectionsDelay = 0.002f, small.reverbDelay = 0.2f, small.density = 0, small.diffusion = 0.1f, small.highRatio = 0.2f;
    Echo a(48000), b(48000), c(48000);
    a.set(hall(4)), b.set(small), c.set(hall(4));
    const float still = std::max(steepest(run(a, 2, tone)), steepest(run(b, 2, tone)));
    float most = 0;
    Ears x;
    for (int i = 0; i < 8; ++i) {
        const auto part = [&](size_t n) { return std::vector<float>(tone.begin() + std::ptrdiff_t(n * 9600), tone.begin() + std::ptrdiff_t(n * 9600 + 9600)); };
        x = run(c, 0.2, part(size_t(i)));
        most = std::max(most, steepest(x));
        if (i == 6) c.setLevel(0.3f);
        c.set(i % 2 ? hall(4) : small);
    }
    CHECK(most < still * 1.5f);
}

TEST(only_what_is_sent_echoes) {
    Mixer m(48000);
    m.setEcho(hall(1));
    VoiceParams p;
    p.gain[0][0] = 0.1f;
    float l[4800], r[4800];
    const auto play = [&](int chunks) {
        double peak = 0;
        for (int i = 0; i < chunks; ++i) {
            m.render(l, r, 4800);
            for (const float x : r) peak = std::max(peak, std::fabs(double(x)));
        }
        return peak;
    };
    const int dry = m.start(rattle(), p, true);
    CHECK(play(5) == 0 && !m.echoing());
    p.send = 0.1f;
    m.setParams(dry, p);
    play(2);
    CHECK(play(5) > 1e-4 && m.echoing());
    m.setEchoLevel(0);
    play(3);
    CHECK(play(3) < 1e-6);
    play(60);
    CHECK(!m.echoing());  // it costs nothing any more, though the voice goes on sending
    m.setEchoLevel(1);
    play(1);
    CHECK(m.echoing());
    m.stop(dry);
    play(1);
    CHECK(play(1) > 1e-6);  // the room is still there
    play(60);
    CHECK(!m.echoing() && play(1) == 0);
    p.send = std::numeric_limits<float>::quiet_NaN();
    m.start(silence(), p, false);
    CHECK(play(2) == 0);
}

TEST(room_values_and_their_units) {
    const auto of = [](std::vector<std::pair<const char*, double>> given) {
        return roomEcho([given](const char* name, double otherwise) {
            for (const auto& [k, v] : given)
                if (!std::strcmp(k, name)) return v;
            return otherwise;
        });
    };
    CHECK(of({}).silent());
    const EchoParams p = of({{"RoomGain", -8}, {"DecayTime", 250}, {"DecayHFTime", 1000}, {"ReflectionsDelay", 15}, {"ReverbDelay", 20}, {"HFReference", 9000}});
    CHECK(!p.silent() && p.roomDb == -8 && p.highHz == 9000);
    CHECK_NEAR(p.decay, 2.5, 1e-5);
    CHECK_NEAR(p.highRatio, 0.25, 1e-5);
    CHECK_NEAR(p.reflectionsDelay, 0.015, 1e-5);
    CHECK_NEAR(p.reverbDelay, 0.02, 1e-5);
    CHECK(of({{"DecayTime", 100}, {"DecayHFTime", 50}}).highRatio == 1 && of({{"DecayTime", -3}, {"DecayHFTime", 0}}).highRatio == 1);
}

TEST(the_room_the_listener_is_in) {
    // Two rooms with a wall at x = 0 that has a door at y = 0, under a roof; beyond x = 1000 it is open.
    int traces = 0, gone = -1;
    const auto sees = [&](Vec3 a, Vec3 b) {
        ++traces;
        if (b.z > a.z + 1000) return a.x > 1000;
        if ((a.x < 0) == (b.x < 0)) return true;
        const float y = a.y + (b.y - a.y) * (a.x / (a.x - b.x));
        return std::fabs(y) < 50;
    };
    const auto present = [&](int id) { return id != gone; };
    SoundRooms rooms;
    CHECK(!rooms.update(1, {}, sees) && rooms.id() == -1 && rooms.echo().silent());
    rooms.add(7, {-500, 300, 0}, hall(1));
    rooms.add(8, {500, 300, 0}, hall(2));
    rooms.add(9, {std::numeric_limits<float>::quiet_NaN(), 0, 0}, hall(3));
    CHECK(rooms.size() == 2);
    const auto stand = [&](Vec3 at, double seconds = 2) {
        int changes = 0;
        for (int i = 0; i < int(seconds * 60); ++i) changes += rooms.update(1 / 60.0f, at, sees, present);
        return changes;
    };
    CHECK(stand({-60, 300, 0}) == 1 && rooms.id() == 7);  // the other one is as near, but behind the wall
    CHECK_NEAR(rooms.echo().decay, 1, 1e-6);
    CHECK(stand({60, 300, 0}, 0.1) == 0 && rooms.id() == 7);  // not at the first look
    CHECK(stand({60, 300, 0}) == 1 && rooms.id() == 8);
    CHECK(stand({-60, -200, 0}) == 1 && rooms.id() == 7);
    CHECK(stand({2, 0, 0}) == 0);  // in the door, where both are in sight
    traces = 0;
    stand({-60, 300, 0}, 10);
    CHECK(traces <= 41 * SoundRooms::kTracesPerProbe);
    CHECK(stand({60, 300, 0}) == 1);
    CHECK(stand({1500, 300, 0}) == 0);  // still in sight of it
    gone = 8;
    CHECK(stand({1500, 300, 0}) == 1 && rooms.id() == -1);
    gone = -1;
    CHECK(stand({400, 300, 0}) == 1 && rooms.id() == 8);
    CHECK(stand({9000, 300, 0}) == 1 && rooms.id() == -1);  // too far
    CHECK(!rooms.update(1, {std::numeric_limits<float>::infinity(), 0, 0}, sees));
    rooms.clear();
    CHECK(rooms.size() == 0 && rooms.id() == -1);
}
