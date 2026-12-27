// Puts a save on disk so that there is always a whole one: either the old one or the new one.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage::game {

// The file: "RGSV", u32 version, u64 length, u64 checksum of everything else, then the bytes.
std::vector<uint8_t> packSave(const std::vector<uint8_t>& bytes);
// False with a reason for people if anything about the file is wrong.
bool unpackSave(const std::vector<uint8_t>& file, std::vector<uint8_t>& bytes, std::string& error);

// Why a save of a later version than this one is left alone.
extern const char* const kNewerSave;

// Writes to a file next to `path`, makes sure it is on the disk, then renames it. `path` keeps its old
// contents if anything fails.
bool writeSaveFile(const std::string& path, const std::vector<uint8_t>& bytes, std::string& error);
bool readSaveFile(const std::string& path, std::vector<uint8_t>& bytes, std::string& error);

}  // namespace rage::game
