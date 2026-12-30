// Small vector maths used by every part of the engine.
//
// Conventions: right-handed world, +Z up. Matrices are column-major and act on
// column vectors. Clip space is Metal/D3D style (depth 0..1) with REVERSED depth:
// 1 at the near plane, 0 at infinity.
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>

namespace rage {

constexpr float kPi = 3.14159265358979323846f;
inline float radians(float deg) { return deg * (kPi / 180.0f); }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Vec2 {
    float x = 0, y = 0;
};
inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
inline float length(Vec2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }

struct Vec3 {
    float x = 0, y = 0, z = 0;
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
};
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec3 operator*(float s, Vec3 a) { return a * s; }
inline Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline Vec3& operator+=(Vec3& a, Vec3 b) { return a = a + b; }
inline Vec3& operator-=(Vec3& a, Vec3 b) { return a = a - b; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float lengthSq(Vec3 a) { return dot(a, a); }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(Vec3 a, Vec3 fallback = {0, 0, 0}) {
    float l = length(a);
    return l > 1e-20f ? a * (1.0f / l) : fallback;
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline Vec3 vmin(Vec3 a, Vec3 b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline Vec3 vmax(Vec3 a, Vec3 b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}
inline bool isFinite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
};
inline Vec4 operator+(Vec4 a, Vec4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline Vec4 operator*(Vec4 a, float s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // m[column * 4 + row]
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }

    static Mat4 translation(Vec3 t) {
        Mat4 r;
        r.m[12] = t.x, r.m[13] = t.y, r.m[14] = t.z;
        return r;
    }
    static Mat4 scale(Vec3 s) {
        Mat4 r;
        r.m[0] = s.x, r.m[5] = s.y, r.m[10] = s.z;
        return r;
    }
    static Mat4 rotationZ(float a) {
        Mat4 r;
        float c = std::cos(a), s = std::sin(a);
        r.m[0] = c, r.m[1] = s, r.m[4] = -s, r.m[5] = c;
        return r;
    }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i < 4; ++i) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.at(i, k) * b.at(k, c);
            r.at(i, c) = s;
        }
    return r;
}
inline Vec4 operator*(const Mat4& a, Vec4 v) {
    return {a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w,
            a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
            a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w,
            a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w};
}
inline Vec3 transformPoint(const Mat4& a, Vec3 p) {
    Vec4 r = a * Vec4{p.x, p.y, p.z, 1};
    return {r.x, r.y, r.z};
}
inline Vec3 transformVector(const Mat4& a, Vec3 p) {
    Vec4 r = a * Vec4{p.x, p.y, p.z, 0};
    return {r.x, r.y, r.z};
}

// Columns of the cofactor matrix of the upper 3x3. Transforms normals correctly under
// non-uniform scale and mirroring; the result needs normalising.
struct NormalMatrix {
    Vec3 c0, c1, c2;
    float determinant;
};
inline NormalMatrix normalMatrix(const Mat4& a) {
    Vec3 x{a.m[0], a.m[1], a.m[2]}, y{a.m[4], a.m[5], a.m[6]}, z{a.m[8], a.m[9], a.m[10]};
    NormalMatrix n{cross(y, z), cross(z, x), cross(x, y), 0};
    n.determinant = dot(x, n.c0);
    if (n.determinant < 0) n.c0 = -n.c0, n.c1 = -n.c1, n.c2 = -n.c2;
    return n;
}
inline Vec3 operator*(const NormalMatrix& n, Vec3 v) { return n.c0 * v.x + n.c1 * v.y + n.c2 * v.z; }

struct Aabb {
    Vec3 min{FLT_MAX, FLT_MAX, FLT_MAX};
    Vec3 max{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    bool valid() const { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }
    void add(Vec3 p) { min = vmin(min, p), max = vmax(max, p); }
    void add(const Aabb& b) { min = vmin(min, b.min), max = vmax(max, b.max); }
    Vec3 center() const { return (min + max) * 0.5f; }
    Vec3 extent() const { return (max - min) * 0.5f; }
    bool overlaps(const Aabb& b) const {
        return min.x <= b.max.x && max.x >= b.min.x && min.y <= b.max.y && max.y >= b.min.y &&
               min.z <= b.max.z && max.z >= b.min.z;
    }
    bool holds(const Aabb& b) const {  // all of it
        return min.x <= b.min.x && max.x >= b.max.x && min.y <= b.min.y && max.y >= b.max.y && min.z <= b.min.z && max.z >= b.max.z;
    }
};
inline Aabb transformAabb(const Mat4& a, const Aabb& b) {
    if (!b.valid()) return b;
    Vec3 c = transformPoint(a, b.center()), e = b.extent(), r;
    for (int i = 0; i < 3; ++i)
        r[i] = std::fabs(a.at(i, 0)) * e.x + std::fabs(a.at(i, 1)) * e.y + std::fabs(a.at(i, 2)) * e.z;
    Aabb out;
    out.min = c - r, out.max = c + r;
    return out;
}

// Infinite far plane, reversed depth. Camera looks down -Z in view space.
inline Mat4 perspectiveReversedInfinite(float fovY, float aspect, float nearZ) {
    float f = 1.0f / std::tan(fovY * 0.5f);
    Mat4 r;
    for (float& v : r.m) v = 0;
    r.m[0] = f / aspect, r.m[5] = f, r.m[11] = -1, r.m[14] = nearZ;
    return r;
}
inline Vec3 forwardFromAngles(float yaw, float pitch) {
    return {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
}
inline Vec3 rightFromYaw(float yaw) { return {std::sin(yaw), -std::cos(yaw), 0}; }
inline Mat4 viewFromAngles(Vec3 eye, float yaw, float pitch) {
    Vec3 f = forwardFromAngles(yaw, pitch), r = rightFromYaw(yaw), u = cross(r, f);
    Mat4 v;
    v.m[0] = r.x, v.m[4] = r.y, v.m[8] = r.z, v.m[12] = -dot(r, eye);
    v.m[1] = u.x, v.m[5] = u.y, v.m[9] = u.z, v.m[13] = -dot(u, eye);
    v.m[2] = -f.x, v.m[6] = -f.y, v.m[10] = -f.z, v.m[14] = dot(f, eye);
    return v;
}

// Five planes: there is no far plane. dot(n, p) + d >= 0 is inside.
struct Frustum {
    Vec4 planes[5];
    static Frustum fromViewProjection(const Mat4& vp) {
        auto row = [&](int i) { return Vec4{vp.at(i, 0), vp.at(i, 1), vp.at(i, 2), vp.at(i, 3)}; };
        Vec4 x = row(0), y = row(1), z = row(2), w = row(3);
        return {{w + x, w + x * -1.0f, w + y, w + y * -1.0f, w + z * -1.0f}};
    }
    bool intersects(const Aabb& b) const {
        for (const Vec4& p : planes) {
            Vec3 v{p.x >= 0 ? b.max.x : b.min.x, p.y >= 0 ? b.max.y : b.min.y,
                   p.z >= 0 ? b.max.z : b.min.z};
            if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0) return false;
        }
        return true;
    }
};

inline float srgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
inline float linearToSrgb(float c) {
    c = clampf(c, 0, 1);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

}  // namespace rage
