// =============================================================================
// Ibl.cpp —— IBL 预计算实现（全部在 Init 期一次性提交）
// =============================================================================
#if defined(_WIN32)

#include "Ibl.h"

namespace lantern {
namespace gfx {
namespace {

constexpr UINT kEnvCubeSize = 128;
constexpr UINT kEnvCubeMips = 1;   // 见 Ibl.h：S5 的 mip 链不生成
constexpr UINT kPrefilterMips = 7; // 128 → 2
constexpr UINT kIrradianceSize = 32;

struct IblKernel {
    const float* params;
};

} // namespace

void Ibl::Init(GfxDevice& gfx, Pipeline& pipeline, TextureLoader& textures,
               const SceneDefinition& scene) {
    const TextureResource* equirect = nullptr;
    bool procedural = false;
    if (!scene.environmentMap.empty()) {
        equirect = textures.LoadEquirectFromHdr(gfx, scene.environmentMap);
    }
    if (equirect == nullptr) {
        procedural = true;
        equirect = textures.CreatePlaceholderEquirect(gfx);
        log::Warn("未使用 HDRI：IBL 改用程序化夜空（render-spec/02 7.5）");
    } else {
        log::Info("IBL 使用 HDRI：%s", scene.environmentMap.c_str());
    }
    if (equirect == nullptr) {
        log::Error("IBL 初始化失败：连占位等距柱状图都创建不出来");
        return;
    }
    procedural_ = procedural;
    Bake(gfx, pipeline, textures, equirect, procedural);
}

void Ibl::Bake(GfxDevice& gfx, Pipeline& pipeline, TextureLoader& textures,
               const TextureResource* equirect, bool procedural) {
    (void)textures;
    ID3D12Device* device = gfx.Device();
    const D3D12_HEAP_PROPERTIES heap = HeapProps(D3D12_HEAP_TYPE_DEFAULT);

    // ---- 目标资源 ----
    const D3D12_RESOURCE_DESC envDesc =
        Texture2DDesc(kEnvCubeSize, kEnvCubeSize, DXGI_FORMAT_R16G16B16A16_FLOAT, kEnvCubeMips, 6,
                      D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &envDesc,
                                                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                  IID_PPV_ARGS(&envCube_)),
                  "CreateCommittedResource(envCube)");

    const D3D12_RESOURCE_DESC prefilterDesc =
        Texture2DDesc(kEnvCubeSize, kEnvCubeSize, DXGI_FORMAT_R16G16B16A16_FLOAT, kPrefilterMips, 6,
                      D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &prefilterDesc,
                                                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                  IID_PPV_ARGS(&prefilterCube_)),
                  "CreateCommittedResource(prefilterCube)");

