// The game's files as people bring them: zips made by Windows and by a Mac, large letters, folders in folders, files that
// are only a promise. All of it made up.
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include "engine/formats/game_files.h"
#include "engine/formats/inflate.h"
#include "engine/formats/installation.h"
#include "engine/formats/wrong_folder.h"
#include "engine/formats/zip_unpack.h"
#include "tests/check.h"

using namespace rage;
namespace fs = std::filesystem;

namespace {

std::string num(uint64_t v, int bytes) {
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

// Deflate with the fixed codes: what repeats the last 258 bytes or more is referred to, all else is written out.
std::string deflated(const std::string& d) {
    std::string out;
    uint32_t bits = 0;
    int n = 0;
    const auto put = [&](uint32_t v, int count) {
        for (int i = 0; i < count; ++i) {
            bits |= ((v >> i) & 1u) << n;
            if (++n == 8) out += char(bits), bits = 0, n = 0;
        }
    };
    const auto code = [&](uint32_t v, int count) {
        for (int i = count; i-- > 0;) put(v >> i, 1);
    };
    put(1, 1), put(1, 2);
    for (size_t at = 0; at < d.size();) {
        if (at >= 1000 && at + 258 <= d.size() && d.compare(at, 258, d, at - 1000, 258) == 0) {
            code(0xc0 + 285 - 280, 8), code(19, 5), put(1000 - 769, 8);  // 258 bytes, 1000 back
            at += 258;
            continue;
        }
        const uint32_t c = uint8_t(d[at++]);
        c < 144 ? code(0x30 + c, 8) : code(0x190 + c - 144, 9);
    }
    code(0, 7), put(0, 7);
    return out;
}

struct Item {
    std::string name, data;
};

enum class By { Us, Windows, Large, Mac };

// `Large`: with 64 bits, as for more than 4 GB. `Mac`: sizes only behind the data, and a second list of notes.
std::string makeZip(const std::vector<Item>& items, By by, int flags = 0, int method = -1) {
    std::string body, dir;
    const bool packs = by != By::Us, large = by == By::Large, mac = by == By::Mac;
    for (const Item& i : items) {
        const std::string data = packs ? deflated(i.data) : i.data;
        const std::string head = num(uint64_t(flags | (mac ? 8 : 0)), 2) + num(uint64_t(method >= 0 ? method : packs ? 8 : 0), 2) + num(0, 4);
        const std::string crc = num(crcOf(i.data), 4), sizes = num(data.size(), 4) + num(i.data.size(), 4);
        const std::string extra = large ? num(1, 2) + num(24, 2) + num(i.data.size(), 8) + num(data.size(), 8) + num(body.size(), 8) : "";
        dir += "PK\1\2" + num(20, 2) + num(20, 2) + head + crc + (large ? std::string(8, '\xff') : sizes) + num(i.name.size(), 2) + num(extra.size(), 2) + num(0, 2) + num(0, 2) + num(0, 2) +
               num(0, 4) + (large ? std::string(4, '\xff') : num(body.size(), 4)) + i.name + extra;
        body += "PK\3\4" + num(20, 2) + head + (mac ? std::string(12, '\0') : crc + sizes) + num(i.name.size(), 2) + num(0, 2) + i.name + data;
        if (mac) body += "PK\7\10" + crc + sizes;
    }
    const uint64_t at = body.size(), count = items.size();
    std::string end;
    if (large) {
        end = "PK\6\6" + num(44, 8) + num(45, 2) + num(45, 2) + num(0, 8) + num(count, 8) + num(count, 8) + num(dir.size(), 8) + num(at, 8);
        end += "PK\6\7" + num(0, 4) + num(at + dir.size(), 8) + num(1, 4);
        return body + dir + end + "PK\5\6" + num(0, 4) + std::string(12, '\xff') + num(0, 2);
    }
    return body + dir + "PK\5\6" + num(0, 4) + num(count, 2) + num(count, 2) + num(dir.size(), 4) + num(at, 4) + num(0, 2);
}

struct Folder {
    fs::path path = fs::temp_directory_path() / ("rage_first_hour_" + std::to_string(getpid()));
    Folder() { fs::remove_all(path), fs::create_directories(path); }
    ~Folder() { fs::remove_all(path); }
    std::string put(const std::string& name, const std::string& data) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << data;
        return (path / name).string();
    }
    std::string read(const std::string& name) const {
        std::ifstream f(path / name, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), {}};
    }
    size_t count(const std::string& name) const {
        size_t n = 0;
        for (const auto& e : fs::recursive_directory_iterator(path / name)) n += e.is_regular_file();
        return n;
    }
};

