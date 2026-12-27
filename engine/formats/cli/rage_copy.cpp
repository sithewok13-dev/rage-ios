// What this engine needs from an installation of the game, and a copy of just that, to be put on a device:
//   rage_copy ROOT [OUT] [--language NAME] [--only LEVEL,FOLDER/...]
// ROOT is the folder of the game, the one that holds base/. Without OUT it only lists the files. OUT becomes the folder
// "Rage" of the app. ROOT is only read. Nothing of the result may be passed on.
#include <cstdio>
#include <cstring>

#include "engine/formats/installation.h"

using namespace rage;

int main(int argc, char** argv) {
    std::vector<std::string> folders;
    InstallationChoice choice;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--language") && i + 1 < argc) {
            choice.language = argv[++i];
        } else if (!std::strcmp(argv[i], "--only") && i + 1 < argc) {
            for (const char* p = argv[++i]; *p;) {
                const size_t n = std::strcspn(p, ",");
                if (n) choice.only.emplace_back(p, n);
                p += n + (p[n] == ',');
            }
        } else {
            folders.push_back(argv[i]);
        }
    }
    if (folders.empty() || folders.size() > 2) return std::fputs("rage_copy ROOT [OUT] [--language NAME] [--only LEVEL,FOLDER/...]\n", stderr), 2;
    Installation all;
    std::string error;
    if (!readInstallation(folders[0], choice, all, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    for (const InstallationFile& f : all.files) {
        if (f.there) std::printf("%9.1f MB  %s", double(f.size) / 1e6, f.path.c_str());
        else std::printf(f.partly ? "  incomplete  %s" : "  missing     %s", f.path.c_str());
        for (size_t i = 0; i < f.levels.size(); ++i) std::printf("%s%s", i ? ", " : "  for ", f.levels[i].substr(f.levels[i].rfind('/') + 1).c_str());
        if (f.there && f.partly) std::printf("  shorter than the archives say");
        std::printf("\n");
    }
    std::printf("%zu levels, %zu files, %.2f GB\n", all.levels.size(), all.files.size(), double(all.bytes()) / 1e9);
    if (!all.languages.empty()) {
        std::printf("voices:");
        for (const std::string& l : all.languages) std::printf(" %s", l.c_str());
        std::printf("\n");
    }
    const bool whole = all.missing().empty();
    if (folders.size() == 1) return whole ? 0 : 1;
    int shown = -1;
    if (!copyInstallation(folders[0], all, folders[1], error, [&](float part) {
            if (const int percent = int(part * 100); percent != shown) std::printf("\r%d %%", shown = percent), std::fflush(stdout);
            return true;
        }))
        return std::fprintf(stderr, "\n%s\n", error.c_str()), 1;
    std::printf("\rcopied\n");
    return whole ? 0 : 1;
}