    const D3D12_RESOURCE_DESC irradianceDesc =
        Texture2DDesc(kIrradianceSize, kIrradianceSize, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, 6,
                      D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &irradianceDesc,
                                                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                  IID_PPV_ARGS(&irradianceCube_)),
                  "CreateCommittedResource(irradianceCube)");

    // ---- 描述符：UAV 每 mip 一个（ArraySize = 6），SRV 每资源一个 ----
    gfx.WriteUavTexture2DArray(envCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 6,
                               kSrvUavEnvCube);
    for (UINT mip = 0; mip < kPrefilterMips; ++mip) {
        gfx.WriteUavTexture2DArray(prefilterCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, mip, 6,
                                   kSrvUavPrefilter + mip);
    }
    gfx.WriteUavTexture2DArray(irradianceCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 6,
                               kSrvUavIrradiance);

    gfx.WriteSrvTextureCube(envCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, kEnvCubeMips,
                            kSrvEnvCube);
    gfx.WriteSrvTextureCube(prefilterCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, kPrefilterMips,
                            kSrvPrefilter);
    gfx.WriteSrvTextureCube(irradianceCube_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, 1,
                            kSrvIrradiance);

    gfx.Immediate([&](ID3D12GraphicsCommandList* list) {
        ID3D12DescriptorHeap* heaps[] = {gfx.SrvHeap()};
        list->SetDescriptorHeaps(1, heaps);
        pipeline.BindIbl(list);

        // ---- S2：等距柱状 / 程序化夜空 → envCube mip0 ----
        IblConstants constants{};
        constants.params[0] = 0.0f;
        constants.params[1] = static_cast<float>(kEnvCubeSize);
        constants.params[2] = static_cast<float>(equirect->width);
        constants.params[3] = 0.0f;

        list->SetPipelineState(pipeline.ComputePso(procedural ? ECompute::ProceduralSky
                                                             : ECompute::EquirectToCube));
        list->SetComputeRoot32BitConstants(0, kIblConstantCount, &constants, 0);
        list->SetComputeRootDescriptorTable(1, gfx.SrvGpu(kSrvUavEnvCube));
        list->SetComputeRootDescriptorTable(2, gfx.SrvGpu(kSrvEquirect));
        const UINT envGroups = (kEnvCubeSize + 7) / 8;
        list->Dispatch(envGroups, envGroups, 6);

        D3D12_RESOURCE_BARRIER uavBarrier = UavBarrier(envCube_.Get());
        list->ResourceBarrier(1, &uavBarrier);
        D3D12_RESOURCE_BARRIER envToSrv = TransitionBarrier(
            envCube_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &envToSrv);

        // ---- S3：GGX 预过滤，每个 mip 一次 Dispatch ----
        list->SetPipelineState(pipeline.ComputePso(ECompute::Prefilter));
        for (UINT mip = 0; mip < kPrefilterMips; ++mip) {
            const UINT faceSize = kEnvCubeSize >> mip > 0 ? kEnvCubeSize >> mip : 1;
            IblConstants prefilter{};
            prefilter.params[0] = static_cast<float>(mip) /
                                  static_cast<float>(kPrefilterMips - 1);
            prefilter.params[1] = static_cast<float>(faceSize);
            prefilter.params[2] = static_cast<float>(kEnvCubeSize);
            prefilter.params[3] = 64.0f;
            prefilter.params[4] = static_cast<float>(mip);
            prefilter.params[5] = static_cast<float>(kPrefilterMips);
            list->SetComputeRoot32BitConstants(0, kIblConstantCount, &prefilter, 0);
            list->SetComputeRootDescriptorTable(1, gfx.SrvGpu(kSrvUavPrefilter + mip));
            list->SetComputeRootDescriptorTable(2, gfx.SrvGpu(kSrvEnvCube));
            const UINT groups = (faceSize + 7) / 8;
            list->Dispatch(groups, groups, 6);
        }
        D3D12_RESOURCE_BARRIER prefilterBarrier = UavBarrier(prefilterCube_.Get());
        list->ResourceBarrier(1, &prefilterBarrier);
        D3D12_RESOURCE_BARRIER prefilterToSrv = TransitionBarrier(
            prefilterCube_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &prefilterToSrv);

        // ---- S4：irradiance ----
        list->SetPipelineState(pipeline.ComputePso(ECompute::Irradiance));
        IblConstants irradiance{};
        irradiance.params[0] = 0.0f;
        irradiance.params[1] = static_cast<float>(kIrradianceSize);
        irradiance.params[2] = static_cast<float>(kEnvCubeSize);
        irradiance.params[3] = 256.0f;
        list->SetComputeRoot32BitConstants(0, kIblConstantCount, &irradiance, 0);
        list->SetComputeRootDescriptorTable(1, gfx.SrvGpu(kSrvUavIrradiance));
        list->SetComputeRootDescriptorTable(2, gfx.SrvGpu(kSrvEnvCube));
        const UINT irradianceGroups = (kIrradianceSize + 7) / 8;
        list->Dispatch(irradianceGroups, irradianceGroups, 6);

        D3D12_RESOURCE_BARRIER irradianceBarrier = UavBarrier(irradianceCube_.Get());
        list->ResourceBarrier(1, &irradianceBarrier);
        D3D12_RESOURCE_BARRIER irradianceToSrv = TransitionBarrier(
            irradianceCube_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &irradianceToSrv);

        // ---- S6：烘焙期间是 compute 读（NON_PIXEL_SHADER_RESOURCE），
        // 但运行期由 PBR 像素着色器采样 t5/t6/t7 —— 必须再转成
        // PIXEL_SHADER_RESOURCE，否则第一帧就是非法状态（调试层 ERROR）
        D3D12_RESOURCE_BARRIER toPixel[3] = {
            TransitionBarrier(envCube_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            TransitionBarrier(prefilterCube_.Get(),
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
            TransitionBarrier(irradianceCube_.Get(),
                              D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)};
        list->ResourceBarrier(3, toPixel);
    });

    log::Info("IBL 烘焙完成：envCube %u²×6（1 mip）、prefilterCube %u²×6（%u mip）、"
              "irradianceCube %u²×6；来源=%s",
              kEnvCubeSize, kEnvCubeSize, kPrefilterMips, kIrradianceSize,
              procedural ? "程序化夜空" : "HDRI");
}

void Ibl::Shutdown() {
    irradianceCube_.Reset();
    prefilterCube_.Reset();
    envCube_.Reset();
}

} // namespace gfx
} // namespace lantern

#endif // _WIN32
