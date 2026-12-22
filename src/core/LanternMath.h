#pragma once
// =============================================================================
// LanternMath.h —— 纯逻辑数学库（不要命名为 Math.h）
// 设计约束：
//   1. 不依赖 DirectXMath / d3d12 / windows.h，可在 Linux 下用 g++ 编译测试；
//   2. 行主序存储 + 行向量约定（v' = v * M），与 HLSL 的 row_major 一致，
//      上传 GPU 时不需要转置；
//   3. 只实现玩法需要的最小子集，避免过度设计。
// =============================================================================
// 命名注意：本文件不能叫 Math.h。
// Windows 文件系统大小写不敏感，MSVC 的 <cmath> 内部会 #include <math.h>；
// 而 CMake 把 src/core 加进了 include 路径（/I），一个叫 Math.h 的项目头
// 会抢先命中 CRT 的 math.h，导致标准库在 algorithm/cmath 内部炸出一堆
// C2988 / C2065(_Pocma) / C3646(_NODISCARD) 之类的莫名错误。
#include <algorithm>
#include <cmath>

namespace lantern {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kEpsilon = 1e-6f;

inline float Deg2Rad(float deg) { return deg * (kPi / 180.0f); }
inline float Rad2Deg(float rad) { return rad * (180.0f / kPi); }
inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
inline float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
// 帧率无关的指数平滑：k 越大越"追得紧"
inline float ExpSmoothFactor(float k, float dt) { return 1.0f - std::exp(-k * dt); }
// 把角度差归一化到 [-pi, pi]，用于方位角/朝向插值
inline float WrapAngle(float rad) {
    while (rad > kPi) rad -= 2.0f * kPi;
    while (rad < -kPi) rad += 2.0f * kPi;
    return rad;
}

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& o) const { return Vec2(x + o.x, y + o.y); }
    Vec2 operator-(const Vec2& o) const { return Vec2(x - o.x, y - o.y); }
    Vec2 operator*(float s) const { return Vec2(x * s, y * s); }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    float Length() const { return std::sqrt(x * x + y * y); }
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3& o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator-() const { return Vec3(-x, -y, -z); }
    Vec3 operator*(float s) const { return Vec3(x * s, y * s, z * s); }
    Vec3 operator/(float s) const { return Vec3(x / s, y / s, z / s); }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

    float LengthSq() const { return x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSq()); }
    Vec2 XZ() const { return Vec2(x, z); }
};

inline Vec3 operator*(float s, const Vec3& v) { return v * s; }
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return Vec3(a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x);
}
// 以最多 maxDelta 的长度把 current 推向 target（加速度积分用）
inline Vec3 MoveTowards(const Vec3& current, const Vec3& target, float maxDelta) {
    const Vec3 delta = target - current;
    const float len = delta.Length();
    if (len <= maxDelta || len < 1e-6f) return target;
    return current + delta * (maxDelta / len);
}

inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    return a + (b - a) * t;
}
inline Vec3 Normalize(const Vec3& v) {
    const float len = v.Length();
    return len > kEpsilon ? v / len : Vec3(0.0f, 0.0f, 0.0f);
}
inline Vec3 MinVec(const Vec3& a, const Vec3& b) {
    return Vec3(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
}
inline Vec3 MaxVec(const Vec3& a, const Vec3& b) {
    return Vec3(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));
}

// 由偏航/俯仰得到朝向（左手系：X 右、Y 上、Z 前；yaw 绕 Y，pitch 抬头为正）
inline Vec3 ForwardFromYawPitch(float yaw, float pitch) {
    const float cp = std::cos(pitch);
    return Vec3(std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp);
}
inline Vec3 RightFromYaw(float yaw) {
    return Vec3(std::cos(yaw), 0.0f, -std::sin(yaw));
}
// 水平面上的方向 -> yaw
inline float YawFromDirection(const Vec3& dir) { return std::atan2(dir.x, dir.z); }

// -----------------------------------------------------------------------------
// Mat4：行主序 m[row * 4 + col]，行向量约定
// 组合顺序：world * view * proj（先缩放/旋转/平移，再观察，再投影）
// -----------------------------------------------------------------------------
struct Mat4 {
    float m[16] = {1, 0, 0, 0,
                   0, 1, 0, 0,
                   0, 0, 1, 0,
                   0, 0, 0, 1};

