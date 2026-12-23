// =============================================================================
// MeshBuilder.cpp —— 程序化网格生成实现
// =============================================================================
#include "MeshBuilder.h"

#include <cmath>

namespace lantern {
namespace {

void AddTriangle(ProceduralMesh& mesh, uint32_t a, uint32_t b, uint32_t c) {
    mesh.indices.push_back(a);
    mesh.indices.push_back(b);
    mesh.indices.push_back(c);
}

uint32_t AddVertex(ProceduralMesh& mesh, const Vec3& p, const Vec3& n, const Vec3& c,
                   const Vec2& sway) {
    MeshVertex v;
    v.position = p;
    v.normal = Normalize(n);
    v.color = c;
    v.sway = sway;
    mesh.vertices.push_back(v);
    return static_cast<uint32_t>(mesh.vertices.size() - 1);
}

} // namespace

ProceduralMesh BuildUnitBox() {
    ProceduralMesh mesh;
    mesh.name = "unit_box";
    // 六个面各自独立顶点，保证法线硬边
    struct Face {
        Vec3 normal;
        Vec3 corners[4];
    };
    const Face faces[6] = {
        {Vec3(1, 0, 0),  {Vec3(0.5f, -0.5f, -0.5f), Vec3(0.5f, -0.5f, 0.5f),
                          Vec3(0.5f, 0.5f, 0.5f), Vec3(0.5f, 0.5f, -0.5f)}},
        {Vec3(-1, 0, 0), {Vec3(-0.5f, -0.5f, 0.5f), Vec3(-0.5f, -0.5f, -0.5f),
                          Vec3(-0.5f, 0.5f, -0.5f), Vec3(-0.5f, 0.5f, 0.5f)}},
        {Vec3(0, 1, 0),  {Vec3(-0.5f, 0.5f, 0.5f), Vec3(0.5f, 0.5f, 0.5f),
                          Vec3(0.5f, 0.5f, -0.5f), Vec3(-0.5f, 0.5f, -0.5f)}},
        {Vec3(0, -1, 0), {Vec3(-0.5f, -0.5f, -0.5f), Vec3(0.5f, -0.5f, -0.5f),
                          Vec3(0.5f, -0.5f, 0.5f), Vec3(-0.5f, -0.5f, 0.5f)}},
        {Vec3(0, 0, 1),  {Vec3(-0.5f, -0.5f, 0.5f), Vec3(0.5f, -0.5f, 0.5f),
                          Vec3(0.5f, 0.5f, 0.5f), Vec3(-0.5f, 0.5f, 0.5f)}},
        {Vec3(0, 0, -1), {Vec3(0.5f, -0.5f, -0.5f), Vec3(-0.5f, -0.5f, -0.5f),
                          Vec3(-0.5f, 0.5f, -0.5f), Vec3(0.5f, 0.5f, -0.5f)}},
    };
    for (const auto& f : faces) {
        const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
        for (int i = 0; i < 4; ++i) {
            AddVertex(mesh, f.corners[i], f.normal, Vec3(1, 1, 1), Vec2(0, 0));
        }
        AddTriangle(mesh, base + 0, base + 1, base + 2);
        AddTriangle(mesh, base + 0, base + 2, base + 3);
    }
    return mesh;
}

ProceduralMesh BuildSphere(float radius, int slices, int stacks, const Vec3& color,
                           float swayWeight) {
    ProceduralMesh mesh;
    mesh.name = "sphere";
    slices = std::max(slices, 3);
    stacks = std::max(stacks, 2);
    for (int st = 0; st <= stacks; ++st) {
        const float v = static_cast<float>(st) / static_cast<float>(stacks);
        const float phi = v * kPi;  // 0..pi
        const float y = std::cos(phi);
        const float r = std::sin(phi);
        for (int sl = 0; sl <= slices; ++sl) {
            const float u = static_cast<float>(sl) / static_cast<float>(slices);
            const float theta = u * 2.0f * kPi;
            const Vec3 n(r * std::cos(theta), y, r * std::sin(theta));
            AddVertex(mesh, n * radius, n, color, Vec2(swayWeight, 0.0f));
        }
    }
    const int row = slices + 1;
    for (int st = 0; st < stacks; ++st) {
        for (int sl = 0; sl < slices; ++sl) {
            const uint32_t a = static_cast<uint32_t>(st * row + sl);
            const uint32_t b = static_cast<uint32_t>(a + row);
            AddTriangle(mesh, a, b, a + 1);
            AddTriangle(mesh, a + 1, b, b + 1);
        }
    }
    return mesh;
}

ProceduralMesh BuildInvertedCone(float bottomRadius, float topRadius, float height,
                                 int slices, const Vec3& color, float swayWeight) {
    ProceduralMesh mesh;
    mesh.name = "inverted_cone";
    slices = std::max(slices, 3);

    // 侧面：法线 = normalize(h*cos, bottomRadius - topRadius, h*sin)
    for (int i = 0; i <= slices; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(slices);
        const float theta = t * 2.0f * kPi;
        const float c = std::cos(theta);
        const float s = std::sin(theta);
        const Vec3 n(height * c, bottomRadius - topRadius, height * s);
        AddVertex(mesh, Vec3(bottomRadius * c, 0.0f, bottomRadius * s), n, color,
                  Vec2(swayWeight * 0.4f, 0.0f));
        AddVertex(mesh, Vec3(topRadius * c, height, topRadius * s), n, color,
                  Vec2(swayWeight, 0.0f));
    }
    for (int i = 0; i < slices; ++i) {
        const uint32_t a = static_cast<uint32_t>(i * 2);
        // 侧面按"底_i → 底_{i+1} → 顶_{i+1} / 底_i → 顶_{i+1} → 顶_i"绕序，
        // 与 BuildUnitBox 的侧面一致，正面朝外（否则 D3D 背面剔除会把岛体侧面剔掉）。
        AddTriangle(mesh, a, a + 2, a + 3);
        AddTriangle(mesh, a, a + 3, a + 1);
    }

    // 顶盖
    const uint32_t topCenter = AddVertex(mesh, Vec3(0, height, 0), Vec3(0, 1, 0), color,
                                         Vec2(swayWeight, 0.0f));
    const uint32_t topRing = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= slices; ++i) {
        const float theta = static_cast<float>(i) / static_cast<float>(slices) * 2.0f * kPi;
        AddVertex(mesh, Vec3(topRadius * std::cos(theta), height, topRadius * std::sin(theta)),
                  Vec3(0, 1, 0), color, Vec2(swayWeight, 0.0f));
    }
    for (int i = 0; i < slices; ++i) {
        AddTriangle(mesh, topCenter, topRing + i, topRing + i + 1);
    }

