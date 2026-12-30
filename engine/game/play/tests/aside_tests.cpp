// What is worked on beside the game.
#include <atomic>
#include <stdexcept>
#include <vector>

#include "engine/game/play/aside.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;

TEST(what_is_done_aside_is_done_before_anybody_looks) {
    Aside<std::vector<int>> list;
    for (int i = 0; i < 3000; ++i) {
        list.go([i](std::vector<int>& v) { v.push_back(i); });
        if (i % 7 == 0) CHECK(list->size() == size_t(i) + 1 && list->back() == i);
    }
    CHECK(list->size() == 3000);
    bool inOrder = true;
    for (int i = 0; i < 3000; ++i) inOrder &= (*list.operator->())[size_t(i)] == i;
    CHECK(inOrder);
    list.go([](std::vector<int>& v) { v.push_back(1); });
    list.rest();
    CHECK(list->back() == 1);
    list.rest();
    list.go([](std::vector<int>& v) { v.push_back(2); });
    CHECK(list->back() == 2);
    list.reset();
    CHECK(list->empty());
}

TEST(who_goes_away_waits_for_what_is_done_aside) {
    std::atomic<int> begun{0}, ended{0};
    for (int i = 0; i < 300; ++i) {
        Aside<int> one;
        one.go([&](int& n) { ++begun, n = 1, ++ended; });
    }
    CHECK(begun == ended);
}

TEST(what_fails_aside_fails_where_somebody_looks) {
    Aside<int> one;
    for (int i = 0; i < 100; ++i) {
        one.go([](int&) { throw std::runtime_error("no"); });
        bool failed = false;
        try {
            (void)*one.operator->();
        } catch (const std::runtime_error&) {
            failed = true;
        }
        CHECK(failed);
        one.go([](int& n) { ++n; });
        CHECK(*one.operator->() == i + 1);
    }
}
