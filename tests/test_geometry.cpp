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
