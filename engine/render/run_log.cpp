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

std::mutex lock_;
State* state_ = nullptr;
std::atomic<int> fd_{-1};
Options options_;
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
    put(at + hidden(text) + "\n");
    trim();
}

std::string megabytes(uint64_t b) { return std::to_string(b >> 20) + " MB"; }
std::string memoryText(const State& s) {
    std::string t = megabytes(s.used) + " used";
    if (s.free) t += ", " + megabytes(s.free) + " free";
    return t;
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

std::string withoutPlaces(std::string s) {
    const auto starts = [&](size_t i) {
        if (s.compare(i, 7, "file://") == 0) return true;
        return s[i] == '/' && i + 1 < s.size() && s[i + 1] != ' ' && s[i + 1] != '/' && (i == 0 || !(std::isalnum(uint8_t(s[i - 1])) || std::strchr("~._-/)", s[i - 1])));
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (!starts(i)) continue;
        const size_t last = s.rfind('/');
        if (last > i) s.replace(i, last - i, "…");
        break;
    }
    return s;
}

bool open(const Options& o, Previous& previous) {
    previous = Previous();
    std::lock_guard<std::mutex> lock(lock_);
    if (state_) return false;
    options_ = o;
    start_ = lastSample_ = milliseconds();
    stuck_ = 0;

    const int file = ::open(o.stateFile.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (file >= 0) {
        State old{};
        if (pread(file, &old, sizeof(old), 0) == ssize_t(sizeof(old))) previous = judge(old);
        void* m = ftruncate(file, sizeof(State)) == 0 ? mmap(nullptr, sizeof(State), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0) : MAP_FAILED;
        ::close(file);
        if (m != MAP_FAILED) {
            state_ = static_cast<State*>(m);
            std::memset(state_, 0, sizeof(State));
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
    return state_ && fd_ >= 0;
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
    state_->stuck = uint32_t(stuck);
    return double(stuck) / 1000;
}

void beat() { stuck_ = 0; }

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
    if (state_) munmap(state_, sizeof(State));
    state_ = nullptr;
    const int fd = fd_.exchange(-1);
    if (fd >= 0) ::close(fd);
}

}  // namespace runlog
}  // namespace rage
