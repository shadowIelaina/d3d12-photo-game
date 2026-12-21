// =============================================================================
// Renderer.cpp
// =============================================================================
#if defined(_WIN32)

#include "Renderer.h"

#include <algorithm>
#include <cstring>

namespace lantern {
namespace gfx {

void Renderer::Init(GfxDevice& gfx, const SceneDefinition& scene,
                    const std::wstring& shaderPath) {
    log::Info("渲染器初始化：场景 %s，着色器 %s", scene.id.c_str(), "shaders/Scene.hlsl");
    pipeline_.Init(gfx.Device(), shaderPath);
    BuildStaticMeshes(gfx.Device(), scene);

    characterModel_ = BuildLanternBearer();
    const int count = static_cast<int>(characterModel_.parts.size());
    log::Info("程序化角色「提灯者」：%d 个零件（零骨骼）", count);
    for (int i = 0; i < count && i < kMaxCharacterParts; ++i) {
        characterMeshes_[i].Create(gfx.Device(), characterModel_.parts[i].mesh);
    }
    log::Info("渲染器初始化完成");
}

void Renderer::BuildStaticMeshes(ID3D12Device* device, const SceneDefinition& scene) {
    // 灰盒地标合并成一个网格：一次 draw 画完，减少根常量切换
    ProceduralMesh merged;
    merged.name = "greybox";
    const ProceduralMesh unitBox = BuildUnitBox();
    for (const Landmark& landmark : scene.landmarks) {
        const Vec3 size = landmark.bounds.max - landmark.bounds.min;
        const Vec3 center = landmark.bounds.Center();
        const Mat4 world = Mat4::Scale(size) * Mat4::Translation(center);
        AppendMesh(merged, unitBox, world, &landmark.color);
    }
    landmarkMesh_.Create(device, merged);

    // 定点机位光圈（地面圆环）
    ProceduralMesh ring;
    ring.name = "spot_ring";
    const ProceduralMesh torus =
        BuildTorus(std::max(scene.spot.radius - 0.06f, 0.2f), 0.035f, 96, 8,
                   Vec3(1.0f, 0.72f, 0.30f), 0.0f);
    AppendMesh(ring, torus, Mat4::Translation(scene.spot.center + Vec3(0.0f, 0.03f, 0.0f)),
               nullptr);
    ringMesh_.Create(device, ring);
    log::Info("静态网格准备完成：地标 %zu 个（已合并）、定点光圈 1 个", scene.landmarks.size());
}

void Renderer::Shutdown() {
    for (int i = 0; i < kMaxCharacterParts; ++i) characterMeshes_[i].Reset();
    landmarkMesh_.Reset();
    ringMesh_.Reset();
    pipeline_.Shutdown();
}

void Renderer::DrawObject(ID3D12GraphicsCommandList* commandList, const GpuMesh& mesh,
                          const Mat4& world, const Vec3& color, float emissive) const {
    if (!mesh.Valid()) return;

    ObjectConstants constants{};
    std::memcpy(constants.world, world.m, sizeof(constants.world));
    constants.baseColor[0] = color.x;
    constants.baseColor[1] = color.y;
    constants.baseColor[2] = color.z;
    constants.baseColor[3] = 1.0f;
    constants.params[0] = emissive;

    commandList->SetGraphicsRoot32BitConstants(1, kObjectConstantCount, &constants, 0);
    commandList->IASetVertexBuffers(0, 1, &mesh.vertexView);
    commandList->IASetIndexBuffer(&mesh.indexView);
    commandList->DrawIndexedInstanced(mesh.indexCount, 1, 0, 0, 0);
}

void Renderer::DrawScene(GfxDevice& gfx, const SessionSnapshot& snapshot,
                         const SceneDefinition& scene) {
    ID3D12GraphicsCommandList* commandList = gfx.CommandList();

    const CameraState& camera = snapshot.camera;
    const Mat4 view = camera.ViewMatrix();
    const Mat4 proj = camera.ProjMatrix(gfx.Aspect(), 0.05f, 200.0f);
    const Mat4 viewProj = view * proj;

    FrameConstants frame{};
    std::memcpy(frame.viewProj, viewProj.m, sizeof(frame.viewProj));
    frame.cameraPos[0] = camera.position.x;
    frame.cameraPos[1] = camera.position.y;
    frame.cameraPos[2] = camera.position.z;
    frame.cameraPos[3] = 1.0f;

    const Vec3 light = Normalize(scene.lightDirection);
    frame.lightDir[0] = light.x;
    frame.lightDir[1] = light.y;
    frame.lightDir[2] = light.z;
    frame.lightDir[3] = 0.0f;

    frame.time[0] = snapshot.time;
    frame.time[1] = snapshot.frozen ? 1.0f : 0.0f;

    frame.skyColor[0] = scene.skyColor.x;
    frame.skyColor[1] = scene.skyColor.y;
    frame.skyColor[2] = scene.skyColor.z;
    frame.skyColor[3] = 1.0f;

    frame.lightColor[0] = scene.lightColor.x;
    frame.lightColor[1] = scene.lightColor.y;
    frame.lightColor[2] = scene.lightColor.z;
    frame.lightColor[3] = 1.0f;

    pipeline_.Bind(commandList);
    commandList->SetGraphicsRoot32BitConstants(0, kFrameConstantCount, &frame, 0);

    // 灰盒地标（颜色已经烘焙进顶点）
    DrawObject(commandList, landmarkMesh_, Mat4::Identity(), Vec3(1.0f, 1.0f, 1.0f), 0.0f);
    // 定点机位光圈：自发光，保证在灰暗场景里清晰可见
    DrawObject(commandList, ringMesh_, Mat4::Identity(), Vec3(1.0f, 0.72f, 0.30f), 0.55f);

    // 提灯者：角色世界矩阵 = 旋转 * 平移（行向量约定：先旋转后平移）
    const Mat4 actorWorld = Mat4::RotationY(snapshot.actorYaw) *
                            Mat4::Translation(snapshot.actorPosition);
    const int count = static_cast<int>(characterModel_.parts.size());
    for (int i = 0; i < count && i < kMaxCharacterParts; ++i) {
        const CharacterPart& part = characterModel_.parts[i];
        const Mat4 world = part.localTransform * actorWorld;
        DrawObject(commandList, characterMeshes_[i], world, part.tint, part.emissive);
    }
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
