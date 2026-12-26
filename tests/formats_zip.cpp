// Unpacking of stored zips, sound and damaged ones.
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/formats/zip_unpack.h"
#include "tests/check.h"

using namespace rage;
namespace fs = std::filesystem;

namespace {

std::string num(uint32_t v, int bytes) {
    std::string s;
    for (int i = 0; i < bytes; ++i) s += char(v >> (8 * i));
    return s;
}

uint32_t crcOf(const std::string& d) {
    uint32_t c = 0xffffffffu;
    for (char ch : d) {
        c ^= uint8_t(ch);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
    }
    return ~c;
}

struct Item {
    std::string name, data;
};

std::string makeZip(const std::vector<Item>& items, int method = 0) {
    std::string body, dir;
    for (const Item& i : items) {
        const uint32_t size = uint32_t(i.data.size());
        const std::string common = num(0, 2) + num(uint32_t(method), 2) + num(0, 4) + num(crcOf(i.data), 4) +
                                   num(size, 4) + num(size, 4) + num(uint32_t(i.name.size()), 2);
        dir += "PK\1\2" + num(20, 2) + num(20, 2) + common + num(0, 2) + num(0, 2) + num(0, 2) + num(0, 2) + num(0, 4) +
               num(uint32_t(body.size()), 4) + i.name;
        body += "PK\3\4" + num(20, 2) + common + num(3, 2) + i.name + "xyz" + i.data;  // an extra field of 3
    }
    const uint32_t at = uint32_t(body.size()), n = uint32_t(items.size());
    return body + dir + "PK\5\6" + num(0, 4) + num(n, 2) + num(n, 2) + num(uint32_t(dir.size()), 4) + num(at, 4) + num(0, 2);
}

struct Folder {
    fs::path path = fs::temp_directory_path() / ("rage_zip_test_" + std::to_string(getpid()));
    Folder() { fs::remove_all(path), fs::create_directories(path); }
    ~Folder() { fs::remove_all(path); }
    bool unpack(const std::string& zip, std::string& error) const {
        std::ofstream(path / "a.zip", std::ios::binary) << zip;
        return unpackStoredZip((path / "a.zip").string(), (path / "out").string(), error);
    }
    std::string read(const char* name) const {
        std::ifstream f(path / name, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), {}};
    }
};

}  // namespace

TEST(zip_unpacks_into_folder) {
    Folder f;
    std::string error, big(3000000, 'q');
    big[2999999] = 'z';
    CHECK(f.unpack(makeZip({{"Rage/", ""}, {"Rage/base/a.bin", big}, {"virtualtextures/b", "hello"}, {"rage/empty", ""}}), error));
    CHECK(f.read("out/base/a.bin") == big);
    CHECK(f.read("out/virtualtextures/b") == "hello");
    CHECK(fs::exists(f.path / "out/empty"));
    // Again, with one file missing and one of the wrong size.
    fs::remove(f.path / "out/base/a.bin");
    std::ofstream(f.path / "out/virtualtextures/b") << "old one";
    CHECK(f.unpack(makeZip({{"base/a.bin", big}, {"virtualtextures/b", "hello"}}), error));
    CHECK(f.read("out/base/a.bin") == big && f.read("out/virtualtextures/b") == "hello");
}

TEST(zip_refuses_bad_input) {
    Folder f;
    std::string error;
    const std::string good = makeZip({{"base/a", "some data"}});
    for (size_t n = 0; n < good.size(); ++n) CHECK(!f.unpack(good.substr(0, n), error));
    CHECK(!fs::exists(f.path / "out/base/a"));
    std::string bad = good;
    bad[bad.find("some")] = 'S';
    error.clear();
    CHECK(!f.unpack(bad, error) && !error.empty());
    CHECK(!fs::exists(f.path / "out/base/a") && !fs::exists(f.path / "out/base/a.part"));
    CHECK(!f.unpack(makeZip({{"base/a", "x"}}, 8), error));
    for (const char* name : {"../a", "/tmp/rage_zip_abs", "b/../../a", "b\\a"}) CHECK(!f.unpack(makeZip({{name, "x"}}), error));
    CHECK(!fs::exists(f.path / "a"));
    for (size_t i = 0; i < good.size(); ++i)
        for (int v : {0, 1, 127, 255}) {
            bad = good, bad[i] = char(v);
            f.unpack(bad, error);  // must not crash; the sanitizer builds check that
        }
}
