#include "engine/render/run_log.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/ucontext.h>
#else
#include <ucontext.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <new>

namespace rage {
namespace runlog {
namespace {

constexpr uint32_t kMagic = 0x52474c33;
constexpr size_t kLowMemory = size_t(120) << 20;  // left when a kill is put down to memory
constexpr int64_t kWarned = 30000;                // ms after a memory warning in which it is too
constexpr int kStuck = 8000;                      // ms

// Written by one side and read by the next run. Plain values: half a string does no harm.
struct State {
    uint32_t magic, size;
    uint32_t closed, inBackground;
    uint32_t signal, exception;
    uint32_t warnings, stuck;  // ms without a beat
    int64_t now, lastWarning;  // ms since the start; lastWarning -1: none
    uint64_t used, free, peak;
    char phase[96], level[96], why[320];
};

// Behind the other in the same file, so that one which an earlier version wrote can still be judged.
struct Trail {
    static constexpr uint32_t kMagic = 0x52474431, kRoom = 64;
    uint32_t magic, next;  // `next` counts on; the places are used in turn
    struct Entry {
        int64_t at;      // ms since the start
        uint32_t times;
        char what[84];
    } entries[kRoom];
};

constexpr size_t kTrailAt = (sizeof(State) + 15) / 16 * 16, kFile = kTrailAt + sizeof(Trail);

std::mutex lock_;
State* state_ = nullptr;
Trail* trail_ = nullptr;  // in the same piece of memory
std::atomic<int> fd_{-1};
Options options_;
size_t recent_ = 0;
int64_t start_ = 0, lastSample_ = 0;
std::atomic<int> stuck_{0};
uintptr_t base_ = 0;
char anchor_;  // its address tells where the program was loaded
std::terminate_handler terminateBefore_ = nullptr;

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS};
constexpr size_t kSignalCount = sizeof(kSignals) / sizeof(kSignals[0]);
struct sigaction before_[kSignalCount];
alignas(16) char signalStack_[65536];

int64_t milliseconds() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

void copy(char* to, size_t size, const std::string& from) {
    const size_t n = std::min(size - 1, from.size());
    std::memcpy(to, from.data(), n);
    std::memset(to + n, 0, size - n);
}

std::string hidden(std::string s) {
    if (options_.hide.size() > 1)
        for (size_t at; (at = s.find(options_.hide)) != std::string::npos;) s.replace(at, options_.hide.size(), "~");
    for (char& c : s)
        if (uint8_t(c) < 32) c = ' ';
    return withoutPlaces(std::move(s));
}

const char* signalName(int s) {
    switch (s) {
        case SIGSEGV: return "SIGSEGV, bad memory access";
        case SIGBUS: return "SIGBUS, bad memory access";
        case SIGILL: return "SIGILL, bad instruction";
        case SIGFPE: return "SIGFPE, arithmetic error";
        case SIGABRT: return "SIGABRT, gave up";
        case SIGTRAP: return "SIGTRAP, failed check";
        case SIGSYS: return "SIGSYS, bad system call";
        default: return "signal";
    }
}

// ---- Usable in a signal handler: no allocation, no locks, no printf.
struct Text {
    char b[160];
    size_t n = 0;
    Text& operator<<(const char* s) {
        while (*s && n < sizeof(b)) b[n++] = *s++;
        return *this;
    }
    Text& number(uint64_t v, unsigned radix) {
        char d[24];
        int k = 0;
        do d[k++] = "0123456789abcdef"[v % radix];
        while (v /= radix);
        while (k && n < sizeof(b)) b[n++] = d[--k];
        return *this;
    }
    void write() {
        const int fd = fd_.load();
        for (size_t at = 0; fd >= 0 && at < n;) {
            const ssize_t w = ::write(fd, b + at, n - at);
            if (w <= 0) break;
            at += size_t(w);
        }
        n = 0;
    }
};

// Addresses in the program as distances from its start, which is what a symbol file needs.
void writeAddress(uintptr_t a) {
    Text t;
    t << "          ";
    if (a >= base_ && a - base_ < (uintptr_t(1) << 27)) (t << "app + 0x").number(a - base_, 16);
    else (t << "system 0x").number(a, 16);
    t << "\n";
    t.write();
}

void onSignal(int s, siginfo_t* info, void* context) {
    static std::atomic<int> once{0};
    const int savedErrno = errno;
    if (!once.exchange(1)) {
        if (state_) state_->signal = uint32_t(s);
        Text t;
        (t << "!!        CRASH ").number(uint64_t(s), 10) << " (" << signalName(s) << ") at address 0x";
        t.number(uint64_t(reinterpret_cast<uintptr_t>(info ? info->si_addr : nullptr)), 16) << "\n";
        t.write();
        uintptr_t pc = 0, link = 0, frame = 0, sp = 0;
        const auto* u = static_cast<const ucontext_t*>(context);
        if (u) {
#if defined(__APPLE__) && defined(__aarch64__)
            pc = uintptr_t(__darwin_arm_thread_state64_get_pc(u->uc_mcontext->__ss));
            link = uintptr_t(__darwin_arm_thread_state64_get_lr(u->uc_mcontext->__ss));
            frame = uintptr_t(__darwin_arm_thread_state64_get_fp(u->uc_mcontext->__ss));
            sp = uintptr_t(__darwin_arm_thread_state64_get_sp(u->uc_mcontext->__ss));
#elif defined(__APPLE__) && defined(__x86_64__)
            pc = uintptr_t(u->uc_mcontext->__ss.__rip), frame = uintptr_t(u->uc_mcontext->__ss.__rbp);
            sp = uintptr_t(u->uc_mcontext->__ss.__rsp);
#elif defined(__linux__) && defined(__x86_64__)
            pc = uintptr_t(u->uc_mcontext.gregs[REG_RIP]), frame = uintptr_t(u->uc_mcontext.gregs[REG_RBP]);
            sp = uintptr_t(u->uc_mcontext.gregs[REG_RSP]);
#elif defined(__linux__) && defined(__aarch64__)
            pc = uintptr_t(u->uc_mcontext.pc), link = uintptr_t(u->uc_mcontext.regs[30]);
            frame = uintptr_t(u->uc_mcontext.regs[29]), sp = uintptr_t(u->uc_mcontext.sp);
#endif
        }
        if (pc) writeAddress(pc);
        if (link) writeAddress(link);
        // Chain of stack frames. If it is broken and this faults as well, the system ends the program at once,
        // with the most important part already written. Hence no attempt when it looks wrong.
        for (int i = 0; i < 40 && frame >= sp && frame - sp < 512 * 1024 && frame % sizeof(void*) == 0; ++i) {
            const uintptr_t* f = reinterpret_cast<const uintptr_t*>(frame);
            uintptr_t to = f[1];
#if defined(__APPLE__) && defined(__aarch64__)
            to &= 0x0000000fffffffffu;  // without a signature
#endif
            if (!to) break;
            writeAddress(to);
            sp = frame + 1, frame = f[0];
        }
    }
    // Let what would have happened without this handler happen, a system crash report included. A fault repeats
    // itself on return; what was sent from somewhere has to be sent again.
    for (size_t i = 0; i < kSignalCount; ++i)
        if (kSignals[i] == s) sigaction(s, &before_[i], nullptr);
    if (!info || info->si_code <= 0 || info->si_code == SI_USER || s == SIGABRT) raise(s);
    errno = savedErrno;
}

[[noreturn]] void onTerminate() {
    static std::atomic<int> once{0};
    if (!once.exchange(1)) {
        std::string why = "no reason given";
        if (std::exception_ptr e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception& x) {
                why = x.what();
            } catch (...) {
                if (!options_.other || !options_.other()) why = "of unknown type";
            }
        }
        if (state_ && !state_->exception) exception("C++ exception", why);
    }
    if (terminateBefore_) terminateBefore_();
    std::abort();
}

// ---- With lock_ held.
void put(const std::string& s) {
    const int fd = fd_.load();
    if (fd < 0) return;
    for (size_t at = 0; at < s.size();) {
        const ssize_t w = ::write(fd, s.data() + at, s.size() - at);
        if (w <= 0) return;
        at += size_t(w);
    }
}

void trim() {
    const int fd = fd_.load();
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || size_t(st.st_size) <= options_.mostBytes) return;
    std::string tail(options_.mostBytes / 2, 0);
    const ssize_t got = pread(fd, &tail[0], tail.size(), st.st_size - off_t(tail.size()));
    if (got <= 0) return;
    tail.resize(size_t(got));
    const size_t begin = tail.find('\n');
    tail = "(older lines were removed)\n" + (begin == std::string::npos ? std::string() : tail.substr(begin + 1));
    if (ftruncate(fd, 0) == 0) put(tail);  // the file is open for appending
}

