// Reads or writes state with one description for both directions, so that they cannot drift apart:
//
//   void state(StateIo& io) { io.io(count_); io.io(open_); io.enumeration(mode_, Mode::Last); }
//
// Little-endian. Reading never leaves the data: the first value that is cut off or impossible sets
// failed(), and everything after it keeps the value it had.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include "engine/core/math.h"

namespace rage::game {

class StateIo {
public:
    StateIo() = default;  // writes
    StateIo(const uint8_t* data, size_t size) : in_(data), size_(size), reading_(true) {}
    explicit StateIo(const std::vector<uint8_t>& data) : StateIo(data.data(), data.size()) {}

    bool reading() const { return reading_; }
    bool failed() const { return failed_; }
    void fail() { failed_ = true; }
    size_t left() const { return failed_ ? 0 : size_ - at_; }
    std::vector<uint8_t>& bytes() { return out_; }

    template <class T>
    std::enable_if_t<std::is_arithmetic_v<T>> io(T& v) {
        uint8_t raw[sizeof(T)] = {};
        if (!reading_) {
            pack(v, raw);
            // insert() makes GCC warn when sanitizing. A save has tens of thousands of these, so not byte by byte.
            const size_t at = out_.size();
            if (out_.capacity() < at + sizeof(T)) out_.reserve(std::max<size_t>(256, 2 * at));
            out_.resize(at + sizeof(T));
            std::memcpy(out_.data() + at, raw, sizeof(T));
            return;
        }
        if (!take(raw, sizeof(T))) return;
        T got{};
        unpack(raw, got);
        if constexpr (std::is_same_v<T, bool>) {
            if (raw[0] > 1) return fail();
        } else if constexpr (std::is_floating_point_v<T>) {
            if (!std::isfinite(got)) return fail();
        }
        v = got;
    }
    // Refuses values beyond `last`.
    template <class E>
    void enumeration(E& v, E last) {
        auto n = std::underlying_type_t<E>(v);
        io(n);
        if (reading_ && !failed_) {
            if (n > std::underlying_type_t<E>(last)) return fail();
            v = E(n);
        }
    }
    void io(std::string& s) {
        const size_t n = count(s.size(), 1);
        if (!reading_) {
            out_.insert(out_.end(), s.begin(), s.end());
        } else if (!failed_) {
            s.assign(reinterpret_cast<const char*>(in_ + at_), n);
            at_ += n;
        }
    }
    void io(std::vector<uint8_t>& b) {
        const size_t n = count(b.size(), 1);
        if (!reading_) {
            out_.insert(out_.end(), b.begin(), b.end());
        } else if (!failed_) {
            b.assign(in_ + at_, in_ + at_ + n);
            at_ += n;
        }
    }
    void io(Vec3& v) { io(v.x), io(v.y), io(v.z); }

    void io(std::vector<std::string>& list) {
        const size_t n = count(list.size(), 4);
        if (reading_) list.assign(n, {});
        for (std::string& s : list) io(s);
    }
    void io(std::set<std::string>& set) {
        std::vector<std::string> list(set.begin(), set.end());
        io(list);
        if (reading_ && !failed_) set = {list.begin(), list.end()};
    }
    template <class V, class F>
    void map(std::map<std::string, V>& m, F&& value) {
        const size_t n = count(m.size(), 5);
        if (!reading_) {
            for (auto& [k, v] : m) {
                std::string key = k;
                io(key);
                value(v);
            }
            return;
        }
        std::map<std::string, V> got;
        for (size_t i = 0; i < n && !failed_; ++i) {
            std::string key;
            V v{};
            io(key);
            value(v);
            got[std::move(key)] = std::move(v);
        }
        if (!failed_) m = std::move(got);
    }
    // The length of a list whose items take at least `itemBytes` each. When reading, a length that the
    // rest of the data cannot hold fails and gives 0, so it is safe to allocate.
    size_t count(size_t n, size_t itemBytes) {
        uint32_t c = uint32_t(n);
        io(c);
        if (!reading_) return n;
        if (failed_ || c > left() / itemBytes) {
            fail();
            return 0;
        }
        return c;
    }

private:
    template <class T>
    static void pack(T v, uint8_t* raw) {
        if constexpr (std::is_same_v<T, float>) {
            uint32_t u;
            std::memcpy(&u, &v, 4);
            pack(u, raw);
        } else if constexpr (std::is_same_v<T, double>) {
            uint64_t u;
            std::memcpy(&u, &v, 8);
            pack(u, raw);
        } else {
            for (size_t i = 0; i < sizeof(T); ++i) raw[i] = uint8_t(uint64_t(v) >> (8 * i));
        }
    }
    template <class T>
    static void unpack(const uint8_t* raw, T& v) {
        if constexpr (std::is_same_v<T, float>) {
            uint32_t u;
            unpack(raw, u);
            std::memcpy(&v, &u, 4);
        } else if constexpr (std::is_same_v<T, double>) {
            uint64_t u;
            unpack(raw, u);
            std::memcpy(&v, &u, 8);
        } else {
            uint64_t u = 0;
            for (size_t i = 0; i < sizeof(T); ++i) u |= uint64_t(raw[i]) << (8 * i);
            v = T(u);
        }
    }
    bool take(uint8_t* to, size_t n) {
        if (failed_ || size_ - at_ < n) {
            fail();
            return false;
        }
        std::memcpy(to, in_ + at_, n);
        at_ += n;
        return true;
    }

    const uint8_t* in_ = nullptr;
    size_t size_ = 0, at_ = 0;
    bool reading_ = false, failed_ = false;
    std::vector<uint8_t> out_;
};

// 64-bit FNV-1a.
inline uint64_t hashBytes(const void* data, size_t size, uint64_t h = 0xcbf29ce484222325ull) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

}  // namespace rage::game
