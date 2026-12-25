// A tiny test harness: TEST(name) { CHECK(...); }
#pragma once
#include <cmath>
#include <cstdio>
#include <vector>

namespace check {
struct Test {
    const char* name;
    void (*fn)();
};
inline std::vector<Test>& tests() {
    static std::vector<Test> t;
    return t;
}
inline int& failures() {
    static int n = 0;
    return n;
}
struct Register {
    Register(const char* n, void (*f)()) { tests().push_back({n, f}); }
};
inline int runAll() {
    for (auto& t : tests()) {
        int before = failures();
        t.fn();
        std::printf("%s %s\n", failures() == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%zu tests, %d failed checks\n", tests().size(), failures());
    return failures() ? 1 : 0;
}
}  // namespace check

#define TEST(name)                                          \
    static void test_##name();                              \
    static check::Register register_##name(#name, test_##name); \
    static void test_##name()
#define CHECK(x) \
    ((x) ? void() : (++check::failures(), void(std::printf("%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #x))))
#define CHECK_NEAR(a, b, eps)                                                                  \
    do {                                                                                       \
        double a_ = (a), b_ = (b);                                                             \
        if (!(std::fabs(a_ - b_) <= (eps)))                                                    \
            ++check::failures(), std::printf("%s:%d: %s = %g, expected %g\n", __FILE__, __LINE__, #a, a_, b_); \
    } while (0)