void add(const std::string& text) {
    if (fd_.load() < 0) return;
    char at[32];
    std::snprintf(at, sizeof(at), "%8.2f  ", double(milliseconds() - start_) / 1000);
    put(at + readable(hidden(text)) + "\n");
    trim();
}

std::string megabytes(uint64_t b) { return std::to_string(b >> 20) + " MB"; }
std::string memoryText(const State& s) {
    std::string t = megabytes(s.used) + " used";
    if (s.free) t += ", " + megabytes(s.free) + " free";
    return t;
}

// `now` in ms since the start of the run they are from.
std::vector<std::string> told(const Trail& t, int64_t now, double seconds) {
    std::vector<std::pair<double, std::string>> found;
    std::vector<std::string> out;
    if (t.magic != Trail::kMagic) return out;
    for (uint32_t i = t.next > Trail::kRoom ? t.next - Trail::kRoom : 0; i != t.next; ++i) {
        const Trail::Entry& e = t.entries[i % Trail::kRoom];
        const double ago = double(now - e.at) / 1000;
        if (!e.what[0] || !(ago <= seconds)) continue;
        std::string what(e.what, strnlen(e.what, sizeof(e.what)));
        if (e.times > 1) what += ", " + std::to_string(e.times) + " times";
        found.push_back({std::max(0.0, ago), what});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [ago, what] : found) out.push_back(std::to_string(int(ago + 0.5)) + " s ago: " + what);
    return out;
}