    // 底盖
    const uint32_t bottomCenter = AddVertex(mesh, Vec3(0, 0, 0), Vec3(0, -1, 0), color,
                                            Vec2(swayWeight * 0.4f, 0.0f));
    const uint32_t bottomRing = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= slices; ++i) {
        const float theta = static_cast<float>(i) / static_cast<float>(slices) * 2.0f * kPi;
        AddVertex(mesh,
                  Vec3(bottomRadius * std::cos(theta), 0.0f, bottomRadius * std::sin(theta)),
                  Vec3(0, -1, 0), color, Vec2(swayWeight * 0.4f, 0.0f));
    }
    for (int i = 0; i < slices; ++i) {
        AddTriangle(mesh, bottomCenter, bottomRing + i + 1, bottomRing + i);
    }
    return mesh;
}

ProceduralMesh BuildTorus(float majorRadius, float minorRadius, int majorSegments,
                          int minorSegments, const Vec3& color, float swayWeight) {
    ProceduralMesh mesh;
    mesh.name = "torus";
    majorSegments = std::max(majorSegments, 3);
    minorSegments = std::max(minorSegments, 3);
    for (int i = 0; i <= majorSegments; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(majorSegments) * 2.0f * kPi;
        const float cu = std::cos(u);
        const float su = std::sin(u);
        for (int j = 0; j <= minorSegments; ++j) {
            const float v = static_cast<float>(j) / static_cast<float>(minorSegments) * 2.0f * kPi;
            const float cv = std::cos(v);
            const float sv = std::sin(v);
            const Vec3 n(cv * cu, sv, cv * su);
            const Vec3 p((majorRadius + minorRadius * cv) * cu,
                         minorRadius * sv,
                         (majorRadius + minorRadius * cv) * su);
            AddVertex(mesh, p, n, color, Vec2(swayWeight, 0.0f));
        }
    }
    const int row = minorSegments + 1;
    for (int i = 0; i < majorSegments; ++i) {
        for (int j = 0; j < minorSegments; ++j) {
            const uint32_t a = static_cast<uint32_t>(i * row + j);
            const uint32_t b = static_cast<uint32_t>(a + row);
            AddTriangle(mesh, a, b, a + 1);
            AddTriangle(mesh, a + 1, b, b + 1);
        }
    }
    return mesh;
}