std::string longText() {
    std::string s;
    for (int i = 0; i < 1000; ++i) s += char(i * 7 + i / 256);
    while (s.size() < 3000000) s += s;
    return s + "the end";
}

}  // namespace

TEST(names_lead_to_where_a_file_belongs) {
    CHECK(placeInGame("base/streamed.resources") == "base/streamed.resources" && placeInGame("Old stuff\\RAGE\\Base\\GameResources.resources") == "base/gameresources.resources");
    CHECK(placeInGame("x/base/gameresources_sp_01.patch") == "base/gameresources_sp_01.patch" && placeInGame("well.pages") == "virtualtextures/well.pages");
    CHECK(placeInGame("RAGE/DLC/dlc2/virtualtextures/a.pages") == "dlc/dlc2/virtualtextures/a.pages" && placeInGame("base/video/rage_intro.mp4") == "base/video/rage_intro.mp4");
    CHECK(placeInGame("RAGE/base/German.streamed") == "base/german.streamed" && voicesIn("base\\German.streamed") == "german" && voicesIn("streamed.resources").empty() && voicesIn("moon.streamed").empty());
    for (const char* no : {"", "/", "RAGE/mp/base/streamed.resources", "__MACOSX/RAGE/base/streamed.resources", "RAGE/base/._streamed.resources", "Rage.exe", "base/other.streamed", "well.pageLines", ".pages", "a/../base/streamed.resources", "base/"})
        CHECK(placeInGame(no).empty());
}

TEST(a_zip_of_the_game_is_unpacked_whoever_made_it) {
    const std::string text = longText();
    const std::vector<Item> items{{"Games/", ""}, {"Games/RAGE/Rage.exe", "a program"}, {"Games/RAGE/base/gameresources.resources", text}, {"Games/RAGE/base/english.streamed", "voices"},
                                  {"Games/RAGE/base/german.streamed", "other voices"}, {"Games/RAGE/virtualtextures/Well.pages", "pictures"}, {"Games/RAGE/mp/base/gameresources.resources", "the other half"},
                                  {"__MACOSX/Games/RAGE/base/._gameresources.resources", "notes"}, {"Games/RAGE/copy/base/english.streamed", "an older one"}};
    for (const By by : {By::Us, By::Windows, By::Large, By::Mac}) {
        const Folder f;
        const std::string zip = f.put("in/My holiday.zip", makeZip(items, by)), out = (f.path / "out").string();
        GameZip z = lookIntoZip(zip, out);
        CHECK(z.game && z.archive && z.languages == std::vector<std::string>({"english", "german"}) && z.files == 4 && z.others == 3 && z.error.empty() && z.bytes == text.size() + 26 && z.left == z.bytes);
        CHECK(findGameZips(f.path.string()) == std::vector<std::string>{zip});
        std::string error;
        float last = 0;
        CHECK(unpackGameZip(zip, out, error, [&](float done) { CHECK(done >= last); return last = done, true; }) && last == 1);
        CHECK(f.read("out/base/gameresources.resources") == text && f.read("out/base/english.streamed") == "voices" && f.read("out/virtualtextures/well.pages") == "pictures" && f.read("out/base/german.streamed") == "other voices" && f.count("out") == 4);
        CHECK(lookIntoZip(zip, out).left == 0);
        // It can only be deleted while all of it is there, to the last byte.
        CHECK(isUnpacked(zip, out) && !isUnpacked(zip, out, [](float) { return false; }) && !isUnpacked(zip, (f.path / "none").string()) && !isUnpacked((f.path / "none.zip").string(), out));
        std::string other = text;
        other.back() ^= 1;
        f.put("out/base/gameresources.resources", other);
        CHECK(lookIntoZip(zip, out).left == 0 && !isUnpacked(zip, out));
        CHECK(unpackGameZip(zip, out, error) && isUnpacked(zip, out));
        fs::remove(f.path / "out/virtualtextures/well.pages");
        CHECK(!isUnpacked(zip, out));
    }
    // With the other kind of slash.
    const Folder f;
    std::string error;
    CHECK(unpackGameZip(f.put("a.zip", makeZip({{"RAGE\\base\\streamed.resources", "sounds"}}, By::Windows)), (f.path / "out").string(), error) && f.read("out/base/streamed.resources") == "sounds");
}