Previous judge(State s) {
    Previous p;
    if (s.magic != kMagic || s.size != sizeof(State)) return p;
    s.phase[sizeof(s.phase) - 1] = s.level[sizeof(s.level) - 1] = s.why[sizeof(s.why) - 1] = 0;
    if (s.exception) p.end = End::Exception, p.text = std::string("It stopped with an error: ") + s.why + ".";
    else if (s.signal) p.end = End::Crash, p.text = std::string("It crashed (") + signalName(int(s.signal)) + ").";
    else if (s.closed) p.end = End::Closed, p.text = "It was closed.";
    else if (s.inBackground) p.end = End::InBackground, p.text = "It was ended while in the background, which is normal.";
    else if ((s.free && s.free < kLowMemory) || (s.lastWarning >= 0 && s.now - s.lastWarning < kWarned))
        p.end = End::Memory, p.text = "The system probably ended it because it used too much memory.";
    else if (s.stuck >= uint32_t(kStuck)) p.end = End::Stuck, p.text = "It had stopped responding.";
    else p.end = End::Unknown, p.text = "It ended suddenly without a crash being noticed. Memory may have run out at once, or something else ended it.";
    p.text += " Doing: " + std::string(s.phase[0] ? s.phase : "nothing yet") + ".";
    if (s.level[0]) p.text += " Level: " + std::string(s.level) + ".";
    p.text += " After " + std::to_string(s.now / 1000) + " s, " + memoryText(s) + ", at most " + megabytes(s.peak) + ", " +
              std::to_string(s.warnings) + " memory warnings.";
    return p;
}

}  // namespace

