#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

constexpr float PI = 3.14159265358979323846f;
constexpr float TWO_PI = 6.28318530717958647692f;
constexpr float HALF_PI = 1.57079632679489661923f;

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    Vec2 operator-() const { return {-x, -y}; }
};

inline Vec2 operator*(float s, const Vec2& v) { return {v.x * s, v.y * s}; }

inline float dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }
inline float cross2(const Vec2& a, const Vec2& b) { return a.x * b.y - a.y * b.x; }
inline float lenSq(const Vec2& v) { return v.x * v.x + v.y * v.y; }
inline float len(const Vec2& v) { return std::sqrt(lenSq(v)); }
inline float dist(const Vec2& a, const Vec2& b) { return len(a - b); }
inline float distSq(const Vec2& a, const Vec2& b) { return lenSq(a - b); }

inline Vec2 normalize(const Vec2& v) {
    float l = len(v);
    return (l > 1e-6f) ? Vec2(v.x / l, v.y / l) : Vec2(1.0f, 0.0f);
}

inline Vec2 normalizeSafe(const Vec2& v) {
    float l = len(v);
    return (l > 1e-6f) ? Vec2(v.x / l, v.y / l) : Vec2(0.0f, 0.0f);
}

inline Vec2 perp(const Vec2& v) { return {-v.y, v.x}; }
inline Vec2 fromAngle(float a) { return {std::cos(a), std::sin(a)}; }
inline float toAngle(const Vec2& v) { return std::atan2(v.y, v.x); }

inline Vec2 rotate(const Vec2& v, float a) {
    float c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline Vec2 lerp(const Vec2& a, const Vec2& b, float t) { return a + (b - a) * t; }

inline float smoothstep(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float easeOutCubic(float t) { float f = 1.0f - clampf(t, 0.0f, 1.0f); return 1.0f - f * f * f; }
inline float easeOutQuint(float t) { float f = 1.0f - clampf(t, 0.0f, 1.0f); return 1.0f - f * f * f * f * f; }
inline float easeInOutQuad(float t) {
    t = clampf(t, 0.0f, 1.0f);
    return t < 0.5f ? 2.0f * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 2.0f) * 0.5f;
}

inline float wrapAngle(float a) {
    while (a > PI) a -= TWO_PI;
    while (a < -PI) a += TWO_PI;
    return a;
}

inline float angleDiff(float from, float to) {
    return wrapAngle(to - from);
}

inline float lerpAngle(float from, float to, float t) {
    return wrapAngle(from + angleDiff(from, to) * t);
}

struct Color {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
    Color() = default;
    Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
    Color mulRGB(float s) const { return {r * s, g * s, b * s, a}; }
    Color withA(float a_) const { return {r, g, b, a_}; }
};

inline Color lerpColor(const Color& a, const Color& b, float t) {
    return {lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t), lerpf(a.a, b.a, t)};
}

// Fast deterministic-quality PRNG (SplitMix32 / XorShift32)
struct RNG {
    uint32_t state = 0xA341316Cu;
    void seed(uint32_t s) { state = s ? s : 0xA341316Cu; }
    uint32_t nextU32() {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }
    float next01() { return (nextU32() & 0x00FFFFFFu) / 16777216.0f; }
    float range(float lo, float hi) { return lo + (hi - lo) * next01(); }
    int rangeInt(int lo, int hi) { return lo + (int)(nextU32() % (uint32_t)(hi - lo + 1)); }
    Vec2 unitCircle() {
        float a = range(0.0f, TWO_PI);
        return {std::cos(a), std::sin(a)};
    }
    Vec2 inDisk(float radius) {
        float a = range(0.0f, TWO_PI);
        float r = std::sqrt(next01()) * radius;
        return {std::cos(a) * r, std::sin(a) * r};
    }
};

// Distance from point P to line segment AB
inline float distPointSegment(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = b - a;
    float l2 = lenSq(ab);
    if (l2 < 1e-6f) return dist(p, a);
    float t = clampf(dot(p - a, ab) / l2, 0.0f, 1.0f);
    return dist(p, a + ab * t);
}

// Check if a circle (targetPos, targetR) overlaps a slash arc centered at origin
inline bool hitArcCircle(const Vec2& origin, float aimAngle, float halfArc, float maxRange,
                         const Vec2& targetPos, float targetR) {
    Vec2 d = targetPos - origin;
    float distCenter = len(d);
    if (distCenter > maxRange + targetR) return false;
    if (distCenter <= targetR * 1.15f) return true; // Point-blank always connects
    float angToTarget = toAngle(d);
    float angularMargin = std::asin(clampf(targetR / distCenter, 0.0f, 1.0f));
    return std::fabs(angleDiff(aimAngle, angToTarget)) <= (halfArc + angularMargin);
}
