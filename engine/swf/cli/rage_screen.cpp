// Draws the consoles' screens into pictures.
//   rage_screen ROOT swf/x.swf [--size N] [--out FOLDER] [--text FILE] COMMANDS
//     call NAME [NUMBER...]   a function of the screen: triggered, setState 0, changeState 0 1
//     wait SECONDS            goes on
//     shot                    writes FOLDER/x_NNN.png
// ROOT is the folder that holds base/. `--text` names a list "key<TAB>text" for the "#str_" lines.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

#include "engine/formats/resources.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/swf/screen_library.h"

using namespace rage;

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("rage_screen ROOT swf/x.swf [--size N] [--out FOLDER] [--text FILE] {call NAME [NUMBER...] | wait SECONDS | shot}\n"), 2;
    GameData game;
    std::string error, folder = ".";
    if (!game.open(argv[1], GameData::Mode::SinglePlayer, error)) return std::printf("%s\n", error.c_str()), 1;
    ScreenLibrary library([&](const std::string& p, std::vector<uint8_t>& out, std::string& e) { return game.readFile(p, out, e); });
    const auto data = library.load(argv[2], error);
    if (!data) return std::printf("%s\n", error.c_str()), 1;
    if (!data->problem.empty()) std::printf("%s\n", data->problem.c_str());
    const ScreenFile& f = *data->file;
    std::printf("%g x %g, %g frames a second, %u frames, %zu bitmaps, %zu shapes, %zu sprites, %zu texts\n", double(f.width), double(f.height), double(f.rate), f.main.frames(), f.bitmaps.size(), f.shapes.size(), f.sprites.size(), f.texts.size());
    std::map<std::string, std::string> texts;
    ScreenResources r;
    r.font = [&](const std::string& n) { return library.font(n); };
    r.text = [&](const std::string& t) { const auto it = texts.find(t); return it == texts.end() ? t : it->second; };
    uint32_t size = 512;
    std::unique_ptr<ScreenPlayer> player;
    ScreenPainter painter;
    ScreenDrawing drawing;
    ScreenPicture picture;
    int shots = 0;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--size") { size = uint32_t(std::clamp(std::atoi(next().c_str()), 16, 4096)); continue; }
        if (a == "--out") { folder = next(); continue; }
        if (a == "--text") {
            std::ifstream in(next());
            for (std::string line; std::getline(in, line);)
                if (const size_t tab = line.find('\t'); tab != std::string::npos) texts[line.substr(0, tab)] = line.substr(tab + 1);
            continue;
        }
        if (!player) player = std::make_unique<ScreenPlayer>(data->file, r);
        if (a == "call") {
            const std::string name = next();
            std::vector<double> numbers;
            while (i + 1 < argc && (std::isdigit(static_cast<unsigned char>(argv[i + 1][0])))) numbers.push_back(std::atof(argv[++i]));
            if (!player->call(name, numbers)) std::printf("no function %s\n", name.c_str());
        } else if (a == "wait") {
            for (float left = float(std::atof(next().c_str())); left > 0; left -= 1.0f / 60) player->step(1.0f / 60);
        } else if (a == "shot") {
            player->draw(drawing);
            const auto start = std::chrono::steady_clock::now();
            painter.paint(drawing, data->atlas, size, size, picture);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            Image image{picture.width, picture.height, picture.rgba};
            for (size_t k = 3; k < image.rgba.size(); k += 4) image.rgba[k] = 255;
            std::string name = argv[2];
            name = name.substr(name.find_last_of('/') + 1);
            char file[32];
            std::snprintf(file, sizeof file, "_%03d.png", ++shots);
            const std::string path = folder + "/" + name.substr(0, name.find('.')) + file;
            std::printf("%s: frame %u, %zu pieces, %.1f ms%s\n", path.c_str(), player->frame(), drawing.runs.size(), ms, writePng(path, image) ? "" : ", not written");
        }
        for (const std::string& s : player->takeSounds()) std::printf("  heard: %s\n", s.c_str());
        for (const std::string& s : player->takeRequests()) std::printf("  asks for %s\n", s.c_str());
        if (player->finished()) std::printf("  it is off\n");
    }
    return 0;
}