// Whether it begins with the name of a file that only the game or the app itself has.
static bool ownName(const std::string& s) {
    for (const char* ours : {"Rage saved game", "Rage log.txt"})
        if (s.compare(0, std::strlen(ours), ours) == 0) return true;
    size_t end = 0;
    while (end < s.size() && (std::isalnum(uint8_t(s[end])) || std::strchr("._-", s[end]))) ++end;
    while (end > 0 && s[end - 1] == '.') --end;  // of the sentence
    const size_t dot = s.rfind('.', end ? end - 1 : 0);
    if (end == 0 || dot == std::string::npos || dot == 0) return false;
    const std::string kind = s.substr(dot + 1, end - dot - 1);
    for (const char* known : {"pages", "pageLines", "resources", "streamed", "patch", "bik", "mp4", "metal", "metallib", "mm", "cpp", "h"})
        if (kind == known) return true;
    return false;
}

std::string withoutPlaces(std::string s) {
    const auto starts = [&](size_t i) {
        if (s.compare(i, 2, "~/") == 0) return true;
        // The name of a computer may come with it: "smb://…".
        if (std::isalpha(uint8_t(s[i])) && (i == 0 || !std::isalnum(uint8_t(s[i - 1])))) {
            size_t to = i;
            while (to < s.size() && std::isalnum(uint8_t(s[to]))) ++to;
            if (s.compare(to, 3, "://") == 0) return true;
        }
        return s[i] == '/' && i + 1 < s.size() && s[i + 1] != ' ' && s[i + 1] != '/' && (i == 0 || !(std::isalnum(uint8_t(s[i - 1])) || std::strchr("~._-/)", s[i - 1])));
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (!starts(i)) continue;
        const std::string name = s.substr(s.rfind('/') + 1);
        const size_t from = i >= 3 && s.compare(i - 3, 3, "…") == 0 ? i - 3 : i;  // it was done before
        std::string rest;
        if (ownName(name)) {
            rest = "/" + name;
        } else {
            // A quotation mark before it tells where it ends, otherwise a colon does.
            const char quote = from > 0 && (s[from - 1] == '\'' || s[from - 1] == '"') ? s[from - 1] : 0;
            const size_t end = quote ? name.rfind(quote) : name.find(": ");
            if (end != std::string::npos) rest = name.substr(end);
        }
        s = s.substr(0, from) + "…" + rest;
        break;
    }
    return s;
}

std::string readable(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    bool bad = false;  // the one before was
    for (size_t i = 0; i < s.size();) {
        const auto at = [&](size_t k) { return i + k < s.size() ? uint8_t(s[i + k]) : uint8_t(0); };
        const uint8_t a = at(0), b = at(1);
        size_t n = 0;
        if (a > 0 && a < 0x80) n = 1;
        else if (a >= 0xc2 && a < 0xe0) n = 2;
        else if (a >= 0xe0 && a < 0xf0) n = (a == 0xe0 && b < 0xa0) || (a == 0xed && b >= 0xa0) ? 0 : 3;
        else if (a >= 0xf0 && a < 0xf5) n = (a == 0xf0 && b < 0x90) || (a == 0xf4 && b >= 0x90) ? 0 : 4;
        for (size_t k = 1; k < n; ++k)
            if ((at(k) & 0xc0) != 0x80) n = 0;
        if (n) out.append(s, i, n), i += n, bad = false;
        else {
            if (!bad) out += '?';
            bad = true, ++i;
        }
    }
    return out;
}

