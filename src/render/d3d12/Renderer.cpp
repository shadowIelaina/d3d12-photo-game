// =============================================================================
// Renderer.cpp —— pass 编排与绘制列表
// =============================================================================
#if defined(_WIN32)

#include "Renderer.h"

#include "SceneTypes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace lantern {
namespace gfx {
namespace {

// 材质名 → 地标用的材质块
UINT BlockForMaterial(const MaterialTable& materials, const std::string& name) {
    if (!name.empty()) {
        if (const Material* material = materials.Find(name)) {
            return material->blockIndex;
        }
    }
    return kSrvDefaultMaterial;
}

} // namespace

void Renderer::Init(GfxDevice& gfx, const SceneDefinition& scene, const std::wstring& shaderDir,
                    const std::string& assetsRoot, const Options& options) {
    log::Info("渲染器初始化（v0.3.2）：场景 %s，资源目录 %s，--no-assets：%s", scene.id.c_str(),
              assetsRoot.c_str(), options.skipAssets ? "开" : "关");
    toggles_.ibl = options.ibl;
    toggles_.shadow = options.shadow;
    toggles_.bloom = options.bloom;
    toggles_.fxaa = options.fxaa;

    textures_.SetRoot(assetsRoot);
    textures_.InitDefaults(gfx);  // 4 张 1×1 默认贴图，不读文件，始终创建
    materials_.Init(gfx, textures_);
    assets_.Init(gfx, textures_, materials_, assetsRoot);
    if (options.skipAssets) {
        stats_.greyboxFallback = true;
        log::Warn("--no-assets：跳过材质库 / 道具 / HDRI 读取，改用程序化灰盒跑完整帧");
    } else {
        assets_.LoadMaterialLibrary(gfx, "materials/materials.lmat");
    }

    pipeline_.Init(gfx.Device(), shaderDir);

    BuildCharacter(gfx);
    if (!options.skipAssets) BuildPropDrawItems(gfx, scene);
    BuildStaticMeshes(gfx, scene);

    shadow_.Init(gfx, scene);
    // --no-assets 时连 HDRI 也不读：IBL 走程序化夜空（compute 路径照样执行）
    SceneDefinition iblScene = scene;
    if (options.skipAssets) iblScene.environmentMap.clear();
    ibl_.Init(gfx, pipeline_, textures_, iblScene);
    post_.Init(gfx, pipeline_);

    // 显存估算（CPU 侧口径：贴图 + 网格 + IBL + 离屏目标 + 后台缓冲）
    const UINT64 iblBytes = 128ull * 128ull * 6ull * 8ull + 128ull * 128ull * 6ull * 8ull * 4ull / 3ull +
                            32ull * 32ull * 6ull * 8ull;
    const UINT64 rtBytes = static_cast<UINT64>(gfx.Width()) * gfx.Height() * (8ull + 4ull + 4ull) +
                           static_cast<UINT64>(gfx.Width() / 2) * (gfx.Height() / 2) * 8ull * 4ull / 3ull +
                           static_cast<UINT64>(kShadowMapSize) * kShadowMapSize * 4ull +
                           static_cast<UINT64>(gfx.Width()) * gfx.Height() * 4ull * kFrameCount;
    stats_.textureBytes = textures_.TotalTextureBytes();
    stats_.meshBytes = assets_.MeshBytes();
    stats_.models = assets_.LoadedModelCount();
    stats_.materials = materials_.AllocatedBlocks();
    stats_.estimatedVramBytes = stats_.textureBytes + stats_.meshBytes + iblBytes + rtBytes;
    stats_.iblProcedural = ibl_.Procedural();

    log::Info("渲染器初始化完成：模型 %u 个（%u 三角形），材质 %u 套，贴图 %llu KB，网格 %llu KB，"
              "显存估算 %llu MB；贴图校验跳过 %u 张",
              stats_.models, assets_.TotalTriangles(), stats_.materials,
              static_cast<unsigned long long>(stats_.textureBytes / 1024),
              static_cast<unsigned long long>(stats_.meshBytes / 1024),
              static_cast<unsigned long long>(stats_.estimatedVramBytes / (1024ull * 1024ull)),
              textures_.RejectedCount());
    if (stats_.greyboxFallback) {
        log::Warn("道具资产不可用：场景回退为灰盒方块（渲染管线仍然完整生效）");
    }
    initialized_ = true;
}

void Renderer::BuildCharacter(GfxDevice& gfx) {
    characterModel_ = BuildLanternBearer();
    const int count = static_cast<int>(characterModel_.parts.size());
    log::Info("程序化角色「提灯者」：%d 个零件（零骨骼，v0.3.0 造型与发光升级）", count);
    for (int i = 0; i < count && i < kMaxCharacterParts; ++i) {
        characterMeshes_[i].Create(gfx, characterModel_.parts[i].mesh, 1.0f);
    }
}

void Renderer::BuildPropDrawItems(GfxDevice& gfx, const SceneDefinition& scene) {
    opaqueItems_.clear();
    transparentItems_.clear();
    if (scene.props.empty()) return;

    // 遮挡物列表（与逻辑层 BuildOccluders 完全一致），用于给道具标记"可淡出"
    const std::vector<Aabb> occluders = BuildOccluders(scene);
    auto fadeIndexOf = [&occluders](const Vec3& p) {
        for (size_t i = 0; i < occluders.size(); ++i) {
            const Aabb& b = occluders[i];
            if (p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y &&
                p.z >= b.min.z && p.z <= b.max.z) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    for (const PropPlacement& placement : scene.props) {
        const int fadeIndex = fadeIndexOf(placement.position);
        const ModelAsset* model = assets_.Load(gfx, placement.model);
        if (model == nullptr) {
            stats_.greyboxFallback = true;
            continue;
        }
        const Mat4 world = Mat4::Scale(Vec3(placement.scale, placement.scale, placement.scale)) *
                           Mat4::RotationY(Deg2Rad(placement.yawDeg)) *
                           Mat4::Translation(placement.position);
        for (const MeshPart& part : model->parts) {
            if (!placement.part.empty() && part.name != placement.part) continue;
            const Material& material =
                part.materialIndex >= 0 &&
                        part.materialIndex < static_cast<int>(model->materials.size())
                    ? model->materials[static_cast<size_t>(part.materialIndex)]
                    : materials_.Default();
            RenderItem item;
            item.mesh = &model->mesh;
            item.firstIndex = part.firstIndex;
            item.indexCount = part.indexCount;
            item.world = world;
            item.materialBlock = material.blockIndex;
            item.baseColor = material.baseColor;
            item.metallic = material.metallic;
            item.roughness = material.roughness;
            item.emissive = placement.emissive > 0.0f ? placement.emissive : material.emissiveScale;
            item.flags = material.flags;
            item.fadeIndex = fadeIndex;
            if ((material.flags & kMatTransparent) != 0) {
                transparentItems_.push_back(item);
            } else {
                opaqueItems_.push_back(item);
            }
        }
    }
    log::Info("道具绘制列表：不透明 %zu 条、透明 %zu 条（来自 %zu 个实例）", opaqueItems_.size(),
              transparentItems_.size(), scene.props.size());
}

void Renderer::BuildStaticMeshes(GfxDevice& gfx, const SceneDefinition& scene) {
    // 地标按材质名分组，合并成尽量少的 draw call
    std::map<std::string, ProceduralMesh> groups;
    const ProceduralMesh unitBox = BuildUnitBox();
    for (const Landmark& landmark : scene.landmarks) {
        const bool visible = landmark.visible || stats_.greyboxFallback;
        if (!visible) continue;
        const Vec3 size = landmark.bounds.max - landmark.bounds.min;
        const Vec3 center = landmark.bounds.Center();
        const Mat4 world = Mat4::Scale(size) * Mat4::Translation(center);
        ProceduralMesh& group = groups[landmark.material];
        if (group.name.empty()) group.name = "landmark_" + landmark.material;
        AppendMesh(group, unitBox, world, &landmark.color);
    }

    landmarkMeshes_.clear();
    landmarkMeshes_.reserve(groups.size());
    for (auto& entry : groups) {
        GpuMesh mesh;
        mesh.Create(gfx, entry.second, scene.groundUvScale);
        if (!mesh.Valid()) continue;
        RenderItem item;
        item.mesh = nullptr;  // 下面填 &landmarkMeshes_.back()
        item.firstIndex = 0;
        item.indexCount = mesh.indexCount;
        item.world = Mat4::Identity();
        item.materialBlock = BlockForMaterial(materials_, entry.first);
        item.baseColor = Vec3(1.0f, 1.0f, 1.0f);
        item.roughness = 0.8f;
        item.metallic = 0.0f;
        item.flags = 0;
        landmarkMeshes_.push_back(std::move(mesh));
        item.mesh = &landmarkMeshes_.back();
        opaqueItems_.push_back(item);
        log::Info("地标合并网格：材质「%s」，%u 索引（%u 三角形）",
                  entry.first.empty() ? "(默认)" : entry.first.c_str(), item.indexCount,
                  item.indexCount / 3);
    }

    // 定点机位光圈：自发光，PBR 下依然是画面里最清晰的"站这里"
    ProceduralMesh ring;
    ring.name = "spot_ring";
    const ProceduralMesh torus =
        BuildTorus(std::max(scene.spot.radius - 0.06f, 0.2f), 0.04f, 96, 10,
                   Vec3(1.0f, 0.72f, 0.30f), 0.0f);
    AppendMesh(ring, torus, Mat4::Translation(scene.spot.center + Vec3(0.0f, 0.035f, 0.0f)),
               nullptr);
    ringMesh_.Create(gfx, ring, 1.0f);
    if (ringMesh_.Valid()) {
        RenderItem item;
        item.mesh = &ringMesh_;
        item.indexCount = ringMesh_.indexCount;
        item.materialBlock = kSrvDefaultMaterial;
        item.baseColor = Vec3(1.0f, 0.72f, 0.30f);
        item.metallic = 0.0f;
        item.roughness = 0.55f;
        item.emissive = 0.55f;
        opaqueItems_.push_back(item);
    }
}

void Renderer::RefreshCharacterItems(const SessionSnapshot& snapshot) {
    characterItems_.clear();
    const int count = static_cast<int>(characterModel_.parts.size());
    if (count == 0) return;

    const float time = snapshot.time;
    // 走动起伏：速度比例来自快照（渲染层不做玩法判断）
    const float bob = 0.02f * std::sin(time * 8.0f) * Clamp01(snapshot.actorSpeed01);
    const Mat4 actorWorld = Mat4::RotationY(snapshot.actorYaw) *
                            Mat4::Translation(snapshot.actorPosition + Vec3(0.0f, bob, 0.0f));

    for (int i = 0; i < count && i < kMaxCharacterParts; ++i) {
        const CharacterPart& part = characterModel_.parts[i];
        if (!characterMeshes_[i].Valid()) continue;

        RenderItem item;
        item.mesh = &characterMeshes_[i];
        item.indexCount = characterMeshes_[i].indexCount;
        item.materialBlock = kSrvDefaultMaterial;
        item.baseColor = part.tint;
        item.metallic = 0.05f;
        item.roughness = part.name == "head_sphere" ? 0.35f : 0.7f;
        item.flags = kMatTwoSided;

        // 灯芯呼吸 + 光环自转（P2：比骨骼更贴合"悬浮法器"的设定）
        float emissive = part.emissive;
        Mat4 local = part.localTransform;
        if (part.name == "head_sphere") {
            emissive = 0.65f + 0.15f * std::sin(time * 2.1f);
        } else if (part.name == "ring") {
            emissive = 0.45f;
            local = Mat4::RotationY(time * 0.6f) * local;
        }
        item.emissive = emissive;
        item.world = local * actorWorld;
        characterItems_.push_back(item);
    }
}

void Renderer::BuildFrameConstants(GfxDevice& gfx, const SessionSnapshot& snapshot,
                                   const SceneDefinition& scene, const Vec3& cameraForward) {
    const CameraState& camera = snapshot.camera;
    const Mat4 view = camera.ViewMatrix();
    const Mat4 proj = camera.ProjMatrix(gfx.Aspect(), snapshot.nearZ, snapshot.farZ);
    const Mat4 viewProj = view * proj;

    FrameConstants frame{};
    std::memcpy(frame.viewProj, viewProj.m, sizeof(frame.viewProj));
    const Mat4& shadowMatrix = shadow_.ViewProj();
    std::memcpy(frame.shadowViewProj, shadowMatrix.m, sizeof(frame.shadowViewProj));

    frame.cameraPos[0] = camera.position.x;
    frame.cameraPos[1] = camera.position.y;
    frame.cameraPos[2] = camera.position.z;
    frame.cameraPos[3] = 1.0f;

    Vec3 right = Normalize(Cross(Vec3(0.0f, 1.0f, 0.0f), cameraForward));
    if (right.LengthSq() < kEpsilon) right = Vec3(1.0f, 0.0f, 0.0f);
    const Vec3 up = Cross(cameraForward, right);

    frame.cameraRight[0] = right.x;
    frame.cameraRight[1] = right.y;
    frame.cameraRight[2] = right.z;
    frame.cameraRight[3] = 0.0f;
    frame.cameraUp[0] = up.x;
    frame.cameraUp[1] = up.y;
    frame.cameraUp[2] = up.z;
    frame.cameraUp[3] = 0.0f;
    frame.cameraForward[0] = cameraForward.x;
    frame.cameraForward[1] = cameraForward.y;
    frame.cameraForward[2] = cameraForward.z;
    frame.cameraForward[3] = std::tan(Deg2Rad(camera.fovY) * 0.5f);

    const Vec3 light = Normalize(scene.lightDirection);
    frame.lightDir[0] = light.x;
    frame.lightDir[1] = light.y;
    frame.lightDir[2] = light.z;
    frame.lightDir[3] = 1.0f;

    frame.lightColor[0] = scene.lightColor.x;
    frame.lightColor[1] = scene.lightColor.y;
    frame.lightColor[2] = scene.lightColor.z;
    frame.lightColor[3] = scene.shadowStrength;

    frame.skyColor[0] = scene.skyColor.x;
    frame.skyColor[1] = scene.skyColor.y;
    frame.skyColor[2] = scene.skyColor.z;
    frame.skyColor[3] = scene.fogDensity;

    frame.iblParams[0] = toggles_.ibl ? scene.iblDiffuse : 0.0f;
    frame.iblParams[1] = toggles_.ibl ? scene.iblSpecular : 0.0f;
    frame.iblParams[2] = scene.exposure;
    frame.iblParams[3] = snapshot.time;

    frame.screenParams[0] = 1.0f / static_cast<float>(gfx.Width());
    frame.screenParams[1] = 1.0f / static_cast<float>(gfx.Height());
    frame.screenParams[2] = snapshot.nearZ;
    frame.screenParams[3] = snapshot.farZ;

    frame.shadowParams[0] = 1.0f / static_cast<float>(kShadowMapSize);
    frame.shadowParams[1] = 0.02f;
    frame.shadowParams[2] = toggles_.shadow ? 1.0f : 0.0f;
    frame.shadowParams[3] = 0.0f;

    frame.fogParams[0] = 8.0f;
    frame.fogParams[1] = 60.0f;
    frame.fogParams[2] = 0.15f;
    frame.fogParams[3] = 0.0f;

    void* cpuPointer = nullptr;
    frameCb_ = gfx.AllocConstants(sizeof(FrameConstants), cpuPointer);
    if (cpuPointer != nullptr) {
        std::memcpy(cpuPointer, &frame, sizeof(FrameConstants));
    }
}

void Renderer::SortDrawItems(const Vec3& cameraPosition) {
    for (RenderItem& item : frameOpaque_) {
        item.distance = (item.world.TransformPoint(Vec3(0.0f, 0.0f, 0.0f)) - cameraPosition).Length();
    }
    std::stable_sort(frameOpaque_.begin(), frameOpaque_.end(),
                     [](const RenderItem& a, const RenderItem& b) {
                         if (a.materialBlock != b.materialBlock) {
                             return a.materialBlock < b.materialBlock;
                         }
                         return a.distance < b.distance;
                     });
    for (RenderItem& item : frameTransparent_) {
        item.distance = (item.world.TransformPoint(Vec3(0.0f, 0.0f, 0.0f)) - cameraPosition).Length();
    }
    std::stable_sort(frameTransparent_.begin(), frameTransparent_.end(),
                     [](const RenderItem& a, const RenderItem& b) { return a.distance > b.distance; });
}

void Renderer::DrawItem(GfxDevice& gfx, ID3D12GraphicsCommandList* list, const RenderItem& item) {
    if (item.mesh == nullptr || !item.mesh->Valid() || item.indexCount == 0) return;

    ObjectConstants constants{};
    std::memcpy(constants.world, item.world.m, sizeof(constants.world));
    constants.baseColor[0] = item.baseColor.x;
    constants.baseColor[1] = item.baseColor.y;
    constants.baseColor[2] = item.baseColor.z;
    // 不透明通道用 screen-door 淡出：alpha < 1 时像素级抖动丢弃（见 Pbr.hlsl PSOpaque）
    constants.baseColor[3] = item.fade;
    constants.material[0] = item.metallic;
    constants.material[1] = item.roughness;
    constants.material[2] = item.emissive;
    const UINT flags = item.flags;
    std::memcpy(&constants.material[3], &flags, sizeof(UINT));

    list->SetGraphicsRoot32BitConstants(1, kObjectConstantCount, &constants, 0);
    list->SetGraphicsRootDescriptorTable(2, gfx.SrvGpu(item.materialBlock));
    list->IASetVertexBuffers(0, 1, &item.mesh->vertexView);
    list->IASetIndexBuffer(&item.mesh->indexView);
    list->DrawIndexedInstanced(item.indexCount, 1, item.firstIndex, 0, 0);

    ++stats_.drawCalls;
    stats_.triangles += item.indexCount / 3;
}

void Renderer::DrawShadowPass(GfxDevice& gfx) {
    if (!toggles_.shadow) return;
    ID3D12GraphicsCommandList* list = gfx.CommandList();
    shadow_.BeginPass(list, gfx);
    pipeline_.BindScene(list);
    list->SetGraphicsRootConstantBufferView(0, frameCb_);
    list->SetGraphicsRootDescriptorTable(2, gfx.SrvGpu(kSrvDefaultMaterial));
    list->SetGraphicsRootDescriptorTable(3, gfx.SrvGpu(kSrvGlobalBase));
    list->SetPipelineState(pipeline_.Pso(EPso::Shadow));

    for (const RenderItem& item : frameOpaque_) {
        // 透明物体不投影（render-spec/02 第 8 节）
        if ((item.flags & kMatTransparent) != 0) continue;
        // 阴影 PSO 没有像素着色器，材质表与标志位都不参与
        DrawItem(gfx, list, item);
    }
    shadow_.EndPass(list, gfx);
}

void Renderer::DrawMainPass(GfxDevice& gfx, const SceneDefinition& scene) {
    ID3D12GraphicsCommandList* list = gfx.CommandList();

    D3D12_CPU_DESCRIPTOR_HANDLE hdrRtv = gfx.HdrRtv();
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = gfx.SceneDsv();
    list->OMSetRenderTargets(1, &hdrRtv, FALSE, &dsv);

    // 清屏交给主 pass：HDR 清成天空基色，深度清 1.0
    const float clearColor[4] = {scene.skyColor.x, scene.skyColor.y, scene.skyColor.z, 1.0f};
    list->ClearRenderTargetView(hdrRtv, clearColor, 0, nullptr);
    list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(gfx.Width()),
                            static_cast<float>(gfx.Height()), 0.0f, 1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(gfx.Width()), static_cast<LONG>(gfx.Height())};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);

    pipeline_.BindScene(list);
    list->SetGraphicsRootConstantBufferView(0, frameCb_);
    list->SetGraphicsRootDescriptorTable(3, gfx.SrvGpu(kSrvGlobalBase));

    // ---- 天空 ----
    list->SetPipelineState(pipeline_.Pso(EPso::Sky));
    list->DrawInstanced(3, 1, 0, 0);

    // ---- 不透明 ----
    bool twoSided = false;
    list->SetPipelineState(pipeline_.Pso(EPso::Opaque));
    for (const RenderItem& item : frameOpaque_) {
        const bool wantTwoSided = (item.flags & kMatTwoSided) != 0;
        if (wantTwoSided != twoSided) {
            twoSided = wantTwoSided;
            list->SetPipelineState(
                pipeline_.Pso(twoSided ? EPso::OpaqueTwoSided : EPso::Opaque));
        }
        DrawItem(gfx, list, item);
    }

    // ---- 透明（深度只读、远到近） ----
    if (!frameTransparent_.empty()) {
        list->SetPipelineState(pipeline_.Pso(EPso::Transparent));
        for (const RenderItem& item : frameTransparent_) {
            DrawItem(gfx, list, item);
        }
    }
}

void Renderer::DrawScene(GfxDevice& gfx, const SessionSnapshot& snapshot,
                         const SceneDefinition& scene) {
    if (!initialized_) return;
    stats_.drawCalls = 0;
    stats_.triangles = 0;

    const CameraState& camera = snapshot.camera;
    const Vec3 cameraForward = camera.Forward();
    // 必须先更新光源矩阵再写帧常量：BuildFrameConstants 会读 shadow_.ViewProj()，
    // 顺序反了的话首帧用的是单位矩阵（等于所有物体都落在阴影里、第一帧偏黑）
    shadow_.UpdateMatrices(scene);
    BuildFrameConstants(gfx, snapshot, scene, cameraForward);

    RefreshCharacterItems(snapshot);

    frameOpaque_.clear();
    frameOpaque_.reserve(opaqueItems_.size() + characterItems_.size());
    frameOpaque_.insert(frameOpaque_.end(), opaqueItems_.begin(), opaqueItems_.end());
    frameOpaque_.insert(frameOpaque_.end(), characterItems_.begin(), characterItems_.end());
    frameTransparent_ = transparentItems_;
    // v0.3.10：把逻辑层算好的遮挡透明度贴到对应道具上（淡入淡出都已在逻辑层平滑）
    auto applyFade = [&snapshot](RenderItem& item) {
        if (item.fadeIndex < 0 ||
            static_cast<size_t>(item.fadeIndex) >= snapshot.occluderAlpha.size()) {
            item.fade = 1.0f;
            return;
        }
        item.fade = snapshot.occluderAlpha[static_cast<size_t>(item.fadeIndex)];
    };
    for (RenderItem& item : frameOpaque_) applyFade(item);
    for (RenderItem& item : frameTransparent_) applyFade(item);
    SortDrawItems(camera.position);

    ID3D12GraphicsCommandList* list = gfx.CommandList();
    ID3D12DescriptorHeap* heaps[] = {gfx.SrvHeap()};
    list->SetDescriptorHeaps(1, heaps);

    DrawShadowPass(gfx);
    DrawMainPass(gfx, scene);

    PostProcess::Settings postSettings;
    postSettings.exposureEV = scene.exposure;
    postSettings.bloomStrength = 0.08f;
    postSettings.bloomThreshold = 1.0f;
    postSettings.knee = 0.5f;
    postSettings.bloomEnabled = toggles_.bloom;
    postSettings.fxaaEnabled = toggles_.fxaa;
    post_.Draw(gfx, pipeline_, postSettings);
}

void Renderer::OnResize(GfxDevice& gfx) {
    if (!initialized_) return;
    // GfxDevice::Resize 会释放并重建 HDR/LDR/Bloom，而后处理输入块（SRV 320..347）
    // 里存的是这些资源的描述符副本，只在初始化时写过一次。不重写就会一直采样
    // 已释放的资源：色调映射读回 0 → 整屏纯黑，而 HUD 照常显示，极易误判成"场景没画"。
    post_.RebuildInputBlocks(gfx);
    log::Info("尺寸变化后重建后处理输入块：SRV %u..%u 已指向新的 HDR/LDR/Bloom", kSrvPostBlockBase,
              kSrvPostBlockBase + 27);
}

void Renderer::Shutdown() {
    log::Info("渲染器释放：累计 draw call（最后一帧）%u，三角形 %u", stats_.drawCalls,
              stats_.triangles);
    post_.Shutdown();
    ibl_.Shutdown();
    shadow_.Shutdown();
    assets_.Shutdown();
    for (GpuMesh& mesh : landmarkMeshes_) mesh.Reset();
    landmarkMeshes_.clear();
    ringMesh_.Reset();
    for (int i = 0; i < kMaxCharacterParts; ++i) characterMeshes_[i].Reset();
    opaqueItems_.clear();
    transparentItems_.clear();
    characterItems_.clear();
    frameOpaque_.clear();
    frameTransparent_.clear();
    pipeline_.Shutdown();
    textures_.Shutdown();
    initialized_ = false;
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
