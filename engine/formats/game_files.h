// Names of the game's files, however somebody's computer wrote them, and what is not really there yet.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

// `path` below `folder` as it is on the disk: large and small letters do not matter, unless there are both. Where nothing
// is found, as it was asked for.
std::string realPath(const std::string& folder, const std::string& path);

// Where a file belongs below the game's folder, by its name alone: "RAGE copy\Base\streamed.resources" is
// "base/streamed.resources". Empty for all that is not needed: programs, videos, the half for several players.
std::string placeInGame(const std::string& path);

// Those that RAGE was sold with voices in, in small letters. English is the first.
const std::vector<std::string>& voiceLanguages();
// Of a file such as "base/german.streamed"; empty for others.
std::string voicesIn(const std::string& path);

// Files of the game that are only a promise: they are in iCloud or another storage of that kind, not on this device.
struct NotLoaded {
    size_t files = 0;
    size_t zips = 0;     // of them; whether the game is in those, nobody knows
    uint64_t bytes = 0;  // 0 if it is not known
};
NotLoaded notLoaded(const std::string& folder);
bool isPromise(const std::string& path);  // of one file. To read from it would fetch it, or wait for that

// The folder with the game's pictures, if it is not "virtualtextures" as it should be: its name. Empty if all is well.
std::string strayPictures(const std::string& root);

// Changes when a file of the game or a zip below the folder comes, goes or grows. `bytes`: of all of them.
uint64_t folderState(const std::string& folder, uint64_t* bytes = nullptr);

// For a folder that somebody is still copying to: looked at now and then, it tells when that is over.
class FolderWatch {
public:
    FolderWatch() = default;
    explicit FolderWatch(uint64_t state) : before_(state), last_(state), begun_(true) {}  // as it was when it was read
    // Something has changed since the first look, and nothing any more since the last one.
    bool settled(uint64_t state) {
        const bool first = !begun_, same = state == last_;
        begun_ = true, moving_ = !first && !same;
        if (first) before_ = state;
        last_ = state;
        if (!same || state == before_) return false;
        before_ = state;
        return true;
    }
    bool moving() const { return moving_; }  // it has changed since the last look
    void restart() { *this = FolderWatch(); }

private:
    uint64_t before_ = 0, last_ = 0;
    bool begun_ = false, moving_ = false;
};

}  // namespace rage
