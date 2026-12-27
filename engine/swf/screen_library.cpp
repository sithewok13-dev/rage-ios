#include "engine/swf/screen_library.h"

#include <cctype>

#include "engine/formats/bimage.h"

namespace rage {

std::string screenFontFolder(const std::string& name) {
    std::string s;
    for (char c : name) s += c == ' ' ? '_' : char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, std::string> same = {
        {"ginza_narrow_light", "idginza_narrow_light"}, {"idginza_narrow_bold", "idginza_narrow_heavy"}, {"idginza_narrow_medium2", "idginza_narrow_medium"},
        {"tactical_regular", "idtactical_regular"},     {"bignoodletitling", "idsettler_regular"},       {"akagi_medium", "idakagi_semibold"},
        {"akagi_semibold", "idakagi_semibold"}};
    const auto it = same.find(s);
    return it == same.end() ? s : it->second;
}

std::shared_ptr<const ScreenData> ScreenLibrary::load(const std::string& name, std::string& error) {
    const std::string path = screenPath(name);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (auto s = screens_[path].lock()) return s;
    }
    std::vector<uint8_t> bytes;
    if (!read_(path + ".bswf", bytes, error)) return nullptr;
    auto file = std::make_shared<ScreenFile>();
    if (!parseScreenFile(bytes, *file, &error)) return error = path + ".bswf: " + error, nullptr;
    auto data = std::make_shared<ScreenData>();
    if (!file->bitmaps.empty()) {
        std::string why;
        BImage image;
        const std::string picture = path + ".bimage";
        if (!read_(picture, bytes, why)) {
            data->problem = why;
        } else if (!parseBImage(std::move(bytes), image, &why) || !image.find(0) || !decodeBImage(image, *image.find(0), data->atlas.rgba)) {
            data->problem = picture + ": " + (why.empty() ? "not a readable picture" : why);
        } else if (image.width != file->atlasWidth || image.height != file->atlasHeight) {
            data->problem = picture + ": not the size that its screen expects";
        } else {
            data->atlas.width = image.width, data->atlas.height = image.height;
        }
        if (!data->problem.empty()) data->atlas = {};
    }
    data->file = std::move(file);
    const std::lock_guard<std::mutex> lock(mutex_);
    screens_[path] = data;
    return data;
}

std::shared_ptr<const ScreenFont> ScreenLibrary::font(const std::string& name) {
    const std::string folder = screenFontFolder(name);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (const auto it = fonts_.find(folder); it != fonts_.end()) return it->second;
    }
    std::vector<uint8_t> bytes, rgba;
    std::string error;
    auto font = std::make_shared<ScreenFont>();
    BImage image;
    bool good = read_("fonts/" + folder + "/48.dat", bytes, error) && parseScreenFont(bytes, *font, &error);
    good = good && read_("generated/textures/fonts/" + folder + "/48.bimage", bytes, error) && parseBImage(std::move(bytes), image, &error);
    good = good && image.find(0) && decodeBImage(image, *image.find(0), rgba);
    if (good) {
        font->width = image.width, font->height = image.height;
        font->alpha.resize(rgba.size() / 4);
        for (size_t i = 0; i < font->alpha.size(); ++i) font->alpha[i] = rgba[i * 4 + 3];
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    return fonts_[folder] = good ? font : nullptr;
}

}  // namespace rage
