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

TEST(zip_goes_on_where_it_broke_off) {
    Folder f;
    std::string error, big;
    for (int i = 0; i < 3500000; ++i) big += char(i * 7 + i / 256);
    const std::string zip = makeZip({{"base/a.pages", big}, {"base/b", "second"}});
    // The app is ended in the middle of the first file.
    std::ofstream(f.path / "a.zip", std::ios::binary) << zip;
    struct Ended {};
    bool ended = false;
    try {
        unpackStoredZip((f.path / "a.zip").string(), (f.path / "out").string(), error, [&](float done) { if (done > 0.5f) throw Ended(); });
    } catch (const Ended&) { ended = true; }
    CHECK(ended && !fs::exists(f.path / "out/base/a.pages"));
    const auto part = fs::file_size(f.path / "out/base/a.pages.part");
    CHECK(part > 1000000 && part < big.size());
    float first = -1, last = 0;
    CHECK(unpackStoredZip((f.path / "a.zip").string(), (f.path / "out").string(), error, [&](float done) { if (first < 0) first = done; CHECK(done >= last); last = done; }));
    CHECK(last == 1 && f.read("out/base/a.pages") == big && f.read("out/base/b") == "second" && !fs::exists(f.path / "out/base/a.pages.part"));

    // What is there of it is not right, or too long: from the beginning.
    for (const std::string& wrong : {std::string(1000, '?'), big + "more", big.substr(0, 2000000) + std::string(900000, '\0')}) {
        fs::remove(f.path / "out/base/a.pages");
        std::ofstream(f.path / "out/base/a.pages.part", std::ios::binary) << wrong;
        CHECK(f.unpack(zip, error));
        CHECK(f.read("out/base/a.pages") == big && !fs::exists(f.path / "out/base/a.pages.part"));
    }
    // One of a copy from a folder.
    fs::remove(f.path / "out/base/a.pages");
    std::ofstream(f.path / "out/base/a.pages.part", std::ios::binary) << "xx";
    std::ofstream(f.path / "out/base/a.pages.part.info", std::ios::binary) << "2 1";
    CHECK(f.unpack(zip, error) && f.read("out/base/a.pages") == big && !fs::exists(f.path / "out/base/a.pages.part.info"));
    // The right size is not enough.
    std::ofstream(f.path / "out/base/a.pages", std::ios::binary) << big.substr(0, 1000000) << std::string(2500000, '\0');
    CHECK(f.unpack(zip, error) && f.read("out/base/a.pages") == big);
}

TEST(zip_asks_for_room_first) {
    Folder f;
    std::string error;
    const std::string zip = makeZip({{"base/a", std::string(1000, 'a')}, {"base/b", std::string(3000000, 'b')}});
    std::ofstream(f.path / "a.zip", std::ios::binary) << zip;
    const auto with = [&](uint64_t room) { return error.clear(), unpackStoredZip((f.path / "a.zip").string(), (f.path / "out").string(), error, {}, room); };
    CHECK(!with(2000000) && error.find("not enough free space") != std::string::npos);
    CHECK(!fs::exists(f.path / "out/base/a"));  // not even the one that would have fitted
    CHECK(!with(64u << 20));
    CHECK(with((64u << 20) + 3001000));
    CHECK(with(0));  // all of it is there
    // Nothing in it: nobody may take that for done and remove it.
    CHECK(!f.unpack(makeZip({}), error) && !f.unpack(makeZip({{"Rage/", ""}}), error));
}