TEST(a_packed_zip_goes_on_after_a_stop) {
    const std::string text = longText();
    for (const By by : {By::Us, By::Windows}) {
        const Folder f;
        const std::string zip = f.put("a.zip", makeZip({{"base/english.streamed", "voices"}, {"base/streamed.resources", text}}, by)), out = (f.path / "out").string();
        std::string error;
        CHECK(!unpackGameZip(zip, out, error, [](float done) { return done < 0.5f; }) && error.find("as asked") != std::string::npos);
        CHECK(f.read("out/base/english.streamed") == "voices" && !fs::exists(f.path / "out/base/streamed.resources"));
        const uint64_t left = lookIntoZip(zip, out).left;
        CHECK(by == By::Us ? left < text.size() : left == text.size());
        CHECK(unpackGameZip(zip, out, error) && f.read("out/base/streamed.resources") == text && f.count("out") == 2);
    }
}

TEST(a_zip_that_is_no_use_says_why) {
    const Folder f;
    const std::string out = (f.path / "out").string(), good = makeZip({{"RAGE/base/streamed.resources", longText().substr(0, 5000)}}, By::Mac);
    const auto why = [&](const std::string& zip) { return lookIntoZip(f.put("in/a.zip", zip), out).error; };
    CHECK(why(makeZip({{"holiday.jpg", "x"}}, By::Windows)).empty());
    CHECK(!lookIntoZip((f.path / "in/a.zip").string(), out).game);
    CHECK(why(makeZip({{"base/streamed.resources", "x"}}, By::Windows, 1)).find("password") != std::string::npos);
    CHECK(why(makeZip({{"base/streamed.resources", "x"}}, By::Windows, 0, 9)).find("on the computer") != std::string::npos);
    CHECK(why(makeZip({{"base/streamed.resources", "x"}, {"default.xex", "x"}}, By::Windows)).find("Xbox") != std::string::npos);
    const WrongFolder what = whatIsInstead((f.path / "in").string());
    CHECK(what.kind == WrongFolder::Kind::Zip && !what.why.empty());
    CHECK(why("PK\3\4 and no end").find("not complete") != std::string::npos);
    CHECK(!lookIntoZip((f.path / "none.zip").string(), out).error.empty());
    // One that would fill the device: it says to hold far more than it can, or more than there is.
    std::string bomb = makeZip({{"base/streamed.resources", std::string(100, 'x')}}, By::Large);
    const size_t size = bomb.rfind("PK\1\2") + 46 + 23 + 4;
    CHECK(bomb.substr(size, 8) == num(100, 8));
    for (const uint64_t says : {uint64_t(1) << 32, uint64_t(1) << 45, ~uint64_t(0), uint64_t(200)}) {
        std::string error;
        CHECK(!unpackGameZip(f.put("in/a.zip", bomb.replace(size, 8, num(says, 8))), out, error) && !error.empty());
        CHECK(!fs::exists(f.path / "out/base/streamed.resources") && !fs::exists(f.path / "out/base/streamed.resources.part"));
    }
    // And one that wants to write elsewhere.
    for (const char* name : {"../base/streamed.resources", "/tmp/../base/streamed.resources", "RAGE/dlc/../virtualtextures/a.pages", "..\\..\\a.pages"}) CHECK(!lookIntoZip(f.put("in/a.zip", makeZip({{name, "x"}}, By::Windows)), out).game);
    // Damage anywhere is noticed, and never lets anything crash.
    std::string error;
    size_t taken = 0;
    for (size_t i = 0; i < good.size(); i += 3) {
        std::string bad = good;
        bad[i] = char(bad[i] ^ 0x55);
        fs::remove_all(out);
        if (unpackGameZip(f.put("in/a.zip", bad), out, error) && fs::exists(f.path / "out/base/streamed.resources")) ++taken, CHECK(f.read("out/base/streamed.resources") == longText().substr(0, 5000));
    }
    CHECK(taken > 0);  // dates and the like do not matter
}