bool open(const Options& o, Previous& previous) {
    previous = Previous();
    std::lock_guard<std::mutex> lock(lock_);
    if (state_) return false;
    options_ = o;
    start_ = lastSample_ = milliseconds();
    stuck_ = 0;

    bool kept = false;
    const int file = ::open(o.stateFile.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file >= 0) {
        State old{};
        Trail trail{};
        if (pread(file, &old, sizeof(old), 0) == ssize_t(sizeof(old))) {
            previous = judge(old);
            if (previous.end != End::FirstRun && pread(file, &trail, sizeof(trail), kTrailAt) == ssize_t(sizeof(trail))) previous.doings = told(trail, old.now, 30);
        }
        // Written, not only made that long: on a full device touching what has no place there yet would end the program. Then it
        // sits in memory only, and what is asked for while the program runs is there all the same.
        const std::vector<char> nothing(kFile, 0);
        const bool room = ftruncate(file, kFile) == 0 && pwrite(file, nothing.data(), kFile, 0) == ssize_t(kFile);
        void* m = room ? mmap(nullptr, kFile, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0) : MAP_FAILED;
        ::close(file);
        kept = m != MAP_FAILED;
        if (!kept) m = mmap(nullptr, kFile, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (m != MAP_FAILED) {
            state_ = static_cast<State*>(m);
            trail_ = reinterpret_cast<Trail*>(static_cast<char*>(m) + kTrailAt);
            trail_->magic = Trail::kMagic;
            state_->lastWarning = -1;
            state_->size = sizeof(State), state_->magic = kMagic;
        }
    }
    fd_ = ::open(o.logFile.c_str(), O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0644);

    char date[32] = "";
    const time_t now = time(nullptr);
    tm utc;
    if (gmtime_r(&now, &utc)) std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M UTC", &utc);
    put(std::string("\n==== ") + date + "  " + hidden(o.about) + "\n");
    if (previous.end != End::FirstRun) put((previous.bad() ? "!!  " : "    ") + std::string("Last time: ") + hidden(previous.text) + "\n");
    if (previous.bad())
        for (const std::string& d : previous.doings) put("!!    " + d + "\n");
    trim();

    Dl_info where;
    if (dladdr(&anchor_, &where)) base_ = reinterpret_cast<uintptr_t>(where.dli_fbase);
    if (o.catchCrashes) {
        stack_t alternative{};
        alternative.ss_sp = signalStack_, alternative.ss_size = sizeof(signalStack_);
        sigaltstack(&alternative, nullptr);  // for this thread, so that running out of stack can be told
        struct sigaction a{};
        a.sa_sigaction = onSignal;
        a.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&a.sa_mask);
        for (size_t i = 0; i < kSignalCount; ++i) sigaction(kSignals[i], &a, &before_[i]);
        terminateBefore_ = std::set_terminate(onTerminate);
    }
    return kept && fd_ >= 0;
}

