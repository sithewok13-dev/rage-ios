// The run log: what it writes, and what the next run makes of the ways in which a program can end.
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "engine/render/run_log.h"
#include "tests/check.h"

using namespace rage;

namespace {

const char* kLog = "run_log_test.txt";
const char* kState = "run_log_test.state";

runlog::Options options() {
    runlog::Options o;
    o.logFile = kLog, o.stateFile = kState, o.about = "Test 1.0", o.hide = "/home/somebody";
    return o;
}
std::string text() {
    std::ifstream f(kLog);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

// Runs `what` in another process after open(), and returns the signal that ended it.
int run(const std::function<void()>& what, bool (*other)() = nullptr) {
    std::fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        if (!std::freopen("/dev/null", "w", stderr)) _exit(4);
        for (int s : {SIGSEGV, SIGABRT}) signal(s, SIG_DFL);  // sanitizers have handlers of their own
        runlog::Previous p;
        runlog::Options o = options();
        o.other = other;
        if (!runlog::open(o, p)) _exit(3);
        what();
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return WIFSIGNALED(status) ? WTERMSIG(status) : -WEXITSTATUS(status);
}
runlog::Previous next() {
    runlog::Previous p;
    runlog::Options o = options();
    o.catchCrashes = false;
    CHECK(runlog::open(o, p));
    runlog::closed();
    runlog::reset();
    return p;
}
void clean() { std::remove(kLog), std::remove(kState); }
void work(size_t used, size_t free) {
    runlog::level("Made-up level");
    runlog::sample(used, free);
    runlog::phase("Loading models");
}
constexpr size_t MB = 1 << 20;
volatile uintptr_t nowhere = 0x10;  // unknown to the compiler
int useUp(int n) {
    volatile char room[4096];
    room[n % 4096] = char(n);
    return n == 0 ? 0 : useUp(n + 1) + room[(n + 1) % 4096];
}

}  // namespace

TEST(run_log_tells_how_the_last_run_ended) {
    clean();
    CHECK(next().end == runlog::End::FirstRun);
    CHECK(next().end == runlog::End::Closed);

    CHECK(run([] { work(900 * MB, 500 * MB); raise(SIGKILL); }) == SIGKILL);
    runlog::Previous p = next();
    CHECK(p.end == runlog::End::Unknown && p.bad());
    CHECK(has(p.text, "Loading models") && has(p.text, "Made-up level") && has(p.text, "900 MB"));

    CHECK(run([] { work(1900 * MB, 40 * MB); raise(SIGKILL); }) == SIGKILL);
    CHECK(next().end == runlog::End::Memory);
    CHECK(run([] { work(900 * MB, 900 * MB); runlog::memoryWarning(); raise(SIGKILL); }) == SIGKILL);
    p = next();
    CHECK(p.end == runlog::End::Memory && has(p.text, "1 memory warnings"));
    CHECK(run([] { work(900 * MB, 0); runlog::background(true); raise(SIGKILL); }) == SIGKILL);
    p = next();
    CHECK(p.end == runlog::End::InBackground && !p.bad());
    CHECK(run([] { work(900 * MB, 0); runlog::background(true); runlog::background(false); raise(SIGKILL); }) == SIGKILL);
    CHECK(next().end == runlog::End::Unknown);
    CHECK(run([] { runlog::closed(); }) == 0);
    CHECK(next().end == runlog::End::Closed);
}

TEST(run_log_leaves_out_folders) {
    const auto left = [](const char* s) { return runlog::withoutPlaces(s); };
    CHECK(left("/Volumes/Ann Example/RAGE/base/a.pages cannot be read") == "…/a.pages cannot be read");
    CHECK(left("Cannot open '/a/b/c.txt'") == "Cannot open '…/c.txt'");
    CHECK(left("from file:///private/x/c.txt") == "from …/c.txt");
    CHECK(left("/private~/Documents/Rage/c.txt") == "…/c.txt");
    // What is no path from the root stays as it is.
    for (const char* s : {"virtualtextures/a.pages is missing", "~/Documents/a.txt", "60 / 60 fps, 1/2, 3 m/s", "", "/", "app + 0x10"}) CHECK(left(s) == s);
    CHECK(left("x /") == "x /");
}

TEST(run_log_records_crashes) {
    clean();
    // Still ends by the signal, so that the system can write its own report.
    CHECK(run([] { work(800 * MB, 40 * MB); raise(SIGSEGV); }) == SIGSEGV);
    CHECK(has(text(), "CRASH 11 (SIGSEGV") && has(text(), "app + 0x"));
    runlog::Previous p = next();
    CHECK(p.end == runlog::End::Crash && has(p.text, "SIGSEGV") && has(p.text, "Loading models"));
    // A real fault, on a thread that has no stack of its own for signals.
    CHECK(run([] { std::thread([] { *reinterpret_cast<volatile int*>(nowhere) = 1; }).join(); }) == SIGSEGV);
    CHECK(has(text(), "at address 0x10"));
    CHECK(next().end == runlog::End::Crash);
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
    // Without a stack left; the handler has one of its own.
    CHECK(run([] {
              std::thread([] {
                  runlog::guardThread();
                  runlog::guardThread();
                  useUp(1);
              }).join();
          }) != 0);
    CHECK(next().end == runlog::End::Crash);
    // Out of memory inside of the log itself: it must end, with the reason.
    CHECK(run([] {
              const std::string large(size_t(200) << 20, 'x');
              const rlimit little{size_t(16) << 20, size_t(16) << 20};
              if (setrlimit(RLIMIT_DATA, &little) != 0) _exit(5);
              alarm(20);
              runlog::phase(large);
          }) == SIGABRT);
    CHECK(next().end == runlog::End::Exception);
#endif
    CHECK(run([] { std::abort(); }) == SIGABRT);
    CHECK(next().end == runlog::End::Crash);
    CHECK(run([] { std::thread([] { throw std::runtime_error("cannot read /home/somebody/file"); }).join(); }) == SIGABRT);
    p = next();
    CHECK(p.end == runlog::End::Exception && has(p.text, "cannot read ~/file"));
    CHECK(!has(text(), "somebody"));
    // Those that only the app knows are named at once: there may be no time for a second try.
    struct Foreign {};
    const auto thrown = [] { std::thread([] { throw Foreign(); }).join(); };
    CHECK(run(thrown) == SIGABRT);
    CHECK(has(next().text, "of unknown type"));
    CHECK(run(thrown, [] {
              try {
                  throw;
              } catch (const Foreign&) {
                  return runlog::exception("NSForeign", "because"), true;
              } catch (...) {
                  return false;
              }
          }) == SIGABRT);
    p = next();
    CHECK(p.end == runlog::End::Exception && has(p.text, "NSForeign, because") && !has(text().substr(text().rfind("!! ERROR")), "unknown type"));
    CHECK(run([] { runlog::exception("NSRangeException", "index 5", {1, 2}); raise(SIGABRT); }) == SIGABRT);
    p = next();
    CHECK(p.end == runlog::End::Exception && has(p.text, "NSRangeException, index 5"));
}

TEST(run_log_notices_a_stuck_main_thread) {
    clean();
    runlog::Previous p;
    runlog::Options o = options();
    o.catchCrashes = false;
    CHECK(runlog::open(o, p));
    CHECK(runlog::sample(5 * MB, 0) < 0.5);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK(runlog::sample(3 * MB, 0) >= 0.05);
    runlog::beat();
    CHECK(runlog::sample(3 * MB, 0) < 0.05);
    CHECK(runlog::peakBytes() == 5 * MB);
    runlog::reset();
}

TEST(run_log_stays_small_and_survives_damage) {
    clean();
    runlog::Previous p;
    runlog::Options o = options();
    o.catchCrashes = false, o.mostBytes = 4000;
    CHECK(runlog::open(o, p));
    for (int i = 0; i < 500; ++i) runlog::line("line %d in /home/somebody/x\nand more", i);
    const std::string t = text();
    CHECK(t.size() <= 4000 && has(t, "line 499 in ~/x and more") && !has(t, "line 20 "));
    runlog::reset();
    for (size_t n : {0, 3, 40, 100000}) {
        std::ofstream(kState, std::ios::binary) << std::string(n, 'x');
        CHECK(runlog::open(o, p));
        CHECK(p.end == runlog::End::FirstRun);
        runlog::reset();
    }
    // Nothing open: nothing happens.
    runlog::line("%d", 1), runlog::phase("x"), runlog::memoryWarning(), runlog::beat(), runlog::closed();
    CHECK(runlog::sample(1, 1) == 0);
    o.logFile = "no/such/folder/log.txt";
    CHECK(!runlog::open(o, p));
    runlog::reset();
    clean();
}