TEST(a_damaged_file_in_a_zip_keeps_nothing_else_back) {
    for (const By by : {By::Us, By::Windows}) {
        const Folder f;
        const std::string text = longText().substr(0, 5000), good = makeZip({{"base/english.streamed", text}, {"base/streamed.resources", text}, {"virtualtextures/a.pages", "pictures"}}, by), out = (f.path / "out").string();
        std::string bad = good, error;
        const size_t at = bad.find("base/streamed.resources") + 23 + 900;
        bad[at] = char(bad[at] ^ 0x55);
        CHECK(!unpackGameZip(f.put("a.zip", bad), out, error) && error.find("damaged") != std::string::npos);
        CHECK(f.read("out/base/english.streamed") == text && f.read("out/virtualtextures/a.pages") == "pictures" && f.count("out") == 2 && lookIntoZip((f.path / "a.zip").string(), out).left == 5000 && !isUnpacked((f.path / "a.zip").string(), out));
        CHECK(unpackGameZip(f.put("a.zip", good), out, error) && f.read("out/base/streamed.resources") == text);
        // One of several parts.
        bad = good, bad[bad.rfind("PK\5\6") + 4] = 2;
        CHECK(lookIntoZip(f.put("a.zip", bad), out).error.find("several parts") != std::string::npos);
    }
}

// Whoever made the zip had only the beginning of them.
TEST(pictures_that_are_whole_here_stay) {
    const Folder f;
    const auto pages = [](size_t size) {
        std::string s = "\x04\x99\x33\x77";
        s.append(20, 'p').append(num(64, 8)).append(size - 32, 'x');
        return s;
    };
    std::string error;
    std::vector<Item> half(1);
    half[0].name = "virtualtextures/a.pages", half[0].data = pages(40);
    f.put("out/virtualtextures/a.pages", pages(64));
    CHECK(unpackGameZip(f.put("a.zip", makeZip(half, By::Windows)), (f.path / "out").string(), error) && f.read("out/virtualtextures/a.pages") == pages(64) && f.count("out") == 1);
}

TEST(a_stream_is_unpacked_in_pieces) {
    const std::string text = longText(), packed = deflated(text);
    const auto run = [&](const std::string& in, uint64_t size, size_t most, std::string& out) {
        size_t at = 0;
        const std::function<size_t(uint8_t*, size_t)> read = [&](uint8_t* to, size_t n) {
            const size_t got = std::min(std::min(n, most), in.size() - at);
            std::copy_n(in.data() + at, got, to);
            at += got;
            return got;
        };
        const std::function<bool(const uint8_t*, size_t)> write = [&](const uint8_t* p, size_t n) {
            out.append(p, p + n);
            return true;
        };
        return inflateStream(read, size, write);
    };
    for (const size_t most : {size_t(1), size_t(7), size_t(1) << 20}) {
        std::string out;
        CHECK(run(packed, text.size(), most, out) == InflateResult::Ok && out == text);
    }
    std::string out;
    CHECK(run(packed, text.size() + 1, 1 << 20, out) == InflateResult::TooLittleOutput && run(packed, text.size() - 1, 1 << 20, out) == InflateResult::TooMuchOutput);
    CHECK(run(packed.substr(0, packed.size() / 2), text.size(), 1 << 20, out) == InflateResult::TruncatedInput);
}

TEST(what_is_there_is_summed_up_without_names_of_anybody) {
    Installation all;
    const auto add = [&](const char* path, bool there, bool partly, std::vector<std::string> levels) {
        InstallationFile x;
        x.path = path, x.there = there, x.partly = partly, x.size = 7, x.levels = std::move(levels);
        all.files.push_back(x);
    };
    add("base/gameresources.resources", true, false, {}), add("base/gameresources_sp_01.patch", true, false, {}), add("virtualtextures/well.pages", false, false, {"game/wasteland1/well"});
    CHECK(!hasPictures(all) && !hasStory(all));
    add("dlc/more/virtualtextures/hills.pages", true, false, {"game/wasteland1/town"});
    CHECK(!hasPictures(all));
    all.files.pop_back();
    all.levels = {"game/wasteland1/well"}, all.languages = {"german"};
    add("virtualtextures/town.pages", true, true, {"game/wasteland1/town"});
    CHECK(hasPictures(all) && hasStory(all));
    CHECK(summaryOf(all) == "2 of 4 files, 1 levels, archive of 7 bytes, 1 patch, voices: german; missing: well.pages; only in part: town.pages");
}

