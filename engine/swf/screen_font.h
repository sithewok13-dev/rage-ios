// The game's letters: "fonts/NAME/48.dat" with the picture "fonts/NAME/48.tga".
//
//    0  "idf*", big-endian u16 size (48), height above and, negative, below the line, number of letters
//   12  letters: u8 width, height, i8 top (above the line), left, u8 advance, u8 0, little-endian u16 x, y in the picture
//       then their little-endian u32 character codes, in rising order
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

struct ScreenFont {
    struct Letter { uint32_t code = 0; uint16_t x = 0, y = 0; uint8_t width = 0, height = 0, advance = 0; int8_t top = 0, left = 0; };
    float size = 48, above = 0, below = 0;  // below: positive
    std::vector<Letter> letters;            // by code
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> alpha;             // the picture; the owner fills it

    const Letter* find(uint32_t code) const;
};

bool parseScreenFont(const std::vector<uint8_t>& file, ScreenFont& out, std::string* error = nullptr);

// One character of UTF-8 text from `at` on, which moves behind it. What is no UTF-8 is taken byte by byte.
uint32_t nextCharacter(const std::string& text, size_t& at);

}  // namespace rage
