// Unpacks zip files whose entries are stored without compression, which is how packs of game files
// (already compressed inside) are made. Files are copied in small pieces, so size does not matter.
#pragma once
#include <functional>
#include <string>

namespace rage {

// Writes the files of the zip at `zipPath` below the folder `outDir`. A leading "Rage/" in entry
// names is dropped. Files appear under their final name only once complete and checked, and ones
// that are already there with the right size are skipped, so an interrupted run can be repeated.
// `progress` gets the share done, 0 to 1.
bool unpackStoredZip(const std::string& zipPath, const std::string& outDir, std::string& error,
                     const std::function<void(float)>& progress = {});

}  // namespace rage