    static Mat4 Identity() { return Mat4(); }

    static Mat4 Translation(const Vec3& t) {
        Mat4 r;
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }
    static Mat4 Scale(const Vec3& s) {
        Mat4 r;
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        return r;
    }
    static Mat4 RotationX(float rad) {
        Mat4 r;
        const float c = std::cos(rad), s = std::sin(rad);
        r.m[5] = c;  r.m[6] = s;
        r.m[9] = -s; r.m[10] = c;
        return r;
    }
    static Mat4 RotationY(float rad) {
        Mat4 r;
        const float c = std::cos(rad), s = std::sin(rad);
        r.m[0] = c;  r.m[2] = -s;
        r.m[8] = s;  r.m[10] = c;
        return r;
    }
    static Mat4 RotationZ(float rad) {
        Mat4 r;
        const float c = std::cos(rad), s = std::sin(rad);
        r.m[0] = c;  r.m[1] = s;
        r.m[4] = -s; r.m[5] = c;
        return r;
    }

    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += m[i * 4 + k] * o.m[k * 4 + j];
                r.m[i * 4 + j] = sum;
            }
        }
        return r;
    }

    // 变换点（w = 1，忽略透视除法）
    Vec3 TransformPoint(const Vec3& p) const {
        return Vec3(p.x * m[0] + p.y * m[4] + p.z * m[8] + m[12],
                    p.x * m[1] + p.y * m[5] + p.z * m[9] + m[13],
                    p.x * m[2] + p.y * m[6] + p.z * m[10] + m[14]);
    }
    Vec3 TransformVector(const Vec3& v) const {
        return Vec3(v.x * m[0] + v.y * m[4] + v.z * m[8],
                    v.x * m[1] + v.y * m[5] + v.z * m[9],
                    v.x * m[2] + v.y * m[6] + v.z * m[10]);
    }
};

// 观察矩阵基（左手系，看向 +Z）
// 注意存储约定：着色器里是 row_major + mul(float4(pos,1), M)，即
//   result_j = Dot(pos, M 的第 j 列)，
// 所以这里必须把 r/u/f 三个基向量写成"列"，否则 yaw≠0 时整幅画面会镜像、
// 深度反号（几何全被裁掉 = 黑屏），枢轴也投影不到中心。
inline Mat4 ViewFromBasis(const Vec3& eye, const Vec3& r, const Vec3& u, const Vec3& f) {
    Mat4 m;
    m.m[0] = r.x;  m.m[1] = u.x;  m.m[2] = f.x;   m.m[3] = 0.0f;
    m.m[4] = r.y;  m.m[5] = u.y;  m.m[6] = f.y;   m.m[7] = 0.0f;
    m.m[8] = r.z;  m.m[9] = u.z;  m.m[10] = f.z;  m.m[11] = 0.0f;
    m.m[12] = -Dot(eye, r);
    m.m[13] = -Dot(eye, u);
    m.m[14] = -Dot(eye, f);
    m.m[15] = 1.0f;
    return m;
}

// 观察矩阵（左手系，看向 +Z）
inline Mat4 LookToLH(const Vec3& eye, const Vec3& forward, const Vec3& upHint) {
    const Vec3 f = Normalize(forward);
    Vec3 r = Normalize(Cross(upHint, f));
    if (r.LengthSq() < kEpsilon) r = Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 u = Cross(f, r);
    return ViewFromBasis(eye, r, u, f);
}

// 看向某点（轨道相机用：枢轴必然落在画面中心）
inline Mat4 LookAtLH(const Vec3& eye, const Vec3& target, const Vec3& upHint) {
    return LookToLH(eye, target - eye, upHint);
}

// 透视投影（左手系，NDC 深度 [0,1]，与 D3D 一致）
inline Mat4 PerspectiveLH(float fovYRad, float aspect, float nearZ, float farZ) {
    const float h = 1.0f / std::tan(fovYRad * 0.5f);
    const float w = h / (aspect > kEpsilon ? aspect : 1.0f);
    const float range = farZ - nearZ;
    Mat4 m;
    m.m[0] = w;
    m.m[5] = h;
    m.m[10] = farZ / range;
    m.m[11] = 1.0f;
    m.m[14] = -nearZ * farZ / range;
    m.m[15] = 0.0f;
    return m;
}

