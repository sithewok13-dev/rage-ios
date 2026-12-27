// The screens' files, read when they are asked for and kept as long as somebody uses them.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/swf/screen_painter.h"

namespace rage {

struct ScreenData {
    std::shared_ptr<const ScreenFile> file;
    ScreenAtlas atlas;   // empty if its file is missing: then only what needs no bitmaps is shown
    std::string problem; // what is wrong with one of its files, or empty
};

// May be used from several threads at once if `read` may.
class ScreenLibrary {
public:
    // Reads a file of the game, or says why it can't.
    using Read = std::function<bool(const std::string& path, std::vector<uint8_t>& out, std::string& error)>;
    explicit ScreenLibrary(Read read) : read_(std::move(read)) {}

    // "swf/x.swf". Null if there is no such screen, or one that this reader does not understand.
    std::shared_ptr<const ScreenData> load(const std::string& name, std::string& error);
    // By the name a screen gives it, such as "idginza narrow medium2". Null if there is none.
    std::shared_ptr<const ScreenFont> font(const std::string& name);

private:
    Read read_;
    std::mutex mutex_;
    std::map<std::string, std::weak_ptr<const ScreenData>> screens_;
    std::map<std::string, std::shared_ptr<const ScreenFont>> fonts_;
};

// The folder of a font under fonts/. The game's index has its names, among them other ones for the same font.
std::string screenFontFolder(const std::string& name);

}  // namespace rage