ProceduralMesh BuildRibbon(float topWidth, float bottomWidth, float length, int segments,
                           const Vec3& color) {
    ProceduralMesh mesh;
    mesh.name = "ribbon";
    segments = std::max(segments, 2);
    for (int i = 0; i <= segments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segments);
        const float width = Lerp(topWidth, bottomWidth, t) * 0.5f;
        // 向下垂 + 向后飘 + 轻微横向甩动
        const Vec3 center(0.10f * std::sin(t * 2.2f), -length * t, -0.28f * t * t);
        const float swayWeight = t;  // 顶端固定，尾端摆动最大
        AddVertex(mesh, center + Vec3(-width, 0, 0), Vec3(1, 0, 0), color,
                  Vec2(swayWeight, t * 3.0f));
        AddVertex(mesh, center + Vec3(width, 0, 0), Vec3(1, 0, 0), color,
                  Vec2(swayWeight, t * 3.0f));
    }
    for (int i = 0; i < segments; ++i) {
        const uint32_t a = static_cast<uint32_t>(i * 2);
        AddTriangle(mesh, a, a + 1, a + 2);
        AddTriangle(mesh, a + 1, a + 3, a + 2);
    }
    return mesh;
}

CharacterModel BuildLanternBearer() {
    // v0.3.0（P2）：保留零骨骼 + 顶点摆动的程序化提灯者，只升级造型与发光
    //   · 斗篷更细长、分段更密，剪影更接近"提灯"而不是"圆锥"
    //   · 灯芯球抬高并加大自发光，配合着色器里的呼吸脉动
    //   · 光环加粗、倾斜角更小，绕 Y 缓慢自转由渲染层传入的时间驱动
    //   · 飘带加长加宽、相位错开，双频摆动在顶点着色器里完成
    // 四个零件与名字保持不变（tests/test_geometry.cpp 与判定包围盒都依赖它们）。
    CharacterModel model;

    const Vec3 cloakColor(0.13f, 0.16f, 0.21f);
    const Vec3 lampColor(1.00f, 0.82f, 0.46f);
    const Vec3 ringColor(0.95f, 0.70f, 0.30f);
    const Vec3 ribbonColor(0.88f, 0.64f, 0.44f);

    // 倒锥身体：下窄上宽，像一盏罩住灯芯的斗篷
    {
        CharacterPart part;
        part.name = "body_cone";
        part.mesh = BuildInvertedCone(0.10f, 0.40f, 1.12f, 48, cloakColor, 0.10f);
        part.localTransform = Mat4::Translation(Vec3(0.0f, 0.08f, 0.0f));
        part.tint = cloakColor;
        part.emissive = 0.02f;
        model.parts.push_back(std::move(part));
    }
    // 球体头部 / 灯芯：自发光 0.65 是基准值，渲染层再乘时间脉动
    {
        CharacterPart part;
        part.name = "head_sphere";
        part.mesh = BuildSphere(0.32f, 40, 24, lampColor, 0.06f);
        part.localTransform = Mat4::Translation(Vec3(0.0f, 1.46f, 0.0f));
        part.tint = lampColor;
        part.emissive = 0.65f;
        model.parts.push_back(std::move(part));
    }
    // 环：腰间的悬浮光环，轻微倾斜（绕 Y 自转由渲染层驱动）
    {
        CharacterPart part;
        part.name = "ring";
        part.mesh = BuildTorus(0.54f, 0.035f, 64, 12, ringColor, 0.40f);
        part.localTransform = Mat4::RotationZ(Deg2Rad(6.0f)) *
                              Mat4::Translation(Vec3(0.0f, 1.04f, 0.0f));
        part.tint = ringColor;
        part.emissive = 0.45f;
        model.parts.push_back(std::move(part));
    }
    // 飘带：从光环后方垂下的带子，顶端固定、尾端摆动最大
    {
        CharacterPart part;
        part.name = "ribbon";
        part.mesh = BuildRibbon(0.09f, 0.20f, 1.10f, 16, ribbonColor);
        part.localTransform = Mat4::Translation(Vec3(0.0f, 1.02f, -0.44f));
        part.tint = ribbonColor;
        part.emissive = 0.05f;
        model.parts.push_back(std::move(part));
    }
    return model;
}

void AppendMesh(ProceduralMesh& dst, const ProceduralMesh& src, const Mat4& transform,
                const Vec3* colorOverride) {
    const uint32_t base = static_cast<uint32_t>(dst.vertices.size());
    dst.vertices.reserve(dst.vertices.size() + src.vertices.size());
    for (const MeshVertex& v : src.vertices) {
        MeshVertex out = v;
        out.position = transform.TransformPoint(v.position);
        out.normal = Normalize(transform.TransformVector(v.normal));
        if (colorOverride != nullptr) out.color = *colorOverride;
        dst.vertices.push_back(out);
    }
    dst.indices.reserve(dst.indices.size() + src.indices.size());
    for (uint32_t index : src.indices) {
        dst.indices.push_back(base + index);
    }
}

} // namespace lantern
