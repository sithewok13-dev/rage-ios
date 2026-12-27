// Made-up animations for tests.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/anim/md6_anim.h"

namespace rig {

using namespace rage;

// A clip for two joints: the second turns by `turn` and goes evenly from `a` to `b`. Or the first one does, and so the whole. See md6_anim.cpp for the layout.
inline std::shared_ptr<const AnimClip> makeClip(const std::string& name, int frames, Vec3 a, Vec3 b, Quat turn = {}, bool whole = false) {
    std::vector<uint8_t> d(144), out;
    const auto to16 = [](std::vector<uint8_t>& v, uint32_t x) { v.push_back(uint8_t(x >> 8)), v.push_back(uint8_t(x)); };
    const auto f32 = [&](float f) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        to16(d, u >> 16), to16(d, u);
    };
    const auto vec = [&](Vec3 v) { f32(v.x), f32(v.y), f32(v.z); };
    const auto put = [&](size_t at, size_t v) { d[at] = uint8_t(v >> 8), d[at + 1] = uint8_t(v); };
    const auto align = [&] { d.resize((d.size() + 15) & ~size_t(15)); };
    put(8, size_t(frames)), put(10, 30), put(12, 2);
    const size_t masks = d.size();
    for (int m : {2, 0, 0, 0, 0, whole ? 1 : 2}) d.push_back(uint8_t(m));  // constant rotation, scale, translation; the same animated
    for (size_t i = 0; i < 3; ++i) put(18 + 2 * i, masks + i), put(34 + 2 * i, masks + 3 + i);
    put(24, masks + 3), put(40, masks + 6);
    align();
    put(26, d.size());
    turn = normalize(turn);
    const float q[4] = {turn.x, turn.y, turn.z, turn.w};
    int big = 3;
    for (int i = 0; i < 4; ++i)
        if (std::fabs(q[i]) > std::fabs(q[big])) big = i;
    for (int i = 0; i < 3; ++i) {
        const int c = int(std::lround(q[(big + 1 + i) & 3] * (q[big] < 0 ? -1.0f : 1.0f) * 16384 / 0.70710678f)) + 0x4000;
        to16(d, uint32_t(std::min(c, 0x7fff)) | uint32_t(i < 2 ? ((3 - big) >> i) & 1 : 0) << 15);
    }
    align();
    for (size_t at : {28, 30, 32}) put(at, d.size());
    std::vector<uint8_t> body(d.begin() + 48, d.begin() + 48);
    for (size_t k = 0; k < 2; ++k)
        for (size_t i = 0; i < 12; ++i)
            if (i >= 3 && i < 8) put(48 + k * 48 + i * 4, 0x3f80);
    put(14, d.size());
    for (int f = 0; f < frames; ++f) d.push_back(f == frames - 1);
    if (d.size() % 2) d.push_back(0);
    const size_t table = d.size();
    put(16, table);
    for (int i = 0; i < 3; ++i) to16(d, 0);
    align();
    for (int s = 0; s < 2; ++s) {
        const size_t base = d.size();
        const int first = s ? frames - 1 : 0, count = s ? 1 : frames - 1;
        put(table + 2 * size_t(s), base / 16);
        if (s == 0) put(4, base);
        for (int i = 0; i < 17; ++i) to16(d, 0);
        to16(d, uint32_t(first)), to16(d, uint32_t(count));
        for (char c : std::string("_FRAMESET_")) d.push_back(uint8_t(c));
        const auto offset = [&](size_t field) { put(base + field, d.size() - base); };
        for (size_t field : {0, 2, 4}) offset(field);
        vec(s ? b : a);
        align();
        for (size_t field : {6, 8, 10, 12, 14, 16, 18, 20}) offset(field);
        d.resize(d.size() + size_t(count + 7) / 8);  // no keys in between
        align();
        put(base + 32, d.size() - base);
    }
    put(table + 4, d.size() / 16);
    put(2, d.size());
    const auto to32 = [&](uint32_t v) { to16(out, v >> 16), to16(out, v & 0xffff); };
    to32(0x1636414d), to32(0), to32(0xffffffff);
    out.push_back(uint8_t(name.size())), out.resize(out.size() + 3);
    out.insert(out.end(), name.begin(), name.end());
    for (int i = 0; i < 12; ++i) to16(out, 0);
    to32(uint32_t(d.size()));
    out.insert(out.end(), d.begin(), d.end());
    to16(out, 0);
    auto clip = std::make_shared<AnimClip>();
    std::string error;
    if (!clip->parse(out, error)) std::printf("%s: %s\n", name.c_str(), error.c_str());
    return clip;
}

}  // namespace rig