void line(const char* format, ...) {
    char b[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(b, sizeof(b), format, args);
    va_end(args);
    std::lock_guard<std::mutex> lock(lock_);
    add(b);
}

void did(const std::string& what) {
    std::lock_guard<std::mutex> lock(lock_);
    if (!trail_ || what.empty()) return;
    char text[sizeof(Trail::Entry::what)];
    std::string s = hidden(what);
    if (s.size() >= sizeof(text)) {  // not in the middle of a letter
        size_t n = sizeof(text) - 1;
        while (n > 0 && (uint8_t(s[n]) & 0xc0) == 0x80) --n;
        s.resize(n);
    }
    copy(text, sizeof(text), s);
    const int64_t now = milliseconds() - start_;
    // The clock of sample() stands still for a moment longer.
    if (state_) state_->now = std::max(state_->now, now);
    for (uint32_t back = 1; back <= std::min<uint32_t>(3, trail_->next); ++back) {
        Trail::Entry& e = trail_->entries[(trail_->next - back) % Trail::kRoom];
        if (std::strcmp(e.what, text) != 0 || now - e.at > 10000) continue;
        e.at = now, ++e.times;
        return;
    }
    Trail::Entry& e = trail_->entries[trail_->next % Trail::kRoom];
    e.what[0] = 0;  // if it ends here, the place is empty
    e.at = now, e.times = 1;
    std::memcpy(e.what, text, sizeof(text));
    ++trail_->next;
}

std::vector<std::string> doings(double seconds) {
    std::lock_guard<std::mutex> lock(lock_);
    return trail_ ? told(*trail_, milliseconds() - start_, seconds) : std::vector<std::string>();
}

void phase(const std::string& what) {
    std::lock_guard<std::mutex> lock(lock_);
    if (!state_) return;
    copy(state_->phase, sizeof(state_->phase), hidden(what));
    add(what + "  (" + memoryText(*state_) + ")");
}

void level(const std::string& name) {
    std::lock_guard<std::mutex> lock(lock_);
    if (state_) copy(state_->level, sizeof(state_->level), hidden(name));
}

void background(bool inBackground) {
    std::lock_guard<std::mutex> lock(lock_);
    if (!state_) return;
    state_->inBackground = inBackground;
    add(inBackground ? "In the background" : "In the foreground");
}

void memoryWarning() {
    std::lock_guard<std::mutex> lock(lock_);
    if (!state_) return;
    ++state_->warnings;
    state_->lastWarning = milliseconds() - start_;
    add("Memory warning from the system  (" + memoryText(*state_) + ")");
}

void closed() {
    std::lock_guard<std::mutex> lock(lock_);
    if (!state_) return;
    state_->closed = 1;
    add("Closed");
}

double sample(size_t used, size_t free) {
    std::lock_guard<std::mutex> lock(lock_);
    if (!state_) return 0;
    const int64_t now = milliseconds();
    // A program that was suspended was not stuck, so long gaps between samples count for little.
    const int64_t step = std::min<int64_t>(now - lastSample_, 1000);
    lastSample_ = now;
    const int stuck = stuck_ += int(step);
    state_->now = now - start_;
    state_->used = used, state_->free = free;
    state_->peak = std::max<uint64_t>(state_->peak, used);
    recent_ = std::max(recent_, used);
    state_->stuck = uint32_t(stuck);
    return double(stuck) / 1000;
}

void beat() { stuck_ = 0; }

size_t recentPeak() {
    std::lock_guard<std::mutex> lock(lock_);
    return recent_;
}
void forgetPeak() {
    std::lock_guard<std::mutex> lock(lock_);
    recent_ = 0;
}

size_t peakBytes() {
    std::lock_guard<std::mutex> lock(lock_);
    return state_ ? size_t(state_->peak) : 0;
}

void exception(const std::string& name, const std::string& why, const std::vector<uintptr_t>& calls) {
    // It may have come out of a function here that holds the lock. Then there is no line, but still the reason.
    std::unique_lock<std::mutex> lock(lock_, std::try_to_lock);
    for (int i = 0; i < 50 && !lock.owns_lock(); ++i) {
        usleep(2000);
        (void)lock.try_lock();
    }
    if (!state_) return;
    copy(state_->why, sizeof(state_->why), hidden(name + ", " + why));
    state_->exception = 1;
    if (!lock.owns_lock()) return;
    add("!! ERROR " + name + ": " + why);
    for (uintptr_t a : calls) writeAddress(a);
}

void guardThread() {
    if (!options_.catchCrashes || !state_) return;
    struct Stack {
        std::unique_ptr<char[]> memory{new (std::nothrow) char[sizeof(signalStack_)]};
        Stack() {
            stack_t now{}, own{};
            if (!memory || sigaltstack(nullptr, &now) != 0 || !(now.ss_flags & SS_DISABLE)) {
                memory.reset();
                return;
            }
            own.ss_sp = memory.get(), own.ss_size = sizeof(signalStack_);
            sigaltstack(&own, nullptr);
        }
        ~Stack() {
            if (!memory) return;
            stack_t none{};
            none.ss_flags = SS_DISABLE;
            none.ss_size = sizeof(signalStack_);  // some systems look at it all the same
            sigaltstack(&none, nullptr);
        }
    };
    thread_local Stack stack;
    (void)stack;
}

void reset() {
    std::lock_guard<std::mutex> lock(lock_);
    if (state_ && options_.catchCrashes) {
        for (size_t i = 0; i < kSignalCount; ++i) sigaction(kSignals[i], &before_[i], nullptr);
        std::set_terminate(terminateBefore_);
        stack_t none{};
        none.ss_flags = SS_DISABLE;
        sigaltstack(&none, nullptr);
    }
    if (state_) munmap(state_, kFile);
    state_ = nullptr, trail_ = nullptr;
    const int fd = fd_.exchange(-1);
    if (fd >= 0) ::close(fd);
}

}  // namespace runlog
}  // namespace rage
