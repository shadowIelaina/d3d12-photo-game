#pragma once
// =============================================================================
// MeshBuilder.h —— 程序化网格生成（纯逻辑，无渲染依赖）
// 「提灯者」零骨骼：球体 + 倒锥 + 环 + 飘带，全部在 CPU 端生成顶点。
// 顶点里的 sway 分量交给顶点着色器做轻微摆动：
//   sway.x = 摆动权重（飘带尖最高），sway.y = 相位偏移
// =============================================================================
#include <cstdint>
#include <string>
#include <vector>

#include "LanternMath.h"

namespace lantern {

// 顶点布局必须与 render/shaders 中的 INPUT_LAYOUT 完全一致
struct MeshVertex {
    Vec3 position;
    Vec3 normal;
    Vec3 color;
    Vec2 sway;
};

struct ProceduralMesh {
    std::string name;
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;

    bool Empty() const { return vertices.empty() || indices.empty(); }
};

// 角色模型由若干"零件"组成，每个零件带自己的局部变换
struct CharacterPart {
    std::string name;
    ProceduralMesh mesh;
    Mat4 localTransform = Mat4::Identity();
    Vec3 tint{1.0f, 1.0f, 1.0f};
    float emissive = 0.0f;  // 自发光强度（灯的暖光）
};

struct CharacterModel {
    std::vector<CharacterPart> parts;
};

// 单位立方体（-0.5..0.5），灰盒地标用世界矩阵缩放
ProceduralMesh BuildUnitBox();
// 球体
ProceduralMesh BuildSphere(float radius, int slices, int stacks, const Vec3& color,
                           float swayWeight);
// 倒锥：底面半径 bottomRadius，顶面半径 topRadius（> bottomRadius 才是倒锥），
// 底面在 y=0，顶面在 y=height
ProceduralMesh BuildInvertedCone(float bottomRadius, float topRadius, float height,
                                 int slices, const Vec3& color, float swayWeight);
// 圆环（XZ 平面，轴线为 Y）
ProceduralMesh BuildTorus(float majorRadius, float minorRadius, int majorSegments,
                          int minorSegments, const Vec3& color, float swayWeight);
// 飘带：从 y=0 向下垂的一段带子，尾端向右后方飘
ProceduralMesh BuildRibbon(float topWidth, float bottomWidth, float length, int segments,
                           const Vec3& color);

// 组装「提灯者」：返回 4 个零件（body_cone / head_sphere / ring / ribbon）
CharacterModel BuildLanternBearer();

// 把 src 变换后追加进 dst（用于把多个灰盒方块合并成一次 draw）
// 注意：只适合旋转/平移/轴对齐缩放的组合，法线按线性变换后归一化。
void AppendMesh(ProceduralMesh& dst, const ProceduralMesh& src, const Mat4& transform,
                const Vec3* colorOverride = nullptr);

} // namespace lantern
