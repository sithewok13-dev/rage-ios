// The short films on the screens of the levels, "video/….vd5": 128 x 128 pixels, no sound.
//
// All numbers are big-endian: 00 "5DV", frames per second, number of frames, then where each frame begins and where the
// last one ends. Each frame stands alone. It is the inside of a baseline JPEG picture with colour at half the size:
// the usual codes for sizes and runs, no header, no stuffed bytes, no restart marks. What a JPEG header would say was
// measured on the films themselves:
//   * brightness: the usual table for quality 90, rounded down (even ground comes out even with it, and not otherwise)
//   * colour: 3 for all of it, which joins neighbouring blocks best; less certain than the rest
//   * colour is orange and green (Y, Co, Cg) at half its strength around 64, not blue and red
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

class ScreenVideo {
public:
    static constexpr uint32_t kSize = 128;  // pixels along a side

    bool open(std::vector<uint8_t> data, std::string& error);
    uint32_t frames() const { return uint32_t(starts_.empty() ? 0 : starts_.size() - 1); }
    uint32_t framesPerSecond() const { return rate_; }
    // Which one to show after so long; it begins again at its end. 0 without any.
    uint32_t frameAt(double seconds) const;
    // RGBA, rows from the top. False if the frame is damaged or not there; what could be read is in `out`.
    bool read(uint32_t frame, std::vector<uint8_t>& out) const;

private:
    std::vector<uint8_t> data_;
    std::vector<uint32_t> starts_;
    uint32_t rate_ = 0;
};

// Some films cut and flicker so hard that who stands close to the screen sees more large flashes in a second than people
// with photosensitive epilepsy can stand. `next` goes only so far from `shown`, the picture before it `frames` thirtieths of a second earlier,
// that no part of it changes too fast; a hard cut takes a few pictures. Of the size of ScreenVideo; others stay.
void calmFilm(const std::vector<uint8_t>& shown, std::vector<uint8_t>& next, uint32_t frames);

}  // namespace rage
