// =============================================================================
// test_geometry.cpp —— 程序化角色模型与单位盒的完整性
// =============================================================================
#include "MeshBuilder.h"
#include "TestFramework.h"

using namespace lantern;

namespace {

bool ValidMesh(const ProceduralMesh& mesh) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;
    if (mesh.indices.size() % 3 != 0) return false;
    for (uint32_t index : mesh.indices) {
        if (index >= mesh.vertices.size()) return false;
    }
    for (const MeshVertex& v : mesh.vertices) {
        if (std::fabs(v.normal.Length() - 1.0f) > 1e-3f) return false;
        if (std::fabs(v.sway.x) > 1.001f) return false;
    }
    return true;
}

// 闭合网格的有向体积：用来检查三角形绕序是否统一朝外（香波地圆岛依赖这一点）
double SignedVolume(const ProceduralMesh& mesh) {
    double volume = 0.0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const Vec3 a = mesh.vertices[mesh.indices[i]].position;
        const Vec3 b = mesh.vertices[mesh.indices[i + 1]].position;
        const Vec3 c = mesh.vertices[mesh.indices[i + 2]].position;
        volume += static_cast<double>(Dot(a, Cross(b, c))) / 6.0;
    }
    return volume;
}

} // namespace

TEST_CASE(角色模型_由球体倒锥环飘带四个零件组成) {
    const CharacterModel model = BuildLanternBearer();
    CHECK(model.parts.size() == 4);

    const char* expected[4] = {"body_cone", "head_sphere", "ring", "ribbon"};
    int totalVertices = 0;
    int totalTriangles = 0;
    for (size_t i = 0; i < model.parts.size(); ++i) {
        const CharacterPart& part = model.parts[i];
        CHECK(part.name == expected[i]);
        CHECK(ValidMesh(part.mesh));
        totalVertices += static_cast<int>(part.mesh.vertices.size());
        totalTriangles += static_cast<int>(part.mesh.indices.size() / 3);
        std::printf("    %-12s 顶点 %4d，三角形 %4d\n", part.name.c_str(),
                    static_cast<int>(part.mesh.vertices.size()),
                    static_cast<int>(part.mesh.indices.size() / 3));
    }
    CHECK(totalVertices > 500);
    CHECK(totalTriangles > 500);
    std::printf("    合计顶点 %d，三角形 %d\n", totalVertices, totalTriangles);
}

TEST_CASE(角色模型_飘带摆动权重最大) {
    const CharacterModel model = BuildLanternBearer();
    float ribbonMax = 0.0f;
    float bodyMax = 0.0f;
    for (const CharacterPart& part : model.parts) {
        for (const MeshVertex& v : part.mesh.vertices) {
            if (part.name == "ribbon") ribbonMax = std::max(ribbonMax, v.sway.x);
            if (part.name == "body_cone") bodyMax = std::max(bodyMax, v.sway.x);
        }
    }
    CHECK_NEAR(ribbonMax, 1.0f, 1e-4);
    CHECK(bodyMax > 0.0f);
    CHECK(ribbonMax > bodyMax * 5.0f);
    std::printf("    飘带最大摆幅权重 = %.2f，身体 = %.2f\n", ribbonMax, bodyMax);
}

TEST_CASE(灰盒_单位方块拓扑正确) {
    const ProceduralMesh box = BuildUnitBox();
    CHECK(box.vertices.size() == 24);
    CHECK(box.indices.size() == 36);
    CHECK(ValidMesh(box));
    CHECK_NEAR(box.vertices[0].position.x, 0.5f, 1e-5);
}

TEST_CASE(灰盒_球体顶点都落在半径上) {
    const ProceduralMesh sphere = BuildSphere(0.34f, 24, 16, Vec3(1, 1, 1), 0.0f);
    CHECK(ValidMesh(sphere));
    for (const MeshVertex& v : sphere.vertices) {
        CHECK_NEAR(v.position.Length(), 0.34f, 1e-4);
    }
}

TEST_CASE(几何_香波地圆岛网格闭合且绕序统一) {
    // 海面以下看不到，但岛体侧面必须与顶面同向朝外，否则背面剔除会挖空岛缘。
    const float bottom = 30.0f;
    const float top = 28.95f;
    const float height = 3.0f;
    const ProceduralMesh island =
        BuildInvertedCone(bottom, top, height, 96, Vec3(1, 1, 1), 0.0f);
    CHECK(ValidMesh(island));
    CHECK(island.indices.size() == static_cast<size_t>(96 * 12));

    const double volume = SignedVolume(island);
    const double expected =
        3.141592653589793 * static_cast<double>(height) / 3.0 *
        (static_cast<double>(bottom) * bottom + static_cast<double>(bottom) * top +
         static_cast<double>(top) * top);
    // 与球体使用同一套朝向（有向体积同号），且大小符合圆台体积公式
    CHECK(volume * SignedVolume(BuildSphere(1.0f, 24, 16, Vec3(1, 1, 1), 0.0f)) > 0.0);
    CHECK(std::fabs(std::fabs(volume) - expected) < expected * 0.02);
    std::printf("    圆岛有向体积 %.1f（圆台公式 %.1f），绕序与球体一致\n", volume, expected);
}
