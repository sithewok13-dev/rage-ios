// The small pictures of things that the game's own menus show, 64 x 64 texels in the page file _vmtr.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/formats/resources.h"

namespace rage::game {

struct Icon {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;  // not premultiplied
};

// Opens the page file once. For one thread at a time.
class IconReader {
public:
    IconReader();
    ~IconReader();
    bool open(const std::string& gameFolder, std::string& error);
    // By the name of its material, "textures/guis/icons/....tga".
    bool read(const std::string& material, Icon& out, std::string& error);

private:
    struct Files;
    std::unique_ptr<Files> files_;
};

}  // namespace rage::game