TEST(letters_places_and_promises_are_noticed) {
    const Folder f;
    const std::string root = (f.path / "RAGE").string();
    f.put("RAGE/Base/GameResources.Resources", "x");
    CHECK(realPath(root, "base/gameresources.resources") == root + "/Base/GameResources.Resources" && realPath(root, "base/none") == root + "/base/none" && realPath(root, "Base") == root + "/Base");
    CHECK(strayPictures(root).empty());
    f.put("RAGE/Base/well.pages", "x");
    CHECK(strayPictures(root) == "Base" && strayPictures(root + "/") == "Base");
    f.put("RAGE/dlc/more/virtualtextures/hills.pages", "");
    CHECK(strayPictures(root) == "Base");
    uint64_t bytes = 0;
    const uint64_t before = folderState(root, &bytes);
    CHECK(bytes == 2 && folderState(root) == before);
    f.put("RAGE/Virtualtextures/town.pages", "xyz");
    CHECK(strayPictures(root).empty() && folderState(root, &bytes) != before && bytes == 5);
    const uint64_t now = folderState(root);
    f.put("RAGE/Rage log.txt", "something else");
    CHECK(folderState(root) == now);
    // A Mac and an iPhone up to iOS 16 leave a small file in the place of one that is in iCloud.
    CHECK(notLoaded(f.path.string()).files == 0);
    f.put("RAGE/Base/.streamed.resources.icloud", "x"), f.put("RAGE/Virtualtextures/.pit.pages.icloud", "x"), f.put("RAGE/.readme.txt.icloud", "x"), f.put("RAGE/mp/base/.streamed.resources.icloud", "x");
    CHECK(notLoaded(f.path.string()).files == 2 && notLoaded(f.path.string()).zips == 0 && notLoaded("/no such folder").files == 0);
    f.put("RAGE/.holiday.zip.icloud", "x");
    CHECK(notLoaded(f.path.string()).files == 3 && notLoaded(f.path.string()).zips == 1);
}

TEST(zips_of_no_use_are_named_beside_the_good_one) {
    const Folder f;
    const std::string good = makeZip({{"RAGE/base/gameresources.resources", "text"}}, By::Windows), zip = f.put("one.zip", good);
    f.put("two.zip", good.substr(0, good.size() - 10)), f.put(".three.zip.icloud", "x"), f.put("four.zip.download/four.zip", good), f.put("five.zip.crdownload", "PK");
    f.put("letters.zip", makeZip({{"a.txt", "hello"}}, By::Windows)), f.put("._one.zip", "x"), f.put("six.zip/readme.txt", "x"), f.put("seven.txt", "x");
    std::vector<UselessZip> useless;
    CHECK(findGameZips(f.path.string(), &useless) == std::vector<std::string>{zip} && useless.size() == 4);
    if (useless.size() != 4) return;
    CHECK(useless[0].name == "five.zip" && useless[1].name == "four.zip" && useless[1].why.find("still downloading") != std::string::npos);
    CHECK(useless[2].name == "three.zip" && useless[2].why.find("iCloud") != std::string::npos && useless[3].name == "two.zip" && useless[3].why.find("not complete") != std::string::npos);
}

TEST(a_copy_by_hand_is_waited_for) {
    // What came while the folder was read is noticed too.
    FolderWatch read(1);
    CHECK(!read.settled(2) && read.moving() && read.settled(2) && !read.settled(2));
    FolderWatch w;
    CHECK(!w.settled(5) && !w.moving() && !w.settled(5) && !w.settled(5));
    CHECK(!w.settled(6) && w.moving() && !w.settled(7) && w.moving());  // it is still growing
    CHECK(w.settled(7) && !w.moving() && !w.settled(7));                // only once
    CHECK(!w.settled(8) && !w.settled(7) && !w.settled(7));             // as it was
    w.restart();
    CHECK(!w.settled(9) && !w.settled(9));
}
