// Unpacks zip files whose entries are stored without compression, which is how packs of game files
// (already compressed inside) are made. Files are copied in small pieces, so size does not matter.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace rage {

constexpr uint64_t kAskDevice = ~uint64_t(0);

// Writes the files of the zip at `zipPath` below the folder `outDir`. A leading "Rage/" in entry
// names is dropped. True only when every file of it is there, complete and with the right checksum:
// then the zip can go. Files appear under their final name only once complete and checked. An
// interrupted run can be repeated and goes on where it was, in the middle of a file too.
// Nothing is written unless there is room for all that is missing; `room` is for tests.
// `progress` gets the share done, 0 to 1.
bool unpackStoredZip(const std::string& zipPath, const std::string& outDir, std::string& error,
                     const std::function<void(float)>& progress = {}, uint64_t room = kAskDevice);

}  // namespace rage