// 候选相机：把位置/朝向/视场角打包，渲染与判定共用
struct CameraState {
    Vec3 position{0.0f, 1.6f, -4.0f};
    float yaw = 0.0f;    // 弧度
    float pitch = 0.0f;  // 弧度，抬头为正
    float fovY = 60.0f;  // 垂直视场角（度）
    // 轨道相机：直接看向枢轴点（LookAt），保证枢轴落在画面正中心；
    // 自由相机（拍照 / 调试视角）不用 lookAt，仍按 yaw/pitch 朝向。
    bool lookAtValid = false;
    Vec3 lookAt{0.0f, 0.0f, 0.0f};
    // 旋转震屏：绕"相机→视点"这根轴滚转，枢轴在轴上所以投影坐标不变
    float rollDeg = 0.0f;

    Vec3 Forward() const {
        if (lookAtValid) {
            const Vec3 d = lookAt - position;
            if (d.LengthSq() > kEpsilon) return Normalize(d);
        }
        return ForwardFromYawPitch(yaw, pitch);
    }
    Mat4 ViewMatrix() const {
        const Vec3 f = Forward();
        Vec3 r = Normalize(Cross(Vec3(0.0f, 1.0f, 0.0f), f));
        if (r.LengthSq() < kEpsilon) r = Vec3(1.0f, 0.0f, 0.0f);
        Vec3 u = Cross(f, r);
        if (std::fabs(rollDeg) > 1e-4f) {
            const float a = Deg2Rad(rollDeg);
            const float c = std::cos(a), s = std::sin(a);
            const Vec3 u2 = u * c - r * s;  // Cross(f, u) == -r
            r = r * c + u * s;
            u = u2;
        }
        return ViewFromBasis(position, r, u, f);
    }
    Mat4 ProjMatrix(float aspect, float nearZ, float farZ) const {
        return PerspectiveLH(Deg2Rad(fovY), aspect, nearZ, farZ);
    }
};

// 轴对齐包围盒
struct Aabb {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};

    Aabb() = default;
    Aabb(const Vec3& mn, const Vec3& mx) : min(mn), max(mx) {}

    static Aabb FromCenterExtents(const Vec3& c, const Vec3& e) {
        return Aabb(c - e, c + e);
    }
    Vec3 Center() const { return (min + max) * 0.5f; }
    Vec3 Extents() const { return (max - min) * 0.5f; }
    Vec3 ClosestPoint(const Vec3& p) const {
        return Vec3(Clamp(p.x, min.x, max.x),
                    Clamp(p.y, min.y, max.y),
                    Clamp(p.z, min.z, max.z));
    }
    bool Contains(const Vec3& p) const {
        return p.x >= min.x && p.x <= max.x &&
               p.y >= min.y && p.y <= max.y &&
               p.z >= min.z && p.z <= max.z;
    }
    Aabb Expanded(float e) const {
        const Vec3 d(e, e, e);
        return Aabb(min - d, max + d);
    }

    // 射线与 AABB 求交（slab 法）。dir 不需要归一化，t 与 dir 同尺度。
    // 命中返回 true 并给出进入参数 tEnter（可能为负，表示起点在盒内）。
    bool IntersectRay(const Vec3& origin, const Vec3& dir, float tMax, float& tEnter) const {
        float t0 = 0.0f;
        float t1 = tMax;
        const float o[3] = {origin.x, origin.y, origin.z};
        const float d[3] = {dir.x, dir.y, dir.z};
        const float mn[3] = {min.x, min.y, min.z};
        const float mx[3] = {max.x, max.y, max.z};
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(d[i]) < 1e-8f) {
                if (o[i] < mn[i] || o[i] > mx[i]) return false;
                continue;
            }
            const float inv = 1.0f / d[i];
            float nearT = (mn[i] - o[i]) * inv;
            float farT = (mx[i] - o[i]) * inv;
            if (nearT > farT) std::swap(nearT, farT);
            t0 = std::max(t0, nearT);
            t1 = std::min(t1, farT);
            if (t0 > t1) return false;
        }
        tEnter = t0;
        return true;
    }
};

// 点到 AABB 的最短距离
inline float DistancePointAabb(const Vec3& p, const Aabb& box) {
    return (p - box.ClosestPoint(p)).Length();
}

} // namespace lantern
